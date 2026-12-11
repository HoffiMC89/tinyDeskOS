// Starting background tasks, and a regular report of how much memory each one really needs.
#pragma once

#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// `external`: the stack lives in external memory, which leaves the scarce internal memory for the
// Wi-Fi link. Only for tasks that never read or write flash themselves (settings are fine: they
// are kept in memory and saved by their own task). `core` -1: either core.
bool task_start(const char *name, TaskFunction_t fn, uint32_t stack, int prio, int core, bool external);
void task_report_start(void);       // logs memory and unused stack two minutes after start, then every 10 minutes
