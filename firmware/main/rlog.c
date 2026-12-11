#include "rlog.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_private/panic_internal.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include "net.h"
#include "riscv/rvruntime-frames.h"
#include "settings.h"
#include "tasks.h"

#define TAIL_SIZE   4096            // survives a restart (not a power cut)
#define QUEUE_SIZE  (48 * 1024)     // waits for Wi-Fi; in external memory
#define MAGIC       0x444C4F47u
#define PACKET      1100

// Not cleared at start, so after a crash the last lines and the crash address are still here.
static __NOINIT_ATTR struct {
    uint32_t magic, head, crashed, pc, ra, sp;
    char reason[64];
    char tail[TAIL_SIZE];
} s_keep;

static char *s_q;                   // lines not sent yet
static volatile uint32_t s_w, s_r, s_lost;    // characters written and characters the Mac has confirmed, counted from the start
static char *s_before;              // the previous run's last lines, as found at start
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static vprintf_like_t s_uart;
static uint32_t s_boot;

// Caller holds s_mux. When the Mac has not listened for a long time the oldest lines make room.
static void q_put(char ch)
{
    if (!s_q) return;
    s_q[s_w % QUEUE_SIZE] = ch;
    s_w++;
    if (s_w - s_r > QUEUE_SIZE) { s_r = s_w - QUEUE_SIZE; s_lost++; }
}

// Caller holds s_mux.
static void keep_locked(const char *s, int n)
{
    for (int i = 0; i < n; i++) {
        s_keep.tail[s_keep.head % TAIL_SIZE] = s[i];
        s_keep.head++;
        q_put(s[i]);
    }
}

static void keep(const char *s, int n)
{
    portENTER_CRITICAL(&s_mux);
    keep_locked(s, n);
    portEXIT_CRITICAL(&s_mux);
}

// Every task that logs comes through here, some with very little stack (the event task has
// 2.3 KB). So the line is built in one shared buffer, not on the caller's stack, and the
// formatting runs before the normal output: the two never stack on top of each other.
static int hook(const char *fmt, va_list ap)
{
    static char line[200];
    va_list copy;
    va_copy(copy, ap);
    portENTER_CRITICAL(&s_mux);
    int n = vsnprintf(line, sizeof(line), fmt, copy);
    if (n > 0) keep_locked(line, n < (int)sizeof(line) ? n : (int)sizeof(line) - 1);
    portEXIT_CRITICAL(&s_mux);
    va_end(copy);
    return s_uart ? s_uart(fmt, ap) : n;
}

// Linked in place of the system's crash handler (see CMakeLists.txt): notes where it happened,
// then lets the system carry on as before.
void __real_esp_panic_handler(panic_info_t *info);
void __wrap_esp_panic_handler(panic_info_t *info)
{
    if (s_keep.magic == MAGIC && !s_keep.crashed) {
        const RvExcFrame *f = info->frame;
        s_keep.crashed = 1;
        s_keep.pc = (uint32_t)(uintptr_t)info->addr;
        s_keep.ra = f ? f->ra : 0;
        s_keep.sp = f ? f->sp : 0;
        const char *r = info->reason ? info->reason : "?";
        size_t i = 0;
        for (; r[i] && i < sizeof(s_keep.reason) - 1; i++) s_keep.reason[i] = r[i];
        s_keep.reason[i] = 0;
    }
    __real_esp_panic_handler(info);
}

static const char *why(void)
{
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return "power was connected";
    case ESP_RST_SW:       return "restarted itself (update or recovery)";
    case ESP_RST_PANIC:    return "software crash";
    case ESP_RST_BROWNOUT: return "power dipped too low";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "watchdog (it hung)";
    default:               return "reset button or USB";
    }
}

