/* Cases of the proposal that the boot tests do not cover. The supervisor is app_main,
 * a SYSTEM task of priority 1 on core 0. It only sleeps, observes and gives signals. */
#include "demo.h"
#include "esp_cpu.h"
#include "esp_freertos_hooks.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/timers.h"
#include <stdio.h>
#include <stdlib.h>

#if !CONFIG_MEMDOM_EXTENDED_TESTS
bool kernel_extended_tests(void)
{
    return true;
}
#else

enum { STEP_MS = 5000, UNIT = 1024 };
static TaskHandle_t supervisor;
static volatile bool passed;

static bool run_worker(TaskFunction_t fn, const char *name, unsigned owner, int core)
{
    passed = false;
    return create_worker(fn, name, NULL, 4, NULL, core, owner) == pdPASS &&
           ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(STEP_MS * 4)) && passed;
}

static void finish(bool ok)
{
    passed = ok;
    xTaskNotifyGive(supervisor);
    vTaskDelete(NULL);
}

static void ignore_timer(TimerHandle_t timer)
{
    (void)timer;
}

static void idle_child(void *arg)
{
    (void)arg;
    vTaskSuspend(NULL);
}

/* Delete a task only after it has parked itself, for two reasons.
 * 1. A task deleted while it owns a block leaks the block, as in plain FreeRTOS.
 * 2. IDF FreeRTOS, also unmodified (M0): when a task is deleted from the other core just
 *    as it enters vTaskSuspend, it moves itself from the termination list to the
 *    suspended list. Idle then never frees its TCB and stack. */
static void delete_parked(TaskHandle_t task)
{
    if (!task) return;
    for (unsigned i = 0; i < 1000 && eTaskGetState(task) != eSuspended; ++i) vTaskDelay(1);
    vTaskDelete(task);
}

/* ---------------------------------------------------------------- benchmarks */

static volatile uint32_t switch_start;
static uint32_t *samples;
static volatile unsigned sample_count;

static void yield_partner(void *arg)
{
    TaskHandle_t peer = arg;
    while (sample_count < BENCH_SAMPLES) {
        switch_start = esp_cpu_get_cycle_count();
        taskYIELD();
    }
    xTaskNotifyGive(peer);
    vTaskDelete(NULL);
}

#if CONFIG_FREERTOS_MEMDOM && CONFIG_FREERTOS_MEMDOM_MODE >= 3
static void *volatile wake_block;
static volatile uint32_t wake_start;

static void wake_waiter(void *arg)
{
    TaskHandle_t releaser = arg;
    for (unsigned i = 0; i < BENCH_SAMPLES; ++i) {
        void *ptr = pvMemDomainAlloc(UNIT, EXTERNAL_CAPS, 1000);
        samples[i] = esp_cpu_get_cycle_count() - wake_start;
        wake_block = ptr;
        if (!ptr) break;
        xTaskNotifyGive(releaser);
    }
    vTaskDelete(NULL);
}

/* Same core, so both cycle counts come from one register. The waiter has the higher
 * priority: it blocks again before the releaser gets the CPU back. */
static bool bench_wake(void)
{
    MemDomainStats stats;
    xMemDomainStats(DOMAIN_A, &stats);
    MemBankStats *bank = &stats.bank[MEM_PSRAM];
    void *held = pvMemDomainAlloc(bank->hard_limit - bank->used - UNIT, EXTERNAL_CAPS, 0);
    wake_block = pvMemDomainAlloc(UNIT, EXTERNAL_CAPS, 0);
    bool ok = held && wake_block && create_worker(wake_waiter, "wake-waiter", xTaskGetCurrentTaskHandle(),
                                                  5, NULL, 1, DOMAIN_A) == pdPASS;
    for (unsigned i = 0; ok && i < BENCH_SAMPLES; ++i) {
        void *ptr = wake_block;
        wake_start = esp_cpu_get_cycle_count();
        vMemDomainFree(ptr);
        ok = ulTaskNotifyTake(pdTRUE, 2000) && wake_block;
    }
    vMemDomainFree(wake_block);
    vMemDomainFree(held);
    if (ok) report_cycles("KBENCH", "wake_after_free", UNIT, samples);
    return ok;
}
#endif

static void benchmarks(void *arg)
{
    (void)arg;
    /* Not charged to A, so that the wake benchmark can hold the whole budget. */
    samples = heap_caps_malloc(BENCH_SAMPLES * sizeof(*samples), EXTERNAL_CAPS);
    bool ok = samples != NULL;
    for (unsigned i = 0; ok && i < BENCH_SAMPLES; ++i) {
        TaskHandle_t child;
        const uint32_t start = esp_cpu_get_cycle_count();
        /* Lower priority on the same core: never runs, so vTaskDelete frees it at once. */
        ok = xTaskCreatePinnedToCore(idle_child, "pair", 2048, NULL, 1, &child, 1) == pdPASS;
        if (ok) vTaskDelete(child);
        samples[i] = esp_cpu_get_cycle_count() - start;
    }
    if (ok) report_cycles("KBENCH", "task_pair", 2048, samples);
    vTaskDelay(1);
    sample_count = 0;
    ok = ok && create_worker(yield_partner, "yield", xTaskGetCurrentTaskHandle(), 4, NULL, 1, DOMAIN_A) == pdPASS;
    if (ok) {
        taskYIELD();
        while (sample_count < BENCH_SAMPLES) {
            taskYIELD();
            samples[sample_count] = esp_cpu_get_cycle_count() - switch_start;
            ++sample_count;
        }
        ulTaskNotifyTake(pdTRUE, 1000);
        report_cycles("KBENCH", "context_switch", 0, samples);
    }
#if CONFIG_FREERTOS_MEMDOM && CONFIG_FREERTOS_MEMDOM_MODE >= 3
    ok = ok && bench_wake();
#endif
    heap_caps_free(samples);
    finish(ok);
}

