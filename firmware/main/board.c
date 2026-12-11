#include "board.h"

#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "esp_check.h"
#include "esp_ldo_regulator.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch_gsl3680.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "lcd_init_new_panel.h"
#include "settings.h"
#include <string.h>
#include "esp_timer.h"
#include "driver/ppa.h"

static const char *TAG = "board";

#define MIPI_DSI_LANES          2
#define MIPI_DSI_LANE_MBPS      1500
#define MIPI_DSI_PHY_LDO_CHAN   3
#define MIPI_DSI_PHY_LDO_MV     2500
#define DPI_CLOCK_MHZ           70
#define BACKLIGHT_LEDC_CH       LEDC_CHANNEL_1
#define BACKLIGHT_LEDC_TIMER    LEDC_TIMER_1

static esp_ldo_channel_handle_t s_phy_ldo;
static i2c_master_bus_handle_t s_i2c;

static esp_err_t backlight_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = BACKLIGHT_LEDC_TIMER,
        .freq_hz = 20000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "backlight timer");
    const ledc_channel_config_t ch = {
        .gpio_num = BOARD_PIN_BACKLIGHT,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = BACKLIGHT_LEDC_CH,
        .timer_sel = BACKLIGHT_LEDC_TIMER,
        .duty = 0,
    };
    return ledc_channel_config(&ch);
}

esp_err_t board_set_brightness(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    uint32_t duty = (1023 * percent) / 100;
    ESP_RETURN_ON_ERROR(ledc_set_duty(LEDC_LOW_SPEED_MODE, BACKLIGHT_LEDC_CH, duty), TAG, "duty");
    return ledc_update_duty(LEDC_LOW_SPEED_MODE, BACKLIGHT_LEDC_CH);
}

static esp_err_t display_new(esp_lcd_panel_io_handle_t *out_io, esp_lcd_panel_handle_t *out_panel)
{
    // The MIPI D-PHY is powered from the chip's internal LDO channel 3.
    const esp_ldo_channel_config_t ldo = {
        .chan_id = MIPI_DSI_PHY_LDO_CHAN,
        .voltage_mv = MIPI_DSI_PHY_LDO_MV,
    };
    ESP_RETURN_ON_ERROR(esp_ldo_acquire_channel(&ldo, &s_phy_ldo), TAG, "DSI PHY LDO");

    esp_lcd_dsi_bus_handle_t bus;
    const esp_lcd_dsi_bus_config_t bus_cfg = {
        .bus_id = 0,
        .num_data_lanes = MIPI_DSI_LANES,
        .lane_bit_rate_mbps = MIPI_DSI_LANE_MBPS,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_dsi_bus(&bus_cfg, &bus), TAG, "DSI bus");

    const esp_lcd_dbi_io_config_t dbi_cfg = {
        .virtual_channel = 0,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_dbi(bus, &dbi_cfg, out_io), TAG, "DBI io");

    const esp_lcd_dpi_panel_config_t dpi_cfg = {
        .virtual_channel = 0,
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
        .dpi_clock_freq_mhz = DPI_CLOCK_MHZ,
        .in_color_format = LCD_COLOR_FMT_RGB565,
        .out_color_format = LCD_COLOR_FMT_RGB565,
        .num_fbs = 1,  // partial rendering + PPA rotation writes into a single frame buffer
        .video_timing = {
            .h_size = BOARD_LCD_H_RES,
            .v_size = BOARD_LCD_V_RES,
            .hsync_pulse_width = 20,
            .hsync_back_porch = 20,
            .hsync_front_porch = 40,
            .vsync_pulse_width = 4,
            .vsync_back_porch = 10,
            .vsync_front_porch = 30,
        },
    };
    const jd9365_vendor_config_t vendor = {
        .init_cmds = lcd_init_cmds_new_panel,
        .init_cmds_size = sizeof(lcd_init_cmds_new_panel) / sizeof(lcd_init_cmds_new_panel[0]),
        .mipi_config = {
            .dsi_bus = bus,
            .dpi_config = &dpi_cfg,
            .lane_num = MIPI_DSI_LANES,
        },
    };
    const esp_lcd_panel_dev_config_t dev_cfg = {
        .reset_gpio_num = BOARD_PIN_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = (void *)&vendor,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_jd9365(*out_io, &dev_cfg, out_panel), TAG, "JD9365 panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(*out_panel), TAG, "panel reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(*out_panel), TAG, "panel init");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(*out_panel, true), TAG, "panel on");
    return ESP_OK;
}