void rlog_init(void)
{
    s_boot = esp_random();
    bool kept = s_keep.magic == MAGIC && esp_reset_reason() != ESP_RST_POWERON;
    s_q = heap_caps_malloc(QUEUE_SIZE, MALLOC_CAP_SPIRAM);
    char head[240] = "";
    if (kept) {                                     // save the previous run's tail before it is overwritten
        s_before = heap_caps_malloc(TAIL_SIZE + 1, MALLOC_CAP_SPIRAM);
        if (s_before) {
            uint32_t n = s_keep.head < TAIL_SIZE ? s_keep.head : TAIL_SIZE, from = s_keep.head - n;
            for (uint32_t i = 0; i < n; i++) s_before[i] = s_keep.tail[(from + i) % TAIL_SIZE];
            s_before[n] = 0;
        }
        if (s_keep.crashed) {
            s_keep.reason[sizeof(s_keep.reason) - 1] = 0;
            snprintf(head, sizeof(head), "== previous run crashed: %s, at 0x%08lx, called from 0x%08lx, stack 0x%08lx\n", s_keep.reason,
                     (unsigned long)s_keep.pc, (unsigned long)s_keep.ra, (unsigned long)s_keep.sp);
        }
    }
    memset(&s_keep, 0, sizeof(s_keep));
    s_keep.magic = MAGIC;
    char line[160];
    int n = snprintf(line, sizeof(line), "== tinyDeskOS %s started: %s\n", esp_app_get_description()->version, why());
    keep(line, n);
    if (head[0]) keep(head, (int)strlen(head));
    if (s_before && s_before[0]) {
        static const char a[] = "== last lines of the previous run:\n", b[] = "\n== end of the previous run\n";
        keep(a, sizeof(a) - 1);
        portENTER_CRITICAL(&s_mux);                 // into the queue only: the tail is for this run
        for (const char *p = s_before; *p; p++) q_put(*p);
        portEXIT_CRITICAL(&s_mux);
        keep(b, sizeof(b) - 1);
    }
    s_uart = esp_log_set_vprintf(hook);
}

// Must not log: a log line from here would feed itself.
// Each packet is sent again until the Mac confirms it, so nothing is lost when the Mac is not
// listening yet or the first packets after joining the Wi-Fi go astray. Unconfirmed lines wait in
// the queue (48 KB, several minutes of log).
static void task(void *arg)
{
    static char pkt[PACKET + 48];
    char host[64], ack[48];
    settings_get_str("hub", host, sizeof(host), "deskos-hub.local:8787");
    int port = 8787;
    char *colon = strchr(host, ':');
    if (colon) { *colon = 0; port = atoi(colon + 1); }
    port += 1;
    int sock = -1, fails = 0;
    struct sockaddr_in to = { 0 };
    int64_t resolved = 0;
    uint32_t seq = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(fails >= 3 ? 2000 : 200));        // nobody listening: ask again every 2 s
        if (s_w == s_r || !net_is_connected()) continue;
        int64_t now = esp_timer_get_time();
        if (!resolved || now - resolved > 60 * 1000000LL) {         // the Mac's address can change
            struct addrinfo hint = { .ai_family = AF_INET, .ai_socktype = SOCK_DGRAM }, *res = NULL;
            if (getaddrinfo(host, NULL, &hint, &res) == 0 && res) {
                to = *(struct sockaddr_in *)res->ai_addr;
                to.sin_port = htons(port);
                if (!resolved) netlog_add(host, "LOG");             // listed under Privacy with the other connections
                resolved = now;
            } else if (!resolved) { if (res) freeaddrinfo(res); vTaskDelay(pdMS_TO_TICKS(3000)); continue; }
            if (res) freeaddrinfo(res);
        }
        if (sock < 0) {
            sock = socket(AF_INET, SOCK_DGRAM, 0);
            if (sock < 0) continue;
            struct timeval wait = { .tv_usec = 400000 };
            setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
        }
        while (s_w != s_r) {
            int n = snprintf(pkt, 48, "DOS2 %08lx %lu %lu\n", (unsigned long)s_boot, (unsigned long)seq, (unsigned long)s_lost);
            portENTER_CRITICAL(&s_mux);
            uint32_t start = s_r, len = s_w - s_r;
            if (len > PACKET) len = PACKET;
            for (uint32_t i = 0; i < len; i++) pkt[n + i] = s_q[(start + i) % QUEUE_SIZE];
            portEXIT_CRITICAL(&s_mux);
            bool ok = false;
            if (sendto(sock, pkt, n + len, 0, (struct sockaddr *)&to, sizeof(to)) < 0) { close(sock); sock = -1; fails++; break; }
            for (int tries = 0; tries < 3 && !ok; tries++) {        // also skips answers to earlier packets
                int got = recvfrom(sock, ack, sizeof(ack) - 1, 0, NULL, NULL);
                if (got <= 0) break;
                ack[got] = 0;
                unsigned long b = 0, q = 0;
                ok = sscanf(ack, "ACK %lx %lu", &b, &q) == 2 && b == s_boot && q == seq;
            }
            if (!ok) { fails++; break; }
            fails = 0;
            seq++;
            portENTER_CRITICAL(&s_mux);
            if (s_r - start < len) s_r = start + len;               // unless those lines already made room
            portEXIT_CRITICAL(&s_mux);
        }
    }
}

void rlog_start(void)
{
    if (s_q) task_start("rlog", task, 6144, 2, -1, true);
}