/* ------------------------------------------------------- W1: object storm */

enum { STORM_SLOTS = 40, STORM_MS = 2000 };
typedef struct {
    uint8_t kind;
    void *handle;
} Slot;
static volatile bool storm_stop;
static volatile unsigned storm_ops, storm_denied, storm_live;
static volatile unsigned b_samples, b_failed, b_late, b_worst;
static portMUX_TYPE storm_lock = portMUX_INITIALIZER_UNLOCKED;

static bool storm_create(Slot *slot, uint32_t random)
{
    slot->kind = random % 10;
    switch (slot->kind) {
    case 0: slot->handle = xSemaphoreCreateBinary(); break;
    case 1: slot->handle = xTimerCreate("storm", 1000, pdFALSE, NULL, ignore_timer); break;
    case 2:
        if (xTaskCreatePinnedToCore(idle_child, "storm-child", 2048, NULL, 1, (TaskHandle_t *)&slot->handle,
                                    (random >> 8) & 1) != pdPASS) slot->handle = NULL;
        break;
    default: slot->handle = xQueueCreate(1 + (random >> 8) % 96, 128); break;
    }
    return slot->handle != NULL;
}

static void storm_delete(Slot *slot)
{
    if (!slot->handle) return;
    if (slot->kind == 0) vSemaphoreDelete(slot->handle);
    else if (slot->kind == 1) while (xTimerDelete(slot->handle, 10) != pdPASS) {}
    else if (slot->kind == 2) delete_parked(slot->handle);
    else vQueueDelete(slot->handle);
    slot->handle = NULL;
}

/* Only standard FreeRTOS calls. The task never names a domain. */
static void storm(void *arg)
{
    uint32_t random = (uint32_t)(uintptr_t)arg;
    Slot slots[STORM_SLOTS] = {0};
    unsigned ops = 0, denied = 0;
    while (!storm_stop) {
        random = random * 1664525u + 1013904223u;
        Slot *slot = &slots[(random >> 16) % STORM_SLOTS];
        if (slot->handle) {
            /* Keep pressure high: one occupied slot in four is recycled. */
            if ((random >> 24) % 4 == 0) storm_delete(slot);
        } else if (!storm_create(slot, random >> 4)) {
            ++denied;
            for (unsigned i = 0; i < 4; ++i) storm_delete(&slots[((random >> 8) + i) % STORM_SLOTS]);
        }
        if (++ops % 32 == 0) vTaskDelay(1);
    }
    for (unsigned i = 0; i < STORM_SLOTS; ++i) storm_delete(&slots[i]);
    portENTER_CRITICAL(&storm_lock);
    storm_ops += ops;
    storm_denied += denied;
    --storm_live;
    portEXIT_CRITICAL(&storm_lock);
    vTaskDelete(NULL);
}

static void storm_b(void *arg)
{
    (void)arg;
    TickType_t next = xTaskGetTickCount();
    while (!storm_stop) {
        const TickType_t scheduled = next;
        QueueHandle_t queue = xQueueCreate(8, 16);
        void *buffer = allocate_buffer(256, INTERNAL_CAPS, 0);
        ++b_samples;
        if (!queue || !buffer) ++b_failed;
        if (queue) vQueueDelete(queue);
        release_buffer(buffer);
        const unsigned ticks = xTaskGetTickCount() - scheduled;
        if (ticks > 10) ++b_late;
        if (ticks > b_worst) b_worst = ticks;
        vTaskDelayUntil(&next, 10);
    }
    portENTER_CRITICAL(&storm_lock);
    --storm_live;
    portEXIT_CRITICAL(&storm_lock);
    vTaskDelete(NULL);
}

static bool workload_storm(void)
{
    storm_stop = false;
    storm_live = 3;
    bool ok = create_worker(storm_b, "w1-B", NULL, 6, NULL, 1, DOMAIN_B) == pdPASS &&
              create_worker(storm, "w1-A0", (void *)0x1234, 4, NULL, 0, DOMAIN_A) == pdPASS &&
              create_worker(storm, "w1-A1", (void *)0x9876, 4, NULL, 1, DOMAIN_A) == pdPASS;
    size_t lowest = SIZE_MAX;
    for (unsigned i = 0; ok && i < STORM_MS / 10; ++i) {
        const size_t now = heap_caps_get_free_size(INTERNAL_CAPS);
        if (now < lowest) lowest = now;
        vTaskDelay(10);
    }
    storm_stop = true;
    for (unsigned i = 0; ok && storm_live && i < 2000; ++i) vTaskDelay(1);
    vTaskDelay(20); /* Idle frees the last tasks. */
    printf("W1,ms=%u,a_ops=%u,a_denied=%u,b_samples=%u,b_failed=%u,b_late=%u,b_worst_ticks=%u,sram_low=%u\n",
           STORM_MS, storm_ops, storm_denied, b_samples, b_failed, b_late, b_worst, (unsigned)lowest);
    return ok && !storm_live && storm_ops && b_samples;
}

/* ------------------------------------------------- hoard: SRAM runs out */

/* One task takes internal RAM until even 32 bytes are refused and keeps it for a while.
 * B goes on with its 10 ms period. Run once for a leaking task of A (what a quota must
 * contain) and once for SYSTEM, which has no quota (what only the reserve covers). */
