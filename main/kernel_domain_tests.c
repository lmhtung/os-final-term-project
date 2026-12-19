#include "demo.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "freertos/timers.h"
#include "esp_cpu.h"
#include <stdio.h>
#include <stdlib.h>

static TaskHandle_t supervisor;
static bool checks_ok;

static int compare_cycles(const void *a, const void *b)
{
    uint32_t left = *(const uint32_t *)a;
    uint32_t right = *(const uint32_t *)b;
    return (left > right) - (left < right);
}

void report_cycles(const char *record, const char *op, unsigned bytes, uint32_t *cycles)
{
    qsort(cycles, BENCH_SAMPLES, sizeof(*cycles), compare_cycles);
    printf("%s,op=%s,bytes=%u,n=%u,p50=%lu,p99=%lu,max=%lu\n", record, op, bytes, BENCH_SAMPLES,
           (unsigned long)cycles[4999], (unsigned long)cycles[9899], (unsigned long)cycles[9999]);
}

static bool run_benchmark(void)
{
    uint32_t *cycles = allocate_buffer(BENCH_SAMPLES * sizeof(*cycles), EXTERNAL_CAPS, 0);
    if (!cycles) return false;
    const unsigned sizes[] = {32, 128, 256, 512, 1024, 0};
    for (unsigned test = 0; test < sizeof(sizes) / sizeof(sizes[0]); ++test) {
        for (unsigned i = 0; i < BENCH_SAMPLES; ++i) {
            const uint32_t start = esp_cpu_get_cycle_count();
            void *ptr;
            if (sizes[test]) {
                ptr = pvPortMalloc(sizes[test]);
                if (ptr) vPortFree(ptr);
            } else {
                ptr = xQueueCreate(8, 32);
                if (ptr) vQueueDelete(ptr);
            }
            const uint32_t elapsed = esp_cpu_get_cycle_count() - start;
            if (!ptr) {
                release_buffer(cycles);
                return false;
            }
            cycles[i] = elapsed;
        }
        report_cycles("BENCH", sizes[test] ? "alloc_free" : "queue_pair", sizes[test] ? sizes[test] : 256, cycles);
        vTaskDelay(1);
    }
    release_buffer(cycles);
    return true;
}

#if CONFIG_FREERTOS_MEMDOM
enum { HANDOFF_BYTES = 1024, WAIT_MS = 500, TIMEOUT_MS = 20 };
#if CONFIG_MEMDOM_EMULATED
/* QEMU ticks are uneven: a plain vTaskDelay(20) took 22 ticks or more in 136 of 3000 tries. */
enum { LATE_TICKS = 10 };
#else
enum { LATE_TICKS = 1 };
#endif
static void *handoff;

static MemBankStats bank_stats(unsigned owner, unsigned bank)
{
    MemDomainStats stats;
    xMemDomainStats(owner, &stats);
    return stats.bank[bank];
}

static void timer_callback(TimerHandle_t timer)
{
    (void)timer;
}

static void child_task(void *arg)
{
    TaskHandle_t parent = arg;
    xTaskNotify(parent, xTaskGetMemoryDomain(NULL), eSetValueWithOverwrite);
    vTaskDelete(NULL);
}

static bool check_objects(void)
{
    const MemBankStats before = bank_stats(DOMAIN_A, MEM_SRAM);
    QueueHandle_t queue = xQueueCreate(8, 32);
    SemaphoreHandle_t sem = xSemaphoreCreateBinary();
    EventGroupHandle_t events = xEventGroupCreate();
    StreamBufferHandle_t stream = xStreamBufferCreate(512, 1);
    TimerHandle_t timer = xTimerCreate("domain-test", 50, pdFALSE, NULL, timer_callback);
    const MemBankStats held = bank_stats(DOMAIN_A, MEM_SRAM);
    bool ok = queue && sem && events && stream && timer && held.used > before.used;
    if (queue) vQueueDelete(queue);
    if (sem) vSemaphoreDelete(sem);
    if (events) vEventGroupDelete(events);
    if (stream) vStreamBufferDelete(stream);
    if (timer && xTimerDelete(timer, 10) != pdPASS) ok = false;
    uint32_t inherited = DOMAIN_SYSTEM;
    if (xTaskCreate(child_task, "inherit", 2048, xTaskGetCurrentTaskHandle(), 4, NULL) != pdPASS ||
        xTaskNotifyWait(0, UINT32_MAX, &inherited, 100) != pdTRUE || inherited != DOMAIN_A) ok = false;
    for (int i = 0; i < 100 && bank_stats(DOMAIN_A, MEM_SRAM).used != before.used; ++i) vTaskDelay(1);
    const MemBankStats after = bank_stats(DOMAIN_A, MEM_SRAM);
    ok = ok && after.used == before.used && after.pending == 0;
    printf("CHECK,objects=%s,child_domain=%u,before=%u,held=%u,after=%u\n",
           ok ? "PASS" : "FAIL", (unsigned)inherited, before.used, held.used, after.used);
    return ok;
}

