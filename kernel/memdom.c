/* Domain accounting inside the IDF FreeRTOS heap port. */
#include "freertos/memdom.h"
#include "esp_cpu.h"
#include <stdint.h>
#include <string.h>

enum {
    KIB = 1024, BUCKETS = 64,
    /* Separate shares: many small blocks of A must not use up the records of B. */
    RECORDS_A = 144, RECORDS_B = 48, MAX_RECORDS = RECORDS_A + RECORDS_B,
    PSRAM_MIN = 2048 * KIB, PSRAM_STEP = 512 * KIB, PSRAM_MAX = 7680 * KIB,
    SRAM_A = 304 * KIB, SRAM_B = 24 * KIB,
};

typedef struct {
    void *ptr;
    size_t charge;
    uint8_t owner, bank;
    uint16_t next;
} Record;

typedef struct {
    MemDomainStats stats;
} Domain;

#define SRAM_CAPS (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
#define PSRAM_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)

static Domain domains[DOMAIN_COUNT];
/* Index zero terminates both the free list and the pointer hash chains. */
static Record records[MAX_RECORDS + 1];
static uint16_t free_head, buckets[BUCKETS];
#if CONFIG_FREERTOS_MEMDOM_GUARD
/* A watchpoint covers at most 64 naturally aligned bytes. */
enum { GUARD_BYTES = 64 };
static _Alignas(GUARD_BYTES) struct {
    uint8_t head[GUARD_BYTES];
    uint8_t blocks[MEM_POOL_BLOCKS][MEM_POOL_BYTES];
    uint8_t tail[GUARD_BYTES];
} guarded;
_Static_assert(sizeof(guarded) == sizeof(guarded.blocks) + 2 * GUARD_BYTES, "Guards must touch the pool");
#define reserve guarded.blocks
#else
static _Alignas(16) uint8_t reserve[MEM_POOL_BLOCKS][MEM_POOL_BYTES];
#endif
static uint32_t available;
static bool initialized;

static void init_locked(void)
{
    if (initialized) return;
    memset(buckets, 0, sizeof(buckets));
    for (unsigned i = 1; i < MAX_RECORDS; ++i) records[i].next = i + 1;
    records[MAX_RECORDS].next = 0;
    free_head = 1;
    available = (1u << MEM_POOL_BLOCKS) - 1u;
    for (unsigned i = DOMAIN_A; i <= DOMAIN_B; ++i) {
        Domain *domain = &domains[i];
        domain->stats.record_limit = i == DOMAIN_A ? RECORDS_A : RECORDS_B;
        for (unsigned j = 0; j < MEM_BANKS; ++j) {
            MemBankStats *s = &domain->stats.bank[j];
            s->hard_limit = j == MEM_SRAM ? (i == DOMAIN_A ? SRAM_A : SRAM_B) : PSRAM_MAX;
            if (MEMDOM_MODE == 1) s->hard_limit = SIZE_MAX;
            s->limit = s->hard_limit;
        }
    }
    if (MEMDOM_MODE >= 5) domains[DOMAIN_A].stats.bank[MEM_PSRAM].limit = PSRAM_MIN;
    initialized = true;
}

size_t xMemDomainMetadataBytes(void)
{
    return sizeof(domains) + sizeof(records) + sizeof(buckets) + sizeof(free_head)
           + sizeof(available) + sizeof(initialized) + xMemDomainSchedulerBytes();
}

BaseType_t xMemDomainStats(UBaseType_t domain, MemDomainStats *out)
{
    if (!out || domain >= DOMAIN_COUNT || portCHECK_IF_IN_ISR()) return pdFALSE;
    vMemDomainLock();
    init_locked();
    *out = domains[domain].stats;
    vMemDomainUnlock();
    return pdTRUE;
}

/* Start a measurement epoch only after test tasks and their Idle cleanup finish. */
BaseType_t xMemDomainResetMetrics(void)
{
    if (portCHECK_IF_IN_ISR() || uxMemDomainChargeTarget() != DOMAIN_SYSTEM) return pdFALSE;
    vMemDomainLock();
    init_locked();
    for (unsigned id = DOMAIN_A; id <= DOMAIN_B; ++id) {
        for (unsigned bank = 0; bank < MEM_BANKS; ++bank) {
            const MemBankStats *stats = &domains[id].stats.bank[bank];
            if (stats->used || stats->pending || domains[id].stats.pool_live || uxMemDomainWaiters(id)) {
                vMemDomainUnlock();
                return pdFALSE;
            }
        }
    }
    memset(domains, 0, sizeof(domains));
    initialized = false;
    init_locked();
    vMemDomainUnlock();
    return pdTRUE;
}