static void hoarder(void *arg)
{
    (void)arg;
    void **head = NULL;
    size_t held = 0;
    for (size_t size = 8192; size >= 32;) { /* Large first: bytes run out before records do. */
        void **block = pvPortMalloc(size);
        if (!block) {
            size /= 2;
            continue;
        }
        *block = head;
        head = block;
        held += size;
    }
    const unsigned left = heap_caps_get_free_size(INTERNAL_CAPS);
    const unsigned before = b_failed, first = b_samples;
    vTaskDelay(300);
    const unsigned failed = b_failed - before, count = b_samples - first;
    while (head) {
        void **next = *head;
        vPortFree(head);
        head = next;
    }
    printf("HOARD,by=%s,held=%u,sram_free=%u,b_samples=%u,b_failed=%u\n", (const char *)arg, (unsigned)held, left,
           count, failed);
    finish(count >= 25 && (failed == 0 || MEMDOM_MODE < (*(const char *)arg == 'A' ? 2 : 4)));
}

static bool workload_hoard(const char *name, unsigned owner)
{
    storm_stop = false;
    storm_live = 1;
    passed = false;
    bool ok = create_worker(storm_b, "hoard-B", NULL, 6, NULL, 1, DOMAIN_B) == pdPASS;
    vTaskDelay(5);
    ok = ok && create_worker(hoarder, "hoarder", (void *)name, 4, NULL, 0, owner) == pdPASS &&
         ulTaskNotifyTake(pdTRUE, STEP_MS) && passed;
    storm_stop = true;
    for (unsigned i = 0; storm_live && i < 100; ++i) vTaskDelay(1);
    return ok && !storm_live;
}

/* ------------------------------------------------------ W3: fragmentation */

enum { FRAGMENTS = 90, TRIES = 8 };

static unsigned fragment_bank(uint32_t caps, size_t small, size_t large, size_t request, const char *name)
{
    static void *blocks[FRAGMENTS];
    unsigned count = 0, served = 0;
#if CONFIG_FREERTOS_MEMDOM
    const unsigned bank = caps == EXTERNAL_CAPS ? MEM_PSRAM : MEM_SRAM;
    MemDomainStats before, after;
#endif
    while (count < FRAGMENTS && heap_caps_get_free_size(caps) > 2 * large + 24 * 1024) {
        blocks[count] = allocate_buffer(count % 2 ? large : small, caps, 0);
        if (!blocks[count]) break;
        ++count;
    }
    for (unsigned i = 1; i < count; i += 2) {
        release_buffer(blocks[i]);
        blocks[i] = NULL;
    }
    const size_t free_bytes = heap_caps_get_free_size(caps);
    const size_t largest = heap_caps_get_largest_free_block(caps);
#if CONFIG_FREERTOS_MEMDOM
    xMemDomainStats(DOMAIN_A, &before);
#endif
    for (unsigned i = 0; i < TRIES; ++i) {
        void *ptr = allocate_buffer(request * (i + 1), caps, 0);
        if (ptr) ++served;
        release_buffer(ptr);
    }
    unsigned quota = 0, no_block = 0;
#if CONFIG_FREERTOS_MEMDOM
    xMemDomainStats(DOMAIN_A, &after);
    quota = after.bank[bank].quota - before.bank[bank].quota;
    no_block = after.bank[bank].no_block - before.bank[bank].no_block;
#else
    no_block = TRIES - served;
#endif
    for (unsigned i = 0; i < count; i += 2) release_buffer(blocks[i]);
    printf("W3,bank=%s,blocks=%u,free=%u,largest=%u,tries=%u,served=%u,quota=%u,no_block=%u\n", name, count,
           (unsigned)free_bytes, (unsigned)largest, TRIES, served, quota, no_block);
    return count >= 4 && served + quota + no_block == TRIES;
}

static void workload_fragments(void *arg)
{
    (void)arg;
    bool ok = fragment_bank(INTERNAL_CAPS, 1500, 6000, 24 * 1024, "SRAM");
    ok = fragment_bank(EXTERNAL_CAPS, 40000, 200000, 768 * 1024, "PSRAM") && ok;
    finish(ok);
}

#if CONFIG_FREERTOS_MEMDOM
/* --------------------------------------------------------- domain helpers */

static MemDomainStats stats_of(unsigned id)
{
    MemDomainStats stats;
    xMemDomainStats(id, &stats);
    return stats;
}

static bool wait_drained(unsigned id)
{
    for (unsigned i = 0; i < 300; ++i) {
        const MemDomainStats s = stats_of(id);
        if (!(s.bank[0].used + s.bank[1].used + s.bank[0].pending + s.bank[1].pending + s.pool_live + s.records)) {
            return true;
        }
        vTaskDelay(1);
    }
    return false;
}

/* Records: A keeps as many tiny blocks as it can. B must still get its own records. */
static void *tiny[256];
static unsigned tiny_count;

static void records_a(void *arg)
{
    (void)arg;
    while (tiny_count < 256 && (tiny[tiny_count] = pvPortMalloc(16))) ++tiny_count;
    xTaskNotifyGive(supervisor);
    ulTaskNotifyTake(pdTRUE, STEP_MS);
    while (tiny_count) vPortFree(tiny[--tiny_count]);
    finish(true);
}

static void records_b(void *arg)
{
    (void)arg;
    void *small = pvPortMalloc(128), *large = pvPortMalloc(1024);
    const bool ok = small && large;
    vPortFree(small);
    vPortFree(large);
    finish(ok);
}

