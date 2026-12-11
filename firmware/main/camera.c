#include "camera.h"

#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <unistd.h>
#include "board.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_video_device.h"
#include "esp_video_init.h"
#include "esp_video_ioctl.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "linux/videodev2.h"

static const char *TAG = "cam";
#define BUFS 2

static uint16_t *s_view;                    // what the screen draws; allocated once, never freed
static volatile bool s_want, s_alive;
static volatile uint32_t s_frames;
static volatile int s_fps, s_w, s_h;
static const char *volatile s_err;
static bool s_inited;

static volatile bool s_looking;             // a short look is running (the live picture waits for it)
static volatile bool s_sensor_on;

static int ctrl_get(int fd, uint32_t id)
{
    struct v4l2_ext_control c = { .id = id };
    struct v4l2_ext_controls cs = { .ctrl_class = V4L2_CTRL_CLASS_USER, .count = 1, .controls = &c };
    return ioctl(fd, VIDIOC_G_EXT_CTRLS, &cs) == 0 ? (int)c.value : -1;
}

// Reduces one picture to CAM_GRID_W x CAM_GRID_H grey values (16 pixels sampled per cell).
static void to_grid(const uint16_t *src, int w, int h, cam_look_t *out)
{
    uint32_t total = 0;
    for (int gy = 0; gy < CAM_GRID_H; gy++) for (int gx = 0; gx < CAM_GRID_W; gx++) {
        uint32_t sum = 0;
        for (int k = 0; k < 16; k++) {
            int x = (gx * 4 + (k & 3)) * w / (CAM_GRID_W * 4) + w / (CAM_GRID_W * 8);
            int y = (gy * 4 + (k >> 2)) * h / (CAM_GRID_H * 4) + h / (CAM_GRID_H * 8);
            uint16_t p = src[(y < h ? y : h - 1) * w + (x < w ? x : w - 1)];
            sum += (((p >> 11) << 3) * 2 + (((p >> 5) & 63) << 2) * 5 + ((p & 31) << 3)) / 8;
        }
        out->cell[gy * CAM_GRID_W + gx] = (uint8_t)(sum / 16);
        total += sum / 16;
    }
    out->luma = (int)(total / (CAM_GRID_W * CAM_GRID_H));
}

// look NULL: the live picture for the Camera test, until cam_stop(). Otherwise one short look.
static const char *run(cam_look_t *look)
{
    if (!s_inited) {
        // The sensor shares the touch/codec I2C bus; the display already powers the MIPI PHY.
        static esp_video_init_csi_config_t csi = { .reset_pin = -1, .pwdn_pin = -1, .dont_init_ldo = true };
        csi.sccb_config.init_sccb = false;
        csi.sccb_config.i2c_handle = board_i2c_bus();
        csi.sccb_config.freq = 100000;
        const esp_video_init_config_t cfg = { .csi = &csi };
        esp_err_t err = esp_video_init(&cfg);
        if (err != ESP_OK) { ESP_LOGE(TAG, "video init: %s", esp_err_to_name(err)); return "Camera sensor not found"; }
        s_inited = true;
    }
    int fd = open(ESP_VIDEO_MIPI_CSI_DEVICE_NAME, O_RDONLY);
    if (fd < 0) return "Camera could not be opened";

    const char *err = NULL;
    void *map[BUFS] = { 0 };
    size_t map_len[BUFS] = { 0 };
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    bool streaming = false;
    struct v4l2_format fmt = { .type = type };
    if (ioctl(fd, VIDIOC_G_FMT, &fmt) != 0) { err = "Camera gave no picture size"; goto out; }
    int w = fmt.fmt.pix.width, h = fmt.fmt.pix.height;
    fmt = (struct v4l2_format){ .type = type, .fmt.pix = { .width = w, .height = h, .pixelformat = V4L2_PIX_FMT_RGB565 } };
    if (ioctl(fd, VIDIOC_S_FMT, &fmt) != 0) { err = "Camera refused the colour format"; goto out; }
    ESP_LOGI(TAG, "sensor picture %dx%d", w, h);
    s_w = w; s_h = h;

    struct timeval wait = { .tv_sec = 2 };
    ioctl(fd, VIDIOC_S_DQBUF_TIMEOUT, &wait);
    struct v4l2_requestbuffers req = { .count = BUFS, .type = type, .memory = V4L2_MEMORY_MMAP };
    if (ioctl(fd, VIDIOC_REQBUFS, &req) != 0) { err = "Not enough memory for the camera"; goto out; }
    for (int i = 0; i < BUFS; i++) {
        struct v4l2_buffer b = { .type = type, .memory = V4L2_MEMORY_MMAP, .index = i };
        if (ioctl(fd, VIDIOC_QUERYBUF, &b) != 0) { err = "Camera buffer error"; goto out; }
        map[i] = mmap(NULL, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, b.m.offset);
        map_len[i] = b.length;
        if (!map[i] || map[i] == MAP_FAILED || ioctl(fd, VIDIOC_QBUF, &b) != 0) { err = "Camera buffer error"; goto out; }
    }
    if (ioctl(fd, VIDIOC_STREAMON, &type) != 0) { err = "Camera did not start"; goto out; }
    streaming = true;

    s_sensor_on = true;
    int64_t t0 = esp_timer_get_time();
    int n = 0, misses = 0, got = 0;
    while (look || s_want) {
        struct v4l2_buffer b = { .type = type, .memory = V4L2_MEMORY_MMAP };
        if (ioctl(fd, VIDIOC_DQBUF, &b) != 0) {
            if (++misses >= 3) { err = "Camera sends no pictures"; break; }
            continue;
        }
        misses = 0;
        if (look) {
            // Let the sensor settle its exposure first, then keep one picture as grey values.
            bool done = (b.flags & V4L2_BUF_FLAG_DONE) && ++got >= 10 && esp_timer_get_time() - t0 > 1200000;
            if (done) {
                to_grid(map[b.index], w, h, look);
                look->exposure = ctrl_get(fd, V4L2_CID_EXPOSURE);
                int gi = ctrl_get(fd, V4L2_CID_GAIN);
                struct v4l2_querymenu qm = { .id = V4L2_CID_GAIN, .index = gi < 0 ? 0 : (uint32_t)gi };
                look->gain = gi >= 0 && ioctl(fd, VIDIOC_QUERYMENU, &qm) == 0 ? (int)qm.value : -1;
            }
            ioctl(fd, VIDIOC_QBUF, &b);
            if (done) break;
            if (esp_timer_get_time() - t0 > 4000000) { err = "Camera sends no pictures"; break; }
            continue;
        }
        if (b.flags & V4L2_BUF_FLAG_DONE) {
            // Keep 3 of every 4 pixels and lines: 1288x728 becomes 966x546, centred.
            const uint16_t *src = map[b.index];
            int x0 = (w * 3 / 4 - CAM_VIEW_W) / 2, y0 = (h * 3 / 4 - CAM_VIEW_H) / 2;
            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            uint32_t sr = 0, sg = 0, sb = 0, cnt = 0;
            for (int y = 0; y < CAM_VIEW_H; y++) {
                int sy = (y + y0) * 4 / 3;
                if (sy >= h) break;
                const uint16_t *row = src + sy * w;
                uint16_t *dst = s_view + y * CAM_VIEW_W;
                for (int x = 0; x < CAM_VIEW_W; x++) {
                    int sx = (x + x0) * 4 / 3;
                    dst[x] = sx < w ? row[sx] : 0;
                }
                if ((y & 31) == 0) for (int x = 0; x < CAM_VIEW_W; x += 32) {
                    uint16_t p = dst[x];
                    sr += (p >> 11) << 3; sg += ((p >> 5) & 63) << 2; sb += (p & 31) << 3; cnt++;
                }
            }
            s_frames++;
            if (++n == 30) {
                int64_t t = esp_timer_get_time();
                s_fps = (int)(30 * 1000000LL / (t - t0));
                ESP_LOGI(TAG, "30 pictures, %d per second, average colour r%lu g%lu b%lu", s_fps,
                         (unsigned long)(sr / cnt), (unsigned long)(sg / cnt), (unsigned long)(sb / cnt));
                t0 = t; n = 0;
            }
        }
        ioctl(fd, VIDIOC_QBUF, &b);
    }
out:
    s_sensor_on = false;
    if (streaming) ioctl(fd, VIDIOC_STREAMOFF, &type);
    for (int i = 0; i < BUFS; i++) if (map[i] && map[i] != MAP_FAILED) munmap(map[i], map_len[i]);
    close(fd);
    return err;
}

