// tinyDeskOS: a standalone desk dashboard for the Guition JC8012P4A1C.
#include "project.h"
#include "board.h"
#include "cp_update.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "focus_log.h"
#include "meet_log.h"
#include "guard.h"
#include "net.h"
#include "settings.h"
#include "tasks.h"
#include "ui.h"
#include "updater.h"
#include "wx_api.h"
#include "mkt_api.h"
#include "cal_api.h"
#include "provision.h"
#include "rlog.h"
#include "hs_api.h"
#include "tk_api.h"
#include "pf_api.h"

static const char *TAG = "deskos";

// How much internal RAM is left after each start-up step (it is the scarce one).
static void mem(const char *step)
{
    ESP_LOGI(TAG, "mem after %s: internal free %u KB, largest %u KB", step,
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
}

// One task fetches every data source in turn. They used to be five tasks that mostly waited for
// each other (only one download runs at a time) while each held its own stack in internal RAM.
static void data_task(void *arg)
{
    static struct { int (*step)(void); uint32_t due; } job[] = {
        { wx_step, 0 }, { mkt_step, 0 }, { cal_step, 0 }, { hs_step, 0 }, { pf_step, 0 }, { tk_step, 0 }, { cal2_step, 0 } };
    const int n = sizeof(job) / sizeof(job[0]);
    uint32_t seq = net_refresh_seq();
    for (;;) {
        net_wait_connected(portMAX_DELAY);
        if (net_refresh_seq() != seq) {                 // "Refresh now": everything is due
            seq = net_refresh_seq();
            for (int i = 0; i < n; i++) job[i].due = 0;
        }
        uint32_t one = net_refresh_take();              // a screen's own refresh button
        for (int i = 0; i < n; i++) if (one & (1u << i)) job[i].due = (uint32_t)(esp_timer_get_time() / 1000);
        for (int i = 0; i < n; i++) {
            uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
            if ((int32_t)(now - job[i].due) < 0) continue;
            int next = job[i].step();
            job[i].due = (uint32_t)(esp_timer_get_time() / 1000) + (next > 0 ? next : 1000);
        }
        uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
        int32_t wait = 60 * 1000;
        for (int i = 0; i < n; i++) if ((int32_t)(job[i].due - now) < wait) wait = (int32_t)(job[i].due - now);
        net_sleep(wait < 250 ? 250 : wait);             // returns early when "Refresh now" is pressed
    }
}

void app_main(void)
{
    rlog_init();        // keep every log line from here on, for the Mac
    mem("boot");
    ESP_ERROR_CHECK(settings_init());

    meet_log_init();    // how meeting warnings were answered (same rule)
    focus_log_init();   // the stored focus sessions (reads flash: must happen in this task)

    lv_display_t *disp;
    ESP_ERROR_CHECK(board_init(&disp));
    mem("board");
    if (board_lvgl_lock(1000)) {
        ui_start(disp);
        board_lvgl_unlock();
    }
    vTaskDelay(pdMS_TO_TICKS(50));  // let the first frame land before lighting the panel
    board_set_brightness(settings_get_int("brightness", 80));
    mem("ui");

    provision_start();

    cp_update_check();  // may restart after updating the Wi-Fi chip
    mem("wifi chip check");

    if (net_start() == ESP_OK) {
        rlog_start();
        updater_start();
        task_start("data", data_task, 12288, 2, -1, true);
    }
    guard_start();      // camera looks for movement and room light, if those are switched on
    if (guard_tripped() && board_lvgl_lock(1000)) {
        ui_notify(NOTE_ALERT, "Camera switched off", "The display restarted during a camera look. Locking now goes by touch alone; brightness stays as set.", UI_SCR_SETTINGS);
        board_lvgl_unlock();
    }
    mem("net + data tasks");
    task_report_start();
    ESP_LOGI(TAG, "tinyDeskOS running");
    ESP_LOGI(TAG, PROJECT_NAME ": free software, " PROJECT_LICENCE ". Source: " PROJECT_URL);
}