static bool check_records(void)
{
    TaskHandle_t a;
    if (create_worker(records_a, "records-A", NULL, 4, &a, 1, DOMAIN_A) != pdPASS ||
        !ulTaskNotifyTake(pdTRUE, STEP_MS)) return false;
    const unsigned held = tiny_count;
    const MemDomainStats stats = stats_of(DOMAIN_A);
    const bool b_served = run_worker(records_b, "records-B", DOMAIN_B, 0);
    xTaskNotifyGive(a);
    const bool ok = ulTaskNotifyTake(pdTRUE, STEP_MS) && b_served && stats.records == stats.record_limit &&
                    stats.bank[MEM_SRAM].no_record == 1;
    printf("RECORDS,a_blocks=%u,a_bytes=%u,a_records=%u,b_alloc=%s,result=%s\n", held,
           (unsigned)stats.bank[MEM_SRAM].used, stats.records, b_served ? "OK" : "NULL", ok ? "PASS" : "FAIL");
    return ok;
}

/* ...WithCaps objects used to reach the heap without any charge except the TCB. */
static void caps_worker(void *arg)
{
    (void)arg;
    const MemDomainStats before = stats_of(DOMAIN_A);
    QueueHandle_t queue = xQueueCreateWithCaps(8, 64, EXTERNAL_CAPS);
    TaskHandle_t child = NULL;
    const BaseType_t created = xTaskCreatePinnedToCoreWithCaps(idle_child, "caps-child", 4096, NULL, 3, &child, 1,
                                                              INTERNAL_CAPS);
    vTaskDelay(2);
    const MemDomainStats held = stats_of(DOMAIN_A);
    if (queue) vQueueDeleteWithCaps(queue);
    if (created == pdPASS) vTaskDeleteWithCaps(child);
    const MemDomainStats after = stats_of(DOMAIN_A);
    const unsigned psram = held.bank[MEM_PSRAM].used - before.bank[MEM_PSRAM].used;
    const unsigned sram = held.bank[MEM_SRAM].used - before.bank[MEM_SRAM].used;
    const bool ok = queue && created == pdPASS && psram >= 8 * 64 + sizeof(StaticQueue_t) && sram >= 4096 + sizeof(StaticTask_t) &&
                    after.bank[MEM_PSRAM].used == before.bank[MEM_PSRAM].used &&
                    after.bank[MEM_SRAM].used == before.bank[MEM_SRAM].used && after.records == before.records;
    printf("CAPS,queue_psram=%u,task_sram=%u,refund=%s,result=%s\n", psram, sram,
           after.records == before.records ? "PASS" : "FAIL", ok ? "PASS" : "FAIL");
    finish(ok);
}

#if CONFIG_FREERTOS_MEMDOM_MODE >= 2
static void caps_self_delete(void *arg)
{
    (void)arg;
    vTaskDeleteWithCaps(NULL);
}

/* A WithCaps task that deletes itself while its domain is full. Without the SYSTEM charge in
 * prepare.py the clean-up task cannot be created and this task stays suspended forever. */
static void caps_full(void *arg)
{
    (void)arg;
    void *blocks[48];
    unsigned count = 0;
    const BaseType_t created = xTaskCreatePinnedToCoreWithCaps(caps_self_delete, "caps-self", 3072, NULL, 3, NULL, 1,
                                                              INTERNAL_CAPS);
    for (;;) { /* Priority 3 cannot run before this loop has taken the whole budget. */
        const MemBankStats s = stats_of(DOMAIN_A).bank[MEM_SRAM];
        const size_t room = s.limit - s.used;
        if (room < 16 || count == 48 || !(blocks[count] = pvPortMalloc(room > 8192 ? 8192 : room))) break;
        ++count;
    }
    const unsigned records = stats_of(DOMAIN_A).records;
    vTaskDelay(20);
    const bool ok = created == pdPASS && stats_of(DOMAIN_A).records == records - 2;
    while (count) vPortFree(blocks[--count]);
    printf("CAPS,self_delete_at_quota=%s\n", ok ? "PASS" : "FAIL");
    finish(ok);
}

/* Quota has room, the heap has no block of that size: fail at once, never wait.
 * Runs in B, because the soft limit of A (M5) would delay the large request first. */
static void no_block_worker(void *arg)
{
    (void)arg;
    enum { MIB = 1024 * 1024 };
    void *low = pvMemDomainAlloc(3 * MIB, EXTERNAL_CAPS, 0);
    void *middle = pvMemDomainAlloc(64 * 1024, EXTERNAL_CAPS, 0);
    vMemDomainFree(low);
    const size_t request = heap_caps_get_largest_free_block(EXTERNAL_CAPS) + 64 * 1024;
    const MemBankStats before = stats_of(DOMAIN_B).bank[MEM_PSRAM];
    const TickType_t start = xTaskGetTickCount();
    void *ptr = pvMemDomainAlloc(request, EXTERNAL_CAPS, 200);
    const TickType_t ticks = xTaskGetTickCount() - start;
    const MemBankStats after = stats_of(DOMAIN_B).bank[MEM_PSRAM];
    const bool ok = low && middle && !ptr && request < before.hard_limit - before.used && after.waits == before.waits &&
                    after.no_block == before.no_block + 1 && after.quota == before.quota &&
                    after.used == before.used && after.pending == 0;
    printf("NOBLOCK,request=%u,free=%u,ticks=%u,no_block_delta=%u,result=%s\n", (unsigned)request,
           (unsigned)heap_caps_get_free_size(EXTERNAL_CAPS), (unsigned)ticks,
           (unsigned)(after.no_block - before.no_block), ok ? "PASS" : "FAIL");
    vMemDomainFree(ptr);
    vMemDomainFree(middle);
    finish(ok);
}
#endif

