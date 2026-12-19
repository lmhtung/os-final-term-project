/* Shared by the kernel test files. Workers report through finish() and then end. */
#pragma once
#include "demo.h"

enum { STEP_MS = 5000, UNIT = 1024 };
extern TaskHandle_t supervisor; /* app_main, a SYSTEM task */
extern volatile bool passed;

static inline bool run_worker(TaskFunction_t fn, const char *name, unsigned owner, int core)
{
    passed = false;
    return create_worker(fn, name, NULL, 4, NULL, core, owner) == pdPASS &&
           ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(STEP_MS * 4)) && passed;
}

static inline void finish(bool ok)
{
    passed = ok;
    xTaskNotifyGive(supervisor);
    vTaskDelete(NULL);
}

static inline void idle_child(void *arg)
{
    (void)arg;
    vTaskSuspend(NULL);
}

/* Delete a task only after it has parked itself, for two reasons.
 * 1. A task deleted while it owns a block leaks the block, as in plain FreeRTOS.
 * 2. IDF FreeRTOS, also unmodified (M0): when a task is deleted from the other core just
 *    as it enters vTaskSuspend, it moves itself from the termination list to the
 *    suspended list. Idle then never frees its TCB and stack. */
static inline void delete_parked(TaskHandle_t task)
{
    if (!task) return;
    for (unsigned i = 0; i < 1000 && eTaskGetState(task) != eSuspended; ++i) vTaskDelay(1);
    vTaskDelete(task);
}

#if CONFIG_FREERTOS_MEMDOM
static inline MemDomainStats stats_of(unsigned id)
{
    MemDomainStats stats;
    xMemDomainStats(id, &stats);
    return stats;
}

/* T01 to T19. Each case returns all memory before the next one starts. */
bool kernel_contract_tests(bool (*step)(const char *name, bool ok));
#endif
