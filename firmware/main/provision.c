#include "tasks.h"
#include "provision.h"

#include <stdio.h>
#include <string.h>
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "settings.h"

// Lines of the form "@deskos set <key> <value>" arriving on the USB serial port are stored in
// settings. Only the keys below are accepted, and values are never echoed or logged.
static const char *const KEYS[] = { "cal_url", "cal_me", "g_cid", "g_secret", "g_refresh", "hs_token", "tk_token", "tk_canvas", "tk_write", "cal2_url", "cal3_url", "cal4_url", "cal5_url" };

static void handle(char *line)
{
    char *key = line + 12, *val = strchr(key, ' ');
    if (strncmp(line, "@deskos set ", 12) != 0 || !val) return;
    *val++ = 0;
    for (size_t i = 0; i < sizeof(KEYS) / sizeof(KEYS[0]); i++) {
        if (strcmp(key, KEYS[i]) == 0) {
            bool ok = settings_set_str(key, val) == ESP_OK;
            printf("@deskos %s %s\n", ok ? "ok" : "failed", key);
            return;
        }
    }
    printf("@deskos refused %s\n", key);
}

static void provision_task(void *arg)
{
    static char line[640];
    size_t n = 0;
    uart_driver_install(UART_NUM_0, 2048, 0, 0, NULL, 0);
    for (;;) {
        uint8_t c;
        if (uart_read_bytes(UART_NUM_0, &c, 1, portMAX_DELAY) != 1) continue;
        if (c == '\n' || c == '\r') { line[n] = 0; if (n) handle(line); n = 0; }
        else if (n < sizeof(line) - 1) line[n++] = (char)c;
        else n = 0;                         // overlong line: drop it
    }
}

void provision_start(void) { task_start("provision", provision_task, 4096, 2, -1, true); }