#if CONFIG_FREERTOS_MEMDOM_MODE >= 3
/* ------------------------------------------------------- waiting (K3, M6) */

static bool is_waiting_quota(TaskHandle_t task)
{
    for (unsigned i = 0; i < 200; ++i) {
        TaskStatus_t status;
        vTaskGetInfo(task, &status, pdFALSE, eInvalid);
        if (status.eCurrentState == eBlocked && status.ucMemWaitReason == MEMWAIT_QUOTA) return true;
        vTaskDelay(1);
    }
    return false;
}

/* Holds the whole PSRAM budget of its domain in two parts. Each notification makes
 * it release the small part; the last one releases the rest. */
enum { HOLDER_GIVE = 1, HOLDER_END = 2 };
static void *volatile spare;
static volatile bool holder_ready;

static void holder(void *arg)
{
    (void)arg;
    const MemBankStats bank = stats_of(xTaskGetMemoryDomain(NULL)).bank[MEM_PSRAM];
    void *held = pvMemDomainAlloc(bank.hard_limit - bank.used - UNIT, EXTERNAL_CAPS, 0);
    spare = pvMemDomainAlloc(UNIT, EXTERNAL_CAPS, 0);
    holder_ready = held && spare;
    xTaskNotifyGive(supervisor);
    uint32_t event;
    do {
        xTaskNotifyWait(0, UINT32_MAX, &event, portMAX_DELAY);
        vMemDomainFree(spare);
        spare = NULL;
    } while (event != HOLDER_END);
    vMemDomainFree(held);
    finish(true);
}

static TaskHandle_t start_holder(UBaseType_t priority)
{
    TaskHandle_t task = NULL;
    holder_ready = false;
    if (create_worker(holder, "holder", NULL, priority, &task, 0, DOMAIN_A) != pdPASS ||
        !ulTaskNotifyTake(pdTRUE, STEP_MS) || !holder_ready) return NULL;
    return task;
}

static bool stop_holder(TaskHandle_t task)
{
    xTaskNotify(task, HOLDER_END, eSetValueWithOverwrite);
    return ulTaskNotifyTake(pdTRUE, STEP_MS) && passed;
}

static volatile unsigned served_order[3], served_count;

static void ordered_waiter(void *arg)
{
    void *ptr = pvMemDomainAlloc(UNIT, EXTERNAL_CAPS, 2000);
    if (ptr && served_count < 3) served_order[served_count++] = (unsigned)(uintptr_t)arg;
    vMemDomainFree(ptr);
    vTaskSuspend(NULL);
}

/* T23: A1 waits, A2 of the same domain releases. T25: three waiters with different
 * priorities on one core are served from the highest priority down. */
static bool check_waiters(void)
{
    TaskHandle_t a2 = start_holder(4), waiters[3] = {0};
    bool ok = a2 != NULL, blocked = ok;
    served_count = 0;
    for (unsigned i = 0; ok && i < 3; ++i) {
        ok = create_worker(ordered_waiter, "waiter", (void *)(uintptr_t)(i + 3), i + 3, &waiters[i], 1, DOMAIN_A) == pdPASS;
        blocked = ok && is_waiting_quota(waiters[i]) && blocked;
    }
    if (ok) xTaskNotify(a2, HOLDER_GIVE, eSetValueWithOverwrite);
    for (unsigned i = 0; ok && served_count < 3 && i < 500; ++i) vTaskDelay(1);
    const bool ordered = served_order[0] == 5 && served_order[1] == 4 && served_order[2] == 3;
    printf("T23,blocked=%s,woken=%s,result=%s\n", blocked ? "QUOTA" : "NO", served_count ? "YES" : "NO",
           blocked && served_count ? "PASS" : "FAIL");
    printf("T25,waiters=%u,order=%u-%u-%u,result=%s\n", served_count, served_order[0], served_order[1],
           served_order[2], ordered ? "PASS" : "FAIL");
    for (unsigned i = 0; i < 3; ++i) delete_parked(waiters[i]);
    return a2 && stop_holder(a2) && ok && blocked && ordered;
}

/* T28: contexts that must never block. */
enum { FROM_ISR, FROM_IDLE, FROM_TIMER, FROM_SUSPENDED, CONTEXTS };
static volatile uint8_t refused[CONTEXTS]; /* 0 not tried, 1 refused, 2 wrongly served */

static void try_wait(unsigned context)
{
    if (refused[context]) return;
    void *ptr = pvMemDomainAlloc(64, INTERNAL_CAPS, 10);
    refused[context] = ptr ? 2 : 1;
}

static void tick_probe(void)
{
    if (xPortInIsrContext()) try_wait(FROM_ISR);
}

static bool idle_probe(void)
{
    try_wait(FROM_IDLE);
    return true;
}

static void timer_probe(TimerHandle_t timer)
{
    (void)timer;
    try_wait(FROM_TIMER);
}

static void suspended_probe(void *arg)
{
    (void)arg;
    vTaskSuspendAll();
    try_wait(FROM_SUSPENDED);
    xTaskResumeAll();
    finish(true);
}

