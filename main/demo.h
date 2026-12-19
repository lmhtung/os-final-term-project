#pragma once
#include <stdbool.h>
#include "freertos/memdom.h"

#define INTERNAL_CAPS (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
#define EXTERNAL_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)

enum { BENCH_SAMPLES = 10000 };

bool kernel_domain_tests(void);
bool kernel_extended_tests(void);
void report_cycles(const char *record, const char *op, unsigned bytes, uint32_t *cycles);
void print_memtop(void);
void poll_memtop_key(void); /* Typing m on the UART prints the same table. */
bool camera_demo_run(void);

static inline BaseType_t create_worker(TaskFunction_t fn, const char *name, void *arg,
                                       UBaseType_t priority, TaskHandle_t *handle, int core, unsigned owner)
{
#if CONFIG_FREERTOS_MEMDOM
    return xTaskCreatePinnedToCoreInDomain(fn, name, 4096, arg, priority, handle, core, owner);
#else
    (void)owner;
    return xTaskCreatePinnedToCore(fn, name, 4096, arg, priority, handle, core);
#endif
}

static inline void *allocate_buffer(size_t bytes, uint32_t caps, TickType_t wait)
{
#if CONFIG_FREERTOS_MEMDOM
    return pvMemDomainAlloc(bytes, caps, wait);
#else
    (void)wait;
    return heap_caps_malloc(bytes, caps);
#endif
}

static inline void release_buffer(void *ptr)
{
#if CONFIG_FREERTOS_MEMDOM
    vMemDomainFree(ptr);
#else
    heap_caps_free(ptr);
#endif
}
