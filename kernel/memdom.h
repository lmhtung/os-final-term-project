#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { DOMAIN_SYSTEM, DOMAIN_A, DOMAIN_B, DOMAIN_COUNT };
enum { MEMWAIT_NONE, MEMWAIT_QUOTA };
enum { MEM_SRAM, MEM_PSRAM, MEM_BANKS };
enum { MEM_POOL_BLOCKS = 16, MEM_POOL_BYTES = 256 };

typedef struct {
    size_t used, pending, peak, limit, hard_limit;
    uint32_t quota, no_block, no_record, waits, timeouts, wait_ticks;
    uint32_t expansions, contractions;
} MemBankStats;

typedef struct {
    MemBankStats bank[MEM_BANKS];
    unsigned pool_live, pool_peak, pool_hits, pool_fallbacks;
    unsigned records, record_peak, record_limit, stalls;
} MemDomainStats;

#if CONFIG_FREERTOS_MEMDOM
#define MEMDOM_MODE CONFIG_FREERTOS_MEMDOM_MODE
BaseType_t xTaskCreatePinnedToCoreInDomain(TaskFunction_t fn, const char *name, uint32_t stack,
                                          void *arg, UBaseType_t priority, TaskHandle_t *handle,
                                          BaseType_t core, UBaseType_t domain);
UBaseType_t xTaskGetMemoryDomain(TaskHandle_t task);
void *pvMemDomainAlloc(size_t bytes, uint32_t caps, TickType_t wait);
void vMemDomainFree(void *ptr);
/* Any capability set, never waits. Used by the FreeRTOS ...WithCaps functions. */
void *pvMemDomainAllocCaps(size_t bytes, uint32_t caps);
/* Arm the pool guard watchpoints on the calling core. */
BaseType_t xMemDomainGuardCore(void);
BaseType_t xMemDomainStats(UBaseType_t domain, MemDomainStats *out);
BaseType_t xMemDomainResetMetrics(void);
size_t xMemDomainMetadataBytes(void);
BaseType_t xMemDomainPoolAddress(const void *ptr);

/* Internal calls between tasks.c and the heap port. */
UBaseType_t uxMemDomainChargeTarget(void);
void vMemDomainLock(void);
void vMemDomainUnlock(void);
void vMemDomainBlock(UBaseType_t domain, unsigned bank, TickType_t ticks);
void vMemDomainUnblocked(UBaseType_t domain);
void vMemDomainWake(UBaseType_t domain, unsigned bank);
UBaseType_t uxMemDomainWaiters(UBaseType_t domain);
UBaseType_t uxMemDomainSetChargeTarget(UBaseType_t domain);
void vMemDomainRecordStall(UBaseType_t domain);
size_t xMemDomainSchedulerBytes(void);
#else
#define MEMDOM_MODE 0
#endif

#ifdef __cplusplus
}
#endif