static bool check_queue_quota(void)
{
    /* Leave only 256 charged bytes for a normal dynamic queue request. */
    const MemBankStats before = bank_stats(DOMAIN_A, MEM_SRAM);
    size_t remaining = before.limit - before.used - 256;
    void *blocks[40];
    unsigned count = 0;
    while (remaining && count < sizeof(blocks) / sizeof(blocks[0])) {
        const size_t chunk = remaining > 8192 ? 8192 : remaining;
        void *ptr = pvPortMalloc(chunk);
        if (!ptr) break;
        blocks[count++] = ptr;
        remaining -= chunk;
    }
    const size_t largest = heap_caps_get_largest_free_block(INTERNAL_CAPS);
    QueueHandle_t queue = xQueueCreate(8, 32);
    const MemBankStats held = bank_stats(DOMAIN_A, MEM_SRAM);
    const bool ok = remaining == 0 && !queue && held.quota == before.quota + 1 &&
                    held.no_block == before.no_block && largest >= sizeof(StaticQueue_t) + 256;
    if (queue) vQueueDelete(queue);
    while (count) vPortFree(blocks[--count]);
    printf("T04,xQueueCreate=%s,quota_delta=%lu,largest_sram=%u,result=%s\n",
           queue ? "OK" : "NULL", (unsigned long)(held.quota - before.quota), largest, ok ? "PASS" : "FAIL");
    return ok && bank_stats(DOMAIN_A, MEM_SRAM).used == before.used;
}

static void blocked_child(void *arg)
{
    (void)arg;
    void *ptr = pvMemDomainAlloc(HANDOFF_BYTES, EXTERNAL_CAPS, WAIT_MS);
    vMemDomainFree(ptr);
    vTaskSuspend(NULL);
}

static bool see_waiter(TaskHandle_t worker, bool print)
{
    for (unsigned i = 0; i < 100; ++i) {
        TaskStatus_t status;
        vTaskGetInfo(worker, &status, pdFALSE, eInvalid);
        if (status.eCurrentState == eBlocked && status.ucMemWaitReason == MEMWAIT_QUOTA &&
            status.uxMemDomain == DOMAIN_A) {
            if (print) printf("MEMTOP,task=%s,domain=A,state=Blocked,reason=MEMWAIT_QUOTA\n", status.pcTaskName);
            return true;
        }
        vTaskDelay(1);
    }
    return false;
}

static bool check_wait(void)
{
    const size_t limit = bank_stats(DOMAIN_A, MEM_PSRAM).hard_limit;
    void *held = pvMemDomainAlloc(limit - HANDOFF_BYTES, EXTERNAL_CAPS, 0);
    handoff = pvMemDomainAlloc(HANDOFF_BYTES, EXTERNAL_CAPS, 0);
    bool ok = held && handoff;
    if (ok) {
        TickType_t start = xTaskGetTickCount();
        void *unexpected = pvMemDomainAlloc(HANDOFF_BYTES, EXTERNAL_CAPS, TIMEOUT_MS);
        TickType_t delta = xTaskGetTickCount() - start;
        ok = !unexpected && delta >= TIMEOUT_MS - 1 && delta <= TIMEOUT_MS + LATE_TICKS;
        vMemDomainFree(unexpected);
        printf("T24,timeout_ticks=%lu,result=%s\n", (unsigned long)delta, ok ? "PASS" : "FAIL");

        TaskHandle_t child;
        if (xTaskCreatePinnedToCore(blocked_child, "delete-wait", 3072, NULL, 5, &child, 1) == pdPASS) {
            const bool blocked = see_waiter(child, false);
            vTaskDelete(child);
            printf("T27,delete_blocked=%s\n", blocked ? "PASS" : "FAIL");
            ok = ok && blocked;
        } else ok = false;
    }
    for (unsigned i = 0; ok && i < CONFIG_MEMDOM_STRESS_ROUNDS; ++i) {
        /* SYSTEM releases a buffer charged to A after seeing A on the event list. */
        xTaskNotifyGive(supervisor);
        void *ptr = pvMemDomainAlloc(HANDOFF_BYTES, EXTERNAL_CAPS, WAIT_MS);
        if (ulTaskNotifyTake(pdTRUE, WAIT_MS) == 0 || !ptr) ok = false;
        handoff = ptr;
    }
    vMemDomainFree(handoff);
    handoff = NULL;
    vMemDomainFree(held);
    const MemBankStats after = bank_stats(DOMAIN_A, MEM_PSRAM);
    return ok && after.used == 0 && after.pending == 0 && after.timeouts == 1;
}