static esp_err_t touch_new(esp_lcd_touch_handle_t *out_touch)
{
    const i2c_master_bus_config_t i2c_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = I2C_NUM_0,
        .sda_io_num = BOARD_PIN_I2C_SDA,
        .scl_io_num = BOARD_PIN_I2C_SCL,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = false,  // board has external pull-ups
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&i2c_cfg, &s_i2c), TAG, "I2C bus");

    esp_lcd_panel_io_handle_t tp_io;
    esp_lcd_panel_io_i2c_config_t tp_io_cfg = ESP_LCD_TOUCH_IO_I2C_GSL3680_CONFIG();
    tp_io_cfg.scl_speed_hz = 400000;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(s_i2c, &tp_io_cfg, &tp_io), TAG, "touch io");

    const esp_lcd_touch_config_t tp_cfg = {
        .x_max = BOARD_LCD_H_RES,
        .y_max = BOARD_LCD_V_RES,
        .rst_gpio_num = BOARD_PIN_TOUCH_RST,
        .int_gpio_num = BOARD_PIN_TOUCH_INT,
        .levels = { .reset = 0, .interrupt = 0 },
        // The touch sensor counts X from the opposite edge to the panel. With this corrected here,
        // LVGL's normal rotation maths is right in all four orientations.
        .flags = { .swap_xy = 0, .mirror_x = 1, .mirror_y = 0 },
    };
    return esp_lcd_touch_new_i2c_gsl3680(tp_io, &tp_cfg, out_touch);
}

// ---- touch that looks after itself
// Touch stopped answering once while the rest of the display kept running. Three safeguards:
// the chip is read on a steady timer as well as on its signal line, a watchdog restarts the
// chip when it stops running its program, and it is restarted anyway after 15 quiet minutes,
// so a touch fault of any kind clears itself without pulling the plug.
static esp_lcd_touch_handle_t s_tp;
static lv_indev_read_cb_t s_tp_read;
static volatile bool s_tp_busy;
static bool s_tp_down;
static uint32_t s_tp_presses, s_tp_faults, s_tp_restarts;
static int64_t s_tp_last_us;

static void touch_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    if (s_tp_busy) { data->state = LV_INDEV_STATE_RELEASED; s_tp_down = false; return; }
    s_tp_read(indev, data);
    bool down = data->state == LV_INDEV_STATE_PRESSED;
    if (down) { if (!s_tp_down) s_tp_presses++; s_tp_last_us = esp_timer_get_time(); }
    s_tp_down = down;
}

static void touch_watch(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(5000));
    lvgl_port_lock(0);
    bool can_check = esp_lcd_touch_gsl3680_alive(s_tp);       // only trust the check if it passes on a healthy start
    lvgl_port_unlock();
    ESP_LOGI(TAG, "touch watchdog: health check %s", can_check ? "on" : "not available on this chip");
    int bad = 0;
    int64_t last_restart = esp_timer_get_time();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(3000));
        if (can_check) {
            lvgl_port_lock(0);                                // touch is read under this lock, so this cannot collide
            bool ok = esp_lcd_touch_gsl3680_alive(s_tp);
            lvgl_port_unlock();
            bad = ok ? 0 : bad + 1;
        }
        int64_t now = esp_timer_get_time();
        int64_t since = now - (s_tp_last_us > last_restart ? s_tp_last_us : last_restart);
        bool fault = bad >= 2, quiet = since > 15LL * 60 * 1000000;
        if (!fault && !quiet) continue;
        if (fault) { s_tp_faults++; ESP_LOGW(TAG, "touch chip stopped answering, restarting it"); }
        s_tp_busy = true;
        lvgl_port_lock(0); lvgl_port_unlock();                // let a read that is under way finish
        esp_err_t err = esp_lcd_touch_gsl3680_restart(s_tp);
        s_tp_busy = false;
        s_tp_restarts++;
        bad = 0;
        last_restart = esp_timer_get_time();
        if (fault || err != ESP_OK) ESP_LOGW(TAG, "touch chip restart: %s", err == ESP_OK ? "running again" : "still not answering");
    }
}

void board_touch_stats(unsigned *presses, unsigned *faults, unsigned *restarts)
{
    *presses = s_tp_presses; *faults = s_tp_faults; *restarts = s_tp_restarts;
}

// Render timing: how long LVGL takes to draw each frame that changes something.
static int64_t s_r_start;
static int s_r_frames, s_r_total_ms, s_r_max_ms, s_r_all;