static bool check_contexts(void)
{
    TimerHandle_t timer = xTimerCreate("t28", 2, pdFALSE, NULL, timer_probe);
    bool ok = timer && xTimerStart(timer, 10) == pdPASS && run_worker(suspended_probe, "t28", DOMAIN_A, 1) &&
              esp_register_freertos_tick_hook_for_cpu(tick_probe, 1) == ESP_OK &&
              esp_register_freertos_idle_hook_for_cpu(idle_probe, 1) == ESP_OK;
    vTaskDelay(50);
    esp_deregister_freertos_tick_hook_for_cpu(tick_probe, 1);
    esp_deregister_freertos_idle_hook_for_cpu(idle_probe, 1);
    if (timer) xTimerDelete(timer, 10);
    for (unsigned i = 0; i < CONTEXTS; ++i) ok = ok && refused[i] == 1;
    printf("T28,isr=%u,idle=%u,timer=%u,suspended=%u,result=%s\n", refused[0], refused[1], refused[2], refused[3],
           ok ? "PASS" : "FAIL");
    return ok;
}

/* Two tasks each hold half of the budget and ask for more: hold and wait. */
static void hold_and_wait(void *arg)
{
    TaskHandle_t *peer = arg;
    const size_t half = stats_of(DOMAIN_B).bank[MEM_PSRAM].hard_limit / 2;
    void *first = pvMemDomainAlloc(half, EXTERNAL_CAPS, 0);
    xTaskNotifyGive(*peer);
    ulTaskNotifyTake(pdTRUE, STEP_MS);
    void *second = pvMemDomainAlloc(UNIT, EXTERNAL_CAPS, 60);
    vMemDomainFree(second);
    vTaskDelay(80); /* The peer must reach its own timeout without help. */
    vMemDomainFree(first);
    xTaskNotifyGive(supervisor);
    vTaskDelete(NULL);
}

static bool check_stall(void)
{
    static TaskHandle_t tasks[2];
    vTaskPrioritySet(NULL, 7); /* Both handles exist before either task runs. */
    bool ok = create_worker(hold_and_wait, "stall-0", &tasks[1], 4, &tasks[0], 0, DOMAIN_B) == pdPASS &&
              create_worker(hold_and_wait, "stall-1", &tasks[0], 4, &tasks[1], 0, DOMAIN_B) == pdPASS;
    vTaskPrioritySet(NULL, 1);
    ok = ok && ulTaskNotifyTake(pdFALSE, STEP_MS) && ulTaskNotifyTake(pdFALSE, STEP_MS);
    const MemDomainStats stats = stats_of(DOMAIN_B);
    ok = ok && stats.stalls == 1 && stats.bank[MEM_PSRAM].timeouts == 2 && stats_of(DOMAIN_A).stalls == 0;
    printf("STALL,detected=%u,timeouts=%u,result=%s\n", stats.stalls, (unsigned)stats.bank[MEM_PSRAM].timeouts,
           ok ? "PASS" : "FAIL");
    return ok;
}

/* Priority inversion through the budget. Low holds it and still has CPU work to do, an
 * unrelated SYSTEM task of middle priority takes the CPU, High waits for the budget. */
enum { LOW = 2, MIDDLE = 4, HIGH = 6, HOG_MS = 300, WORK_LOOPS = 600000 };
static volatile bool low_go, hog_done;
static volatile unsigned high_ticks;
static volatile bool high_served;

static void inversion_low(void *arg)
{
    (void)arg;
    const MemBankStats bank = stats_of(DOMAIN_A).bank[MEM_PSRAM];
    void *held = pvMemDomainAlloc(bank.hard_limit - bank.used, EXTERNAL_CAPS, 0);
    xTaskNotifyGive(supervisor);
    ulTaskNotifyTake(pdTRUE, STEP_MS);
    for (volatile unsigned i = 0; i < WORK_LOOPS; ++i) {}
    vMemDomainFree(held);
    vTaskSuspend(NULL);
}

static void inversion_hog(void *arg)
{
    xTaskNotifyGive((TaskHandle_t)arg); /* Low becomes ready, but cannot preempt this loop. */
    const TickType_t start = xTaskGetTickCount();
    while (xTaskGetTickCount() - start < HOG_MS) {}
    hog_done = true;
    vTaskDelete(NULL);
}

static void inversion_high(void *arg)
{
    (void)arg;
    const TickType_t start = xTaskGetTickCount();
    void *ptr = pvMemDomainAlloc(UNIT, EXTERNAL_CAPS, 2000);
    high_ticks = xTaskGetTickCount() - start;
    high_served = ptr != NULL;
    vMemDomainFree(ptr);
    xTaskNotifyGive(supervisor);
    vTaskSuspend(NULL);
}

static bool check_inversion(void)
{
    TaskHandle_t low = NULL, high = NULL;
    bool ok = create_worker(inversion_low, "low", NULL, LOW, &low, 1, DOMAIN_A) == pdPASS &&
              ulTaskNotifyTake(pdTRUE, STEP_MS) &&
              create_worker(inversion_high, "high", NULL, HIGH, &high, 1, DOMAIN_A) == pdPASS && is_waiting_quota(high);
    const unsigned during = ok ? uxTaskPriorityGet(low) : 0;
    ok = ok && create_worker(inversion_hog, "hog", low, MIDDLE, NULL, 1, DOMAIN_SYSTEM) == pdPASS &&
         ulTaskNotifyTake(pdTRUE, STEP_MS) && high_served;
    const bool before_hog = !hog_done;
    const unsigned after = ok ? uxTaskPriorityGet(low) : 0;
    while (ok && !hog_done) vTaskDelay(10);
    delete_parked(low);
    delete_parked(high);
    const bool inherits = MEMDOM_MODE >= 6;
    ok = ok && after == LOW && during == (inherits ? HIGH : LOW) && before_hog == inherits;
    printf("INVERSION,hog_ms=%u,high_wait_ticks=%u,low_prio_waiting=%u,low_prio_after=%u,served_before_hog_ends=%s,result=%s\n",
           HOG_MS, high_ticks, during, after, before_hog ? "YES" : "NO", ok ? "PASS" : "FAIL");
    return ok;
}