static void cam_task(void *arg)
{
    while (s_looking) vTaskDelay(pdMS_TO_TICKS(50));
    const char *err = s_want ? run(NULL) : NULL;
    if (err) ESP_LOGE(TAG, "%s", err);
    else ESP_LOGI(TAG, "stopped");
    s_err = err;
    s_fps = 0;
    s_alive = false;
    vTaskDelete(NULL);
}

const uint16_t *cam_start(void)
{
    if (!s_view) s_view = heap_caps_calloc(CAM_VIEW_W * CAM_VIEW_H, sizeof(uint16_t), MALLOC_CAP_SPIRAM);
    if (!s_view) { s_err = "Not enough memory for the camera"; return NULL; }
    s_want = true;
    if (!s_alive) {
        s_err = NULL;
        s_alive = true;
        memset(s_view, 0, CAM_VIEW_W * CAM_VIEW_H * sizeof(uint16_t));
        // Core 0 on purpose: the camera and the display share one DMA interrupt, which the display set up
        // on core 0 at start-up. Started from core 1, the camera's part of it cannot be attached.
        if (xTaskCreatePinnedToCore(cam_task, "cam", 8192, NULL, 3, NULL, 0) != pdPASS) { s_alive = false; s_err = "Camera task did not start"; }
    }
    return s_view;
}

void cam_stop(void) { s_want = false; }
bool cam_sensor_on(void) { return s_sensor_on; }

const char *cam_look(cam_look_t *out)
{
    memset(out, 0, sizeof(*out));
    out->exposure = out->gain = out->light = -1;
    s_looking = true;
    if (s_alive) { s_looking = false; return "Camera test is open"; }
    const char *err = run(out);
    s_looking = false;
    // Room light: how bright the picture is for how hard the sensor had to work to get it.
    if (!err && out->exposure > 0 && out->gain > 0)
        out->light = (int)((int64_t)(out->luma ? out->luma : 1) * 1000000000LL / ((int64_t)out->exposure * out->gain));
    return err;
}
bool cam_running(void) { return s_alive && s_want && !s_err; }
uint32_t cam_frames(void) { return s_frames; }

void cam_status(char *out, size_t len)
{
    if (s_err) snprintf(out, len, "%s", s_err);
    else if (!s_alive) snprintf(out, len, "Camera is off");
    else if (!s_frames || !s_fps) snprintf(out, len, "Starting the camera...");
    else snprintf(out, len, "%dx%d sensor picture\n%d pictures per second", s_w, s_h, s_fps);
}