static int64_t s_t_rot;
static int s_parts;

// Each drawn block is turned and written straight into the panel's own picture memory by the
// P4's pixel engine. (The stock path turned it into a spare buffer and then copied that to the
// panel with the CPU, which cost about a quarter of every full-screen redraw.)
static ppa_client_handle_t s_ppa;
static void *s_fb;
static size_t s_fb_size;

static void direct_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px)
{
    const int w = lv_area_get_width(area), h = lv_area_get_height(area);
    const int hres = lv_display_get_horizontal_resolution(disp), vres = lv_display_get_vertical_resolution(disp);
    const lv_display_rotation_t rot = lv_display_get_rotation(disp);
    int x = area->x1, y = area->y1;                      // where the block lands on the portrait panel
    if (rot == LV_DISPLAY_ROTATION_90) { x = area->y1; y = hres - area->x2 - 1; }
    else if (rot == LV_DISPLAY_ROTATION_180) { x = hres - area->x2 - 1; y = vres - area->y2 - 1; }
    else if (rot == LV_DISPLAY_ROTATION_270) { x = vres - area->y2 - 1; y = area->x1; }
    ppa_srm_oper_config_t op = {
        .in = { .buffer = px, .pic_w = w, .pic_h = h, .block_w = w, .block_h = h, .srm_cm = PPA_SRM_COLOR_MODE_RGB565 },
        .out = { .buffer = s_fb, .buffer_size = s_fb_size, .pic_w = BOARD_LCD_H_RES, .pic_h = BOARD_LCD_V_RES,
                 .block_offset_x = x, .block_offset_y = y, .srm_cm = PPA_SRM_COLOR_MODE_RGB565 },
        .rotation_angle = (ppa_srm_rotation_angle_t)rot,
        .scale_x = 1.0f, .scale_y = 1.0f,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };
    int64_t t = esp_timer_get_time();
    esp_err_t err = ppa_do_scale_rotate_mirror(s_ppa, &op);
    s_t_rot += esp_timer_get_time() - t;
    s_parts++;
    if (err != ESP_OK) { static int n; if (n++ < 5) ESP_LOGE(TAG, "block %dx%d at %d,%d not drawn: %s", w, h, x, y, esp_err_to_name(err)); }
    lv_display_flush_ready(disp);
}

static void on_render(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_RENDER_START) { s_r_start = esp_timer_get_time(); return; }
    int ms = (int)((esp_timer_get_time() - s_r_start) / 1000);
    if (s_r_frames >= 200) { s_r_frames /= 2; s_r_total_ms /= 2; s_r_max_ms = ms; }   // keep it recent
    s_r_frames++; s_r_all++;
    s_r_total_ms += ms;
    if (ms > s_r_max_ms) s_r_max_ms = ms;
    if (ms >= 300) ESP_LOGW(TAG, "slow frame: %d ms (of which %d ms turning it onto the panel, %d parts)", ms, (int)(s_t_rot / 1000), s_parts);
    s_t_rot = 0; s_parts = 0;
    if (s_r_all % 500 == 0) ESP_LOGI(TAG, "render: %d frames, avg %d ms, max %d ms", s_r_all, s_r_total_ms / s_r_frames, s_r_max_ms);
}

void board_render_stats(int *frames, int *avg_ms, int *max_ms)
{
    *frames = s_r_all;
    *avg_ms = s_r_frames ? s_r_total_ms / s_r_frames : 0;
    *max_ms = s_r_max_ms;
}

void *board_i2c_bus(void) { return s_i2c; }