BaseType_t xMemDomainPoolAddress(const void *ptr)
{
    return MEMDOM_MODE >= 4 && (uintptr_t)ptr - (uintptr_t)reserve < sizeof(reserve);
}

static void *pool_take_locked(void)
{
    MemDomainStats *stats = &domains[DOMAIN_B].stats;
    if (!available) {
        ++stats->pool_fallbacks;
        return NULL;
    }
    const unsigned index = __builtin_ctz(available);
    available &= ~(1u << index);
    ++stats->pool_hits;
    ++stats->pool_live;
    if (stats->pool_live > stats->pool_peak) stats->pool_peak = stats->pool_live;
    return reserve[index];
}

static unsigned bucket_for(const void *ptr)
{
    uintptr_t address = (uintptr_t)ptr;
    return ((address >> 4) ^ (address >> 12)) % BUCKETS;
}

/* Grow after a producer has actually waited for a release. Oversized single
 * requests may need more than one step even when the bank is empty. */
static bool fits_locked(MemBankStats *stats, size_t charge, bool waited)
{
    const size_t committed = stats->used + stats->pending;
    if (charge > stats->hard_limit - committed) return false;
    if (stats->limit < stats->hard_limit && (waited || charge > stats->limit)) {
        const size_t target = charge > stats->limit ? charge : stats->limit + PSRAM_STEP;
        const size_t rounded = (target + PSRAM_STEP - 1) / PSRAM_STEP * PSRAM_STEP;
        stats->limit = rounded < stats->hard_limit ? rounded : stats->hard_limit;
        ++stats->expansions;
    }
    return charge <= stats->limit - committed;
}

/* Called by tasks.c with the lock held. */
void vMemDomainRecordStall(UBaseType_t domain)
{
    ++domains[domain].stats.stalls;
}

static void retire_record_locked(unsigned owner, uint16_t slot)
{
    records[slot].next = free_head;
    free_head = slot;
    --domains[owner].stats.records;
}

static void *allocate_backend(unsigned owner, unsigned bank, size_t size, size_t charge,
                              uint32_t caps, uint16_t slot)
{
    /* Slot and pending bytes are reserved before leaving the critical section. */
    void *ptr = heap_caps_malloc(size, caps);
    Domain *domain = &domains[owner];
    MemBankStats *stats = &domain->stats.bank[bank];
    vMemDomainLock();
    stats->pending -= charge;
    if (ptr) {
        unsigned bucket = bucket_for(ptr);
        records[slot] = (Record){ptr, charge, owner, bank, buckets[bucket]};
        buckets[bucket] = slot;
        stats->used += charge;
        if (stats->used > stats->peak) stats->peak = stats->used;
    } else {
        retire_record_locked(owner, slot);
        ++stats->no_block;
        vMemDomainWake(owner, bank);
    }
    vMemDomainUnlock();
    return ptr;
}

static void *allocate(size_t bytes, uint32_t caps, TickType_t wait)
{
    const unsigned owner = uxMemDomainChargeTarget();
    if (wait && (owner == DOMAIN_SYSTEM || xTaskGetSchedulerState() != taskSCHEDULER_RUNNING)) return NULL;
    if (owner == DOMAIN_SYSTEM) return heap_caps_malloc(bytes, caps);

    const unsigned bank = (caps & MALLOC_CAP_SPIRAM) ? MEM_PSRAM : MEM_SRAM;
    const size_t charge = (bytes + 15u) & ~(size_t)15u;
    Domain *domain = &domains[owner];
    MemBankStats *stats = &domain->stats.bank[bank];
    TimeOut_t timeout;
    bool waited = false;
    if (wait) vTaskSetTimeOutState(&timeout);
    vMemDomainLock();
    init_locked();
    for (;;) {
        if (MEMDOM_MODE >= 4 && owner == DOMAIN_B && caps == SRAM_CAPS && bytes <= MEM_POOL_BYTES) {
            void *ptr = pool_take_locked();
            if (ptr) {
                vMemDomainUnlock();
                return ptr;
            }
        }
        if (fits_locked(stats, charge, waited)) break;
        ++stats->quota;
        if (MEMDOM_MODE < 3 || !wait || charge > stats->hard_limit) {
            vMemDomainUnlock();
            return NULL;
        }
        if (xTaskCheckForTimeOut(&timeout, &wait)) {
            ++stats->timeouts;
            vMemDomainUnlock();
            return NULL;
        }
        const TickType_t start = xTaskGetTickCount();
        ++stats->waits;
        vMemDomainBlock(owner, bank, wait);
        vMemDomainUnlock();
        vMemDomainLock();
        vMemDomainUnblocked(owner);
        waited = true;
        stats->wait_ticks += xTaskGetTickCount() - start;
    }
    /* The shares add up to MAX_RECORDS, so a free slot always exists below the limit. */
    if (domain->stats.records >= domain->stats.record_limit) {
        ++stats->no_record;
        vMemDomainUnlock();
        return NULL;
    }
    uint16_t slot = free_head;
    free_head = records[slot].next;
    if (++domain->stats.records > domain->stats.record_peak) domain->stats.record_peak = domain->stats.records;
    stats->pending += charge;
    vMemDomainUnlock();
    return allocate_backend(owner, bank, bytes, charge, caps, slot);
}