static void test_a(void *arg)
{
    (void)arg;
    checks_ok = xTaskGetMemoryDomain(NULL) == DOMAIN_A && run_benchmark() && check_objects();
    if (MEMDOM_MODE >= 2 && checks_ok) checks_ok = check_queue_quota();
    if (MEMDOM_MODE >= 3 && checks_ok) {
        vTaskSuspendAll();
        void *invalid = pvMemDomainAlloc(16, INTERNAL_CAPS, 1);
        xTaskResumeAll();
        checks_ok = !invalid;
        vMemDomainFree(invalid);
        if (checks_ok) checks_ok = check_wait();
    }
    xTaskNotify(supervisor, UINT32_MAX, eSetValueWithOverwrite);
    vTaskDelete(NULL);
}

static void test_b(void *arg)
{
    (void)arg;
    MemDomainStats before, after;
    xMemDomainStats(DOMAIN_B, &before);
    /* The 120-byte TCB of this task is itself eligible for the reserve. */
    const unsigned remaining = MEM_POOL_BLOCKS - before.pool_live;
    void *packets[MEM_POOL_BLOCKS + 1];
    bool ok = remaining > 0;
    for (unsigned i = 0; i <= remaining; ++i) {
        packets[i] = pvPortMalloc(MEM_POOL_BYTES);
        if (!packets[i] || !!xMemDomainPoolAddress(packets[i]) != (i < remaining)) ok = false;
    }
    for (unsigned i = 0; i <= remaining; ++i) vPortFree(packets[i]);
    xMemDomainStats(DOMAIN_B, &after);
    printf("POOL,initial=%u,peak=%u,fallbacks=%u,final=%u\n",
           before.pool_live, after.pool_peak, after.pool_fallbacks, after.pool_live);
    checks_ok = ok && after.pool_live == before.pool_live && after.pool_peak == MEM_POOL_BLOCKS &&
                after.pool_fallbacks == before.pool_fallbacks + 1;
    xTaskNotifyGive(supervisor);
    vTaskDelete(NULL);
}

static bool drained(unsigned id)
{
    for (int i = 0; i < 200; ++i) {
        MemDomainStats s;
        xMemDomainStats(id, &s);
        if (s.bank[0].used + s.bank[1].used + s.bank[0].pending + s.bank[1].pending + s.pool_live == 0) return true;
        vTaskDelay(1);
    }
    return false;
}
#else
static void test_a(void *arg)
{
    (void)arg;
    checks_ok = run_benchmark();
    xTaskNotifyGive(supervisor);
    vTaskDelete(NULL);
}
#endif

bool kernel_domain_tests(void)
{
    supervisor = xTaskGetCurrentTaskHandle();
#if CONFIG_FREERTOS_MEMDOM
    printf("KERNEL,metadata=%u,pool_bytes=%u\n", xMemDomainMetadataBytes(),
           MEMDOM_MODE >= 4 ? MEM_POOL_BLOCKS * MEM_POOL_BYTES : 0);
    TaskHandle_t worker;
    if (create_worker(test_a, "quota-probe", NULL, 4, &worker, 1, DOMAIN_A) != pdPASS) return false;
    unsigned cycles = 0;
    for (;;) {
        uint32_t event;
        if (!xTaskNotifyWait(0, UINT32_MAX, &event, pdMS_TO_TICKS(3000))) return false;
        if (event == UINT32_MAX) break;
        if (!see_waiter(worker, cycles == 0)) return false;
        vMemDomainFree(handoff);
        xTaskNotifyGive(worker);
        ++cycles;
        if (cycles % 100 == 0) vTaskDelay(1);
    }
    if (!checks_ok || !drained(DOMAIN_A)) return false;
    if (MEMDOM_MODE >= 3 && cycles != CONFIG_MEMDOM_STRESS_ROUNDS) return false;
    printf("CHECK,cross_core_cycles=%u,owner_refund=PASS\n", cycles);
    if (MEMDOM_MODE >= 4) {
        if (create_worker(test_b, "pool-probe", NULL, 4, NULL, 1, DOMAIN_B) != pdPASS ||
            !ulTaskNotifyTake(pdTRUE, 500) || !checks_ok || !drained(DOMAIN_B)) return false;
        puts("CHECK,reserve=PASS,fallback=PASS");
    }
    return xMemDomainResetMetrics() == pdTRUE;
#else
    if (create_worker(test_a, "native-probe", NULL, 4, NULL, 1, DOMAIN_A) != pdPASS) return false;
    if (!ulTaskNotifyTake(pdTRUE, 3000)) return false;
    vTaskDelay(2);
    return checks_ok;
#endif
}