/* Six tasks of five priorities on both cores allocate, wait, time out and share a mutex at
 * random. Afterwards no task may keep a lent priority and no byte may stay charged. */
enum { MIXERS = 6, MIX_ROUNDS = 4000 };
static SemaphoreHandle_t mix_mutex;
static volatile unsigned mix_refused, mix_served, mix_bad;

static void mixer(void *arg)
{
    const unsigned id = (unsigned)(uintptr_t)arg;
    uint32_t random = 77u + id * 7919u;
    unsigned served = 0, refused = 0;
    for (unsigned i = 0; i < MIX_ROUNDS; ++i) {
        random = random * 1664525u + 1013904223u;
        const bool locked = (random >> 28) == 0 && xSemaphoreTake(mix_mutex, 2) == pdTRUE;
        const size_t size = 1024 * (1 + (random >> 8) % 2800);
        void *ptr = pvMemDomainAlloc(size, EXTERNAL_CAPS, (random >> 20) % 4);
        if (ptr) ++served;
        else ++refused;
        if ((random >> 24) % 8 == 0) vTaskDelay(1);
        else if ((random >> 24) % 8 < 3) taskYIELD();
        vMemDomainFree(ptr);
        if (locked) xSemaphoreGive(mix_mutex);
    }
    portENTER_CRITICAL(&storm_lock);
    mix_served += served;
    mix_refused += refused;
    --storm_live;
    portEXIT_CRITICAL(&storm_lock);
    vTaskSuspend(NULL);
}

static bool check_mix(void)
{
    TaskHandle_t tasks[MIXERS] = {0};
    mix_mutex = xSemaphoreCreateMutex();
    bool ok = mix_mutex != NULL;
    storm_live = MIXERS;
    for (unsigned i = 0; ok && i < MIXERS; ++i) {
        ok = create_worker(mixer, "mixer", (void *)(uintptr_t)i, 2 + i % 5, &tasks[i], i & 1, DOMAIN_A) == pdPASS;
    }
    for (unsigned i = 0; ok && storm_live && i < 6000; ++i) vTaskDelay(10);
    vTaskDelay(2);
    for (unsigned i = 0; i < MIXERS; ++i) {
        if (tasks[i] && uxTaskPriorityGet(tasks[i]) != 2 + i % 5) ++mix_bad;
        delete_parked(tasks[i]);
    }
    if (mix_mutex) vSemaphoreDelete(mix_mutex);
    const MemBankStats s = stats_of(DOMAIN_A).bank[MEM_PSRAM];
    ok = ok && !storm_live && mix_bad == 0 && mix_served && s.waits;
    printf("MIX,rounds=%u,served=%u,refused=%u,waits=%u,timeouts=%u,wrong_priority=%u,result=%s\n",
           MIXERS * MIX_ROUNDS, mix_served, mix_refused, (unsigned)s.waits, (unsigned)s.timeouts, mix_bad,
           ok ? "PASS" : "FAIL");
    return ok;
}

#if CONFIG_FREERTOS_MEMDOM_MODE >= 6
/* The loan must end on each of the ways out of the wait, and must survive a mutex give. */
static SemaphoreHandle_t mutex;
static volatile unsigned prio_after_give;

static void loan_waiter(void *arg)
{
    void *ptr = pvMemDomainAlloc(UNIT, EXTERNAL_CAPS, (TickType_t)(uintptr_t)arg);
    vMemDomainFree(ptr);
    vTaskSuspend(NULL);
}

static void loan_mutex(void *arg)
{
    (void)arg;
    /* The holder has released its small part. Keep it busy so that the next request waits. */
    void *plug = pvMemDomainAlloc(UNIT, EXTERNAL_CAPS, 0);
    xSemaphoreTake(mutex, portMAX_DELAY);
    xTaskNotifyGive(supervisor);
    ulTaskNotifyTake(pdTRUE, STEP_MS);
    xSemaphoreGive(mutex);
    prio_after_give = uxTaskPriorityGet(NULL);
    xTaskNotifyGive(supervisor);
    ulTaskNotifyTake(pdTRUE, STEP_MS);
    vMemDomainFree(plug);
    vTaskSuspend(NULL);
}

static bool loan_returned(TaskHandle_t task)
{
    for (unsigned i = 0; i < 200; ++i) {
        if (uxTaskPriorityGet(task) == LOW) return true;
        vTaskDelay(1);
    }
    return false;
}

