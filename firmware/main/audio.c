#include "tasks.h"
#include "audio.h"

#include <math.h>
#include <stdlib.h>
#include "board.h"
#include "driver/i2s_std.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "settings.h"

#define RATE        16000
#define PIN_MCLK    13
#define PIN_BCLK    12
#define PIN_LRCK    10
#define PIN_DOUT    9      // P4 -> codec
#define PIN_AMP     20

static const char *TAG = "audio";
static QueueHandle_t s_q;
static esp_codec_dev_handle_t s_dev;

// Two soft bell notes per chime (Hz). Meeting, deal, alert, weather.
static const float NOTES[4][2] = { { 659.3f, 880.0f }, { 784.0f, 1046.5f }, { 587.3f, 440.0f }, { 523.3f, 659.3f } };

static void play(int kind)
{
    const int note_len = RATE * 22 / 100, total = RATE * 75 / 100;
    int16_t *pcm = heap_caps_calloc(total * 2, sizeof(int16_t), MALLOC_CAP_SPIRAM);
    if (!pcm) return;
    for (int n = 0; n < 2; n++) {
        float f = NOTES[kind & 3][n];
        for (int i = n * note_len; i < total; i++) {
            float t = (float)(i - n * note_len) / RATE;
            float env = expf(-t * 4.5f) * (t < 0.008f ? t / 0.008f : 1.0f);   // soft attack, bell-like decay
            float v = (sinf(2 * M_PI * f * t) + 0.25f * sinf(4 * M_PI * f * t)) * env * 15000.0f;
            int s = pcm[i * 2] + (int)v;
            pcm[i * 2] = pcm[i * 2 + 1] = (int16_t)(s > 32000 ? 32000 : s < -32000 ? -32000 : s);
        }
    }
    esp_codec_dev_sample_info_t fs = { .sample_rate = RATE, .channel = 2, .bits_per_sample = 16 };
    int vol = settings_get_int("volume", 85);
    int o = esp_codec_dev_open(s_dev, &fs);                        // also switches the amplifier on
    if (o == ESP_CODEC_DEV_OK) {
        int v = esp_codec_dev_set_out_vol(s_dev, vol);
        vTaskDelay(pdMS_TO_TICKS(40));                             // let the amplifier wake before the first note
        int w = esp_codec_dev_write(s_dev, pcm, total * 2 * sizeof(int16_t));
        vTaskDelay(pdMS_TO_TICKS(150));                            // let the last buffered samples play out
        esp_codec_dev_close(s_dev);                                // amplifier off: no hiss between chimes
        ESP_LOGI(TAG, "chime %d: volume %d, set %d, write %d", kind, vol, v, w);
    } else {
        ESP_LOGE(TAG, "chime %d: codec open failed (%d)", kind, o);
    }
    free(pcm);
}

static void audio_task(void *arg)
{
    i2s_chan_handle_t tx = NULL;
    i2s_chan_config_t ch = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    ch.auto_clear = true;
    const i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = { .mclk = PIN_MCLK, .bclk = PIN_BCLK, .ws = PIN_LRCK, .dout = PIN_DOUT, .din = I2S_GPIO_UNUSED },
    };
    void *bus = board_i2c_bus();
    bool ok = bus && i2s_new_channel(&ch, &tx, NULL) == ESP_OK && i2s_channel_init_std_mode(tx, &std) == ESP_OK;
    // The channel is left disabled: the codec library enables it when a chime opens the device.
    if (ok) {
        audio_codec_i2c_cfg_t i2c = { .port = 0, .addr = ES8311_CODEC_DEFAULT_ADDR, .bus_handle = bus };
        audio_codec_i2s_cfg_t i2s = { .port = I2S_NUM_0, .tx_handle = tx };
        es8311_codec_cfg_t es = {
            .ctrl_if = audio_codec_new_i2c_ctrl(&i2c),
            .gpio_if = audio_codec_new_gpio(),
            .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
            .pa_pin = PIN_AMP,
            .use_mclk = true,
            .hw_gain = { .pa_voltage = 5.0, .codec_dac_voltage = 3.3 },
        };
        const audio_codec_if_t *codec = es.ctrl_if ? es8311_codec_new(&es) : NULL;
        esp_codec_dev_cfg_t dev = { .dev_type = ESP_CODEC_DEV_TYPE_OUT, .codec_if = codec,
                                    .data_if = audio_codec_new_i2s_data(&i2s) };
        s_dev = codec ? esp_codec_dev_new(&dev) : NULL;
    }
    if (!s_dev) ESP_LOGE(TAG, "speaker not available, chimes are off");
    else {
        ESP_LOGI(TAG, "speaker ready");
        if (settings_get_int("sound", 1)) play(3);                 // a short hello at start-up: proof the speaker works
    }
    for (;;) {
        int kind;
        xQueueReceive(s_q, &kind, portMAX_DELAY);
        if (s_dev) play(kind);
    }
}

void audio_start(void)
{
    s_q = xQueueCreate(4, sizeof(int));
    task_start("audio", audio_task, 6144, 3, -1, true);
}

void audio_chime(int kind)
{
    if (s_q && settings_get_int("sound", 1)) xQueueSend(s_q, &kind, 0);
}
