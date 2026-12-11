#include "tasks.h"

#include <stdio.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/idf_additions.h"

#define MAX_TASKS 16
static const char *TAG = "mem";
static struct { const char *name; TaskHandle_t h; uint32_t stack; bool external; } s_t[MAX_TASKS];
static int s_n;

bool task_start(const char *name, TaskFunction_t fn, uint32_t stack, int prio, int core, bool external)
{
    TaskHandle_t h = NULL;
    BaseType_t c = core < 0 ? tskNO_AFFINITY : core;
    BaseType_t ok = pdFAIL;
    if (external) ok = xTaskCreatePinnedToCoreWithCaps(fn, name, stack, NULL, prio, &h, c, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (ok != pdPASS) { external = false; ok = xTaskCreatePinnedToCore(fn, name, stack, NULL, prio, &h, c); }
    if (ok != pdPASS) { ESP_LOGE(TAG, "task %s did not start", name); return false; }
    if (s_n < MAX_TASKS) { s_t[s_n].name = name; s_t[s_n].h = h; s_t[s_n].stack = stack; s_t[s_n].external = external; s_n++; }
    return true;
}

// Short lines: the copy of the log that goes to the Mac keeps 200 characters of each.
static void report(void *arg)
{
    ESP_LOGI(TAG, "internal free %u KB, lowest ever %u KB, largest block %u KB; external free %u KB",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    for (int i = 0; i < s_n; i++)
        ESP_LOGI(TAG, "task %s: %u of %u bytes of stack never used%s", s_t[i].name, (unsigned)uxTaskGetStackHighWaterMark(s_t[i].h),
                 (unsigned)s_t[i].stack, s_t[i].external ? " (external memory)" : "");
}

static void first(void *arg)
{
    report(NULL);
    static esp_timer_handle_t every;
    const esp_timer_create_args_t a = { .callback = report, .name = "memrep" };
    if (esp_timer_create(&a, &every) == ESP_OK) esp_timer_start_periodic(every, 600 * 1000000ULL);
}

void task_report_start(void)
{
    static esp_timer_handle_t once;
    const esp_timer_create_args_t a = { .callback = first, .name = "memrep1" };
    if (esp_timer_create(&a, &once) == ESP_OK) esp_timer_start_once(once, 120 * 1000000ULL);
}