static bool check_loans(void)
{
    static const char *const names[] = {"timeout", "delete", "suspend", "free"};
    TaskHandle_t low = start_holder(LOW), worker = NULL;
    bool all = low != NULL, results[4] = {0};
    for (unsigned way = 0; low && way < 4; ++way) {
        TaskHandle_t high = NULL;
        bool ok = create_worker(loan_waiter, "loan-high", (void *)(uintptr_t)(way == 0 ? 50 : 3000), HIGH, &high, 1,
                                DOMAIN_A) == pdPASS && is_waiting_quota(high) && uxTaskPriorityGet(low) == HIGH;
        if (way == 1) vTaskDelete(high);
        if (way == 2) vTaskSuspend(high);
        if (way == 3) xTaskNotify(low, HOLDER_GIVE, eSetValueWithOverwrite);
        ok = ok && loan_returned(low);
        if (way != 1) delete_parked(high);
        results[way] = ok;
        all = all && ok;
    }
    /* Mutex: hold it, get a loan, give it back. The loan must remain. */
    mutex = xSemaphoreCreateMutex();
    bool kept = false;
    TaskHandle_t high = NULL;
    if (low && mutex && create_worker(loan_mutex, "loan-mutex", NULL, LOW, &worker, 1, DOMAIN_A) == pdPASS &&
        ulTaskNotifyTake(pdTRUE, STEP_MS) &&
        create_worker(loan_waiter, "loan-mutex-high", (void *)3000, HIGH, &high, 1, DOMAIN_A) == pdPASS) {
        kept = is_waiting_quota(high) && uxTaskPriorityGet(worker) == HIGH;
        xTaskNotifyGive(worker);
        kept = ulTaskNotifyTake(pdTRUE, STEP_MS) && kept && prio_after_give == HIGH;
        xTaskNotifyGive(worker);
        kept = loan_returned(worker) && kept;
    }
    delete_parked(high);
    delete_parked(worker);
    if (mutex) vSemaphoreDelete(mutex);
    all = low && stop_holder(low) && all && kept;
    printf("LOAN,%s=%u,%s=%u,%s=%u,%s=%u,mutex_kept=%u,result=%s\n", names[0], results[0], names[1], results[1],
           names[2], results[2], names[3], results[3], kept, all ? "PASS" : "FAIL");
    return all;
}
#endif
#endif
#endif /* CONFIG_FREERTOS_MEMDOM */

#if CONFIG_MEMDOM_GUARD_TRIP
/* B writes one byte past the last block of its own pool. */
static void overrun(void *arg)
{
    (void)arg;
    uint8_t *last = NULL;
    for (unsigned i = 0; i < MEM_POOL_BLOCKS; ++i) {
        uint8_t *block = pvPortMalloc(MEM_POOL_BYTES);
        if (xMemDomainPoolAddress(block) && block > last) last = block;
    }
    puts("GUARD,trip=EXPECT_PANIC");
    vTaskDelay(20);
    last[MEM_POOL_BYTES] = 0;
    puts("GUARD,trip=MISSED");
    finish(false);
}
#endif

static UBaseType_t idle_tasks;

static bool step(const char *name, bool ok)
{
#if CONFIG_FREERTOS_MEMDOM
    const bool clean = wait_drained(DOMAIN_A) && wait_drained(DOMAIN_B) && xMemDomainResetMetrics() == pdTRUE;
#else
    vTaskDelay(20);
    const bool clean = heap_caps_check_integrity_all(true);
#endif
    /* Also meaningful for the unmodified kernel, which has no accounting. */
    if (uxTaskGetNumberOfTasks() != idle_tasks) {
        printf("ZOMBIE,step=%s,tasks=%u\n", name, (unsigned)(uxTaskGetNumberOfTasks() - idle_tasks));
        print_memtop();
    }
#if CONFIG_FREERTOS_MEMDOM
    for (unsigned id = DOMAIN_A; !clean && id <= DOMAIN_B; ++id) {
        const MemDomainStats s = stats_of(id);
        printf("LEAK,domain=%u,records=%u,sram=%u,psram=%u,pending=%u,pool=%u\n", id, s.records, (unsigned)s.bank[0].used,
               (unsigned)s.bank[1].used, (unsigned)(s.bank[0].pending + s.bank[1].pending), s.pool_live);
    }
#endif
    if (!ok || !clean) printf("EXTENDED,step=%s,ok=%u,clean=%u,result=FAIL\n", name, ok, clean);
    return ok && clean;
}

bool kernel_extended_tests(void)
{
    supervisor = xTaskGetCurrentTaskHandle();
    ulTaskNotifyTake(pdTRUE, 0);
    idle_tasks = uxTaskGetNumberOfTasks();
    bool ok = step("bench", run_worker(benchmarks, "kbench", DOMAIN_A, 1));
#if CONFIG_FREERTOS_MEMDOM
    ok = ok && step("records", check_records());
    ok = ok && step("caps", run_worker(caps_worker, "caps", DOMAIN_A, 1));
#if CONFIG_FREERTOS_MEMDOM_MODE >= 2
    ok = ok && step("caps_full", run_worker(caps_full, "caps-full", DOMAIN_A, 1));
    ok = ok && step("no_block", run_worker(no_block_worker, "no-block", DOMAIN_B, 1));
#endif
#if CONFIG_FREERTOS_MEMDOM_MODE >= 3
    ok = ok && step("waiters", check_waiters());
    ok = ok && step("contexts", check_contexts());
    ok = ok && step("stall", check_stall());
    ok = ok && step("inversion", check_inversion());
    ok = ok && step("mix", check_mix());
#endif
#if CONFIG_FREERTOS_MEMDOM_MODE >= 6
    ok = ok && step("loans", check_loans());
#endif
#endif
    ok = ok && step("w1", workload_storm());
    ok = ok && step("hoard_a", workload_hoard("A", DOMAIN_A));
    ok = ok && step("hoard_system", workload_hoard("SYSTEM", DOMAIN_SYSTEM));
    ok = ok && step("w3", run_worker(workload_fragments, "w3", DOMAIN_A, 1));
    if (ok) puts("EXTENDED,result=PASS");
#if CONFIG_MEMDOM_GUARD_TRIP
    if (ok) run_worker(overrun, "overrun", DOMAIN_B, 1);
    ok = false; /* Reached only if the watchpoint did not fire. */
#endif
    return ok;
}
#endif