esp_err_t board_init(lv_display_t **out_disp)
{
    ESP_RETURN_ON_ERROR(backlight_init(), TAG, "backlight");
    board_set_brightness(0);  // stay dark until the first frame is drawn

    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_handle_t panel;
    ESP_RETURN_ON_ERROR(display_new(&io, &panel), TAG, "display");

    const lvgl_port_cfg_t port_cfg = {
        .task_priority = 4,
        .task_stack = 16384,
        .task_affinity = -1,
        .task_max_sleep_ms = 500,
        .timer_period_ms = 5,
    };
    ESP_RETURN_ON_ERROR(lvgl_port_init(&port_cfg), TAG, "lvgl port");

    // Partial rendering into two 1/4-screen buffers; the P4's PPA rotates each block onto the
    // portrait panel, so the UI can run in landscape at no CPU cost.
    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = io,
        .panel_handle = panel,
        .buffer_size = BOARD_LCD_H_RES * BOARD_LCD_V_RES / 4,
        .double_buffer = true,
        .hres = BOARD_LCD_H_RES,
        .vres = BOARD_LCD_V_RES,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .flags = {
            .buff_spiram = true,
            .sw_rotate = true,
        },
    };
    const lvgl_port_display_dsi_cfg_t dsi_cfg = { .flags = { .avoid_tearing = false } };
    // Hold the LVGL lock from creating the display until its orientation is set. Otherwise the
    // LVGL task can start drawing the first frame in the panel's native portrait size while the
    // orientation changes underneath it; that frame is then sent with impossible coordinates,
    // the panel rejects it, and LVGL waits for it forever (black screen).
    lvgl_port_lock(0);
    lv_display_t *disp = lvgl_port_add_disp_dsi(&disp_cfg, &dsi_cfg);
    if (disp) {
        board_apply_rotation(disp);
        const ppa_client_config_t pc = { .oper_type = PPA_OPERATION_SRM };
        s_fb_size = BOARD_LCD_H_RES * BOARD_LCD_V_RES * 2;
        if (esp_lcd_dpi_panel_get_frame_buffer(panel, 1, &s_fb) == ESP_OK && s_fb && ppa_register_client(&pc, &s_ppa) == ESP_OK)
            lv_display_set_flush_cb(disp, direct_flush);
        else
            ESP_LOGW(TAG, "direct drawing not available, using the slower path");
    }
    lvgl_port_unlock();
    ESP_RETURN_ON_FALSE(disp, ESP_FAIL, TAG, "add LVGL display");
    lv_display_add_event_cb(disp, on_render, LV_EVENT_RENDER_START, NULL);
    lv_display_add_event_cb(disp, on_render, LV_EVENT_RENDER_READY, NULL);

    esp_lcd_touch_handle_t touch = NULL;
    esp_err_t err = touch_new(&touch);
    if (err == ESP_OK) {
        const lvgl_port_touch_cfg_t touch_cfg = { .disp = disp, .handle = touch };
        lv_indev_t *indev = lvgl_port_add_touch(&touch_cfg);
        if (indev) {
            s_tp = touch;
            lvgl_port_lock(0);
            s_tp_read = lv_indev_get_read_cb(indev);
            lv_indev_set_read_cb(indev, touch_read);
            lv_indev_set_mode(indev, LV_INDEV_MODE_TIMER);    // read on a timer too, not only when the signal line fires
            lvgl_port_unlock();
            xTaskCreate(touch_watch, "touch_watch", 4096, NULL, 2, NULL);
        }
    } else {
        // A broken touch chip should not stop the dashboard from showing.
        ESP_LOGE(TAG, "touch init failed (%s), continuing without touch", esp_err_to_name(err));
    }

    *out_disp = disp;
    return ESP_OK;
}

void board_apply_rotation(lv_display_t *disp)
{
    // 90 or 270 = landscape (the two long edges as top), 0 or 180 = portrait.
    static const lv_display_rotation_t map[] = {
        LV_DISPLAY_ROTATION_0, LV_DISPLAY_ROTATION_90, LV_DISPLAY_ROTATION_180, LV_DISPLAY_ROTATION_270 };
    int deg = settings_get_int("rotation", 270);  // 270 = landscape, camera edge on top
    ESP_LOGI(TAG, "rotation setting %d", deg);
    lv_display_set_rotation(disp, map[(deg / 90) & 3]);
}

void board_probe_i2c(char *out, size_t len)
{
    // Address-only probe of the shared I2C bus: nothing is configured or read from any device.
    static const struct { uint8_t addr; const char *name; } known[] = {
        { 0x18, "audio codec" }, { 0x32, "clock (RTC)" }, { 0x36, "CAMERA sensor" }, { 0x40, "touch" } };
    out[0] = 0;
    for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++) {
        bool present = s_i2c && i2c_master_probe(s_i2c, known[i].addr, 50) == ESP_OK;
        ESP_LOGI(TAG, "I2C 0x%02x %-14s %s", known[i].addr, known[i].name, present ? "present" : "-");
        if (present) {
            char item[40];
            snprintf(item, sizeof(item), "%s%s", out[0] ? ", " : "", known[i].name);
            strlcat(out, item, len);
        }
    }
}

bool board_lvgl_lock(int timeout_ms) { return lvgl_port_lock(timeout_ms); }
void board_lvgl_unlock(void) { lvgl_port_unlock(); }