void *pvMemDomainAlloc(size_t bytes, uint32_t caps, TickType_t wait)
{
    if (bytes == 0 || bytes > SIZE_MAX - 15 || wait == portMAX_DELAY) return NULL;
    if (caps == MALLOC_CAP_8BIT) caps |= MALLOC_CAP_INTERNAL;
    if (caps != SRAM_CAPS && caps != PSRAM_CAPS) return NULL;
    return allocate(bytes, caps, wait);
}

void *pvMemDomainAllocCaps(size_t bytes, uint32_t caps)
{
    if (bytes == 0 || bytes > SIZE_MAX - 15) return NULL;
    return allocate(bytes, caps, 0);
}

BaseType_t xMemDomainGuardCore(void)
{
#if CONFIG_FREERTOS_MEMDOM_GUARD
    const int core = esp_cpu_get_core_id();
    if (MEMDOM_MODE < 4 || esp_cpu_set_watchpoint(0, guarded.head, GUARD_BYTES, ESP_CPU_WATCHPOINT_STORE) != ESP_OK) {
        return pdFALSE;
    }
#if !CONFIG_FREERTOS_WATCHPOINT_END_OF_STACK /* That option owns the second watchpoint. */
    if (esp_cpu_set_watchpoint(1, guarded.tail, GUARD_BYTES, ESP_CPU_WATCHPOINT_STORE) != ESP_OK) return pdFALSE;
#endif
    return esp_cpu_get_core_id() == core;
#else
    return pdFALSE;
#endif
}

void vMemDomainFree(void *ptr)
{
    if (!ptr) return;
    vMemDomainLock();
    if (xMemDomainPoolAddress(ptr)) {
        const uintptr_t offset = (uintptr_t)ptr - (uintptr_t)reserve;
        const uint32_t bit = 1u << (offset / MEM_POOL_BYTES);
        if (offset % MEM_POOL_BYTES == 0 && !(available & bit)) {
            available |= bit;
            --domains[DOMAIN_B].stats.pool_live;
            vMemDomainWake(DOMAIN_B, MEM_SRAM);
        }
        vMemDomainUnlock();
        return;
    }

    uint16_t *link = &buckets[bucket_for(ptr)];
    while (*link && records[*link].ptr != ptr) link = &records[*link].next;
    if (!*link) {
        /* SYSTEM allocations, including the ones made before scheduler startup. */
        vMemDomainUnlock();
        heap_caps_free(ptr);
        return;
    }
    const uint16_t slot = *link;
    const Record old = records[slot];
    *link = old.next;
    vMemDomainUnlock();

    heap_caps_free(ptr);
    /* Another core may already have reused ptr. Retire the saved slot only. */
    vMemDomainLock();
    retire_record_locked(old.owner, slot);
    Domain *domain = &domains[old.owner];
    MemBankStats *stats = &domain->stats.bank[old.bank];
    stats->used -= old.charge;
    if (MEMDOM_MODE >= 5 && old.owner == DOMAIN_A && old.bank == MEM_PSRAM &&
        stats->limit > PSRAM_MIN && stats->used + stats->pending <= stats->limit / 2) {
        stats->limit = stats->used + stats->pending == 0 ? PSRAM_MIN : stats->limit - PSRAM_STEP;
        ++stats->contractions;
    }
    vMemDomainWake(old.owner, old.bank);
    vMemDomainUnlock();
}
