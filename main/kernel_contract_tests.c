/* T01 to T19 of the test plan: who owns an object, who pays, and what a failure leaves
 * behind. Only FreeRTOS and domain calls are used. docs/05 maps every case. */
#include "kernel_tests.h"
#include "esp_cpu.h"
#include "esp_memory_utils.h"
#include "freertos/event_groups.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "freertos/timers.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#if CONFIG_MEMDOM_EXTENDED_TESTS && CONFIG_FREERTOS_MEMDOM

enum { CHILD_STACK = 2048, FILL_BLOCKS = 48 };

static MemBankStats sram_of(unsigned id)
{
    return stats_of(id).bank[MEM_SRAM];
}

static bool same_charge(const MemDomainStats *a, const MemDomainStats *b)
{
    return a->records == b->records && a->pool_live == b->pool_live &&
           a->bank[MEM_SRAM].used == b->bank[MEM_SRAM].used && a->bank[MEM_PSRAM].used == b->bank[MEM_PSRAM].used &&
           a->bank[MEM_SRAM].pending == b->bank[MEM_SRAM].pending &&
           a->bank[MEM_PSRAM].pending == b->bank[MEM_PSRAM].pending;
}

/* Deleted tasks are freed by Idle, so give it time to run. */
static bool returns_to(unsigned id, const MemDomainStats *expected)
{
    for (unsigned i = 0; i < 300; ++i) {
        const MemDomainStats now = stats_of(id);
        if (same_charge(&now, expected)) return true;
        vTaskDelay(1);
    }
    return false;
}

static void result(const char *test, const char *details, bool ok)
{
    printf("%s,%s,result=%s\n", test, details, ok ? "PASS" : "FAIL");
}

/* ------------------------------------------------ T01, T02: domain of a task */

static volatile unsigned seen_domain;

static void report_domain(void *arg)
{
    seen_domain = xTaskGetMemoryDomain(NULL);
    xTaskNotifyGive((TaskHandle_t)arg);
    vTaskDelete(NULL);
}

static void t01_rules(void *arg)
{
    (void)arg;
    TaskHandle_t self = xTaskGetCurrentTaskHandle();
    const MemDomainStats before = stats_of(DOMAIN_A);
    const UBaseType_t tasks = uxTaskGetNumberOfTasks();
    const unsigned forbidden[] = {DOMAIN_SYSTEM, DOMAIN_B, DOMAIN_COUNT, 99};
    unsigned refused = 0;
    for (unsigned i = 0; i < sizeof(forbidden) / sizeof(forbidden[0]); ++i) {
        if (xTaskCreatePinnedToCoreInDomain(report_domain, "t01", CHILD_STACK, self, 5, NULL, 1, forbidden[i]) != pdPASS) {
            ++refused;
        }
    }
    const MemDomainStats after = stats_of(DOMAIN_A);
    bool ok = refused == 4 && same_charge(&before, &after) && uxTaskGetNumberOfTasks() == tasks;
    seen_domain = DOMAIN_COUNT;
    ok = ok && xTaskCreate(report_domain, "t01", CHILD_STACK, self, 5, NULL) == pdPASS &&
         ulTaskNotifyTake(pdTRUE, STEP_MS) && seen_domain == DOMAIN_A;
    char text[40];
    snprintf(text, sizeof(text), "child_domain=%u,refused=%u/4", seen_domain, refused);
    result("T01", text, ok);
    finish(ok);
}

static volatile bool first_charge_ok;
static void t02_child(void *arg)
{
    /* The very first statements of a task that the other core has just created. */
    seen_domain = xTaskGetMemoryDomain(NULL);
    const size_t before = sram_of(DOMAIN_B).used;
    void *ptr = pvPortMalloc(1024);
    first_charge_ok = ptr && sram_of(DOMAIN_B).used == before + 1024;
    vPortFree(ptr);
    xTaskNotifyGive(supervisor);
    (void)arg;
    vTaskDelete(NULL);
}

static bool check_t02(void)
{
    enum { ROUNDS = 200 };
    const MemDomainStats a = stats_of(DOMAIN_A), b = stats_of(DOMAIN_B);
    unsigned good = 0;
    for (unsigned i = 0; i < ROUNDS; ++i) {
        seen_domain = DOMAIN_COUNT;
        first_charge_ok = false;
        if (xTaskCreatePinnedToCoreInDomain(t02_child, "t02", CHILD_STACK, NULL, 8, NULL, 1, DOMAIN_B) != pdPASS ||
            !ulTaskNotifyTake(pdTRUE, STEP_MS)) break;
        const MemDomainStats now = stats_of(DOMAIN_A);
        if (seen_domain == DOMAIN_B && first_charge_ok && same_charge(&a, &now) && returns_to(DOMAIN_B, &b)) ++good;
    }
    char text[48];
    snprintf(text, sizeof(text), "rounds=%u,good=%u", ROUNDS, good);
    result("T02", text, good == ROUNDS);
    return good == ROUNDS;
}

#if CONFIG_FREERTOS_MEMDOM_MODE >= 2
/* ------------------------------------------- T03, T04, T07: a full domain */

typedef struct {
    void *blocks[FILL_BLOCKS];
    unsigned count;
} Fill;

/* Leave exactly `room` bytes of SRAM budget. */
static bool fill_budget(Fill *fill, size_t room)
{
    const MemBankStats s = sram_of(DOMAIN_A);
    size_t rest = s.limit - s.used - room;
    fill->count = 0;
    while (rest && fill->count < FILL_BLOCKS) {
        const size_t chunk = rest > 8192 ? 8192 : rest;
        if (!(fill->blocks[fill->count] = pvPortMalloc(chunk))) return false;
        ++fill->count;
        rest -= chunk;
    }
    return rest == 0;
}

static void empty_budget(Fill *fill)
{
    while (fill->count) vPortFree(fill->blocks[--fill->count]);
}

static void *record_blocks[160];

/* Creating a task takes two records: stack first, then TCB. */
static bool create_must_fail(void)
{
    TaskHandle_t child = NULL;
    const MemDomainStats before = stats_of(DOMAIN_A);
    const UBaseType_t tasks = uxTaskGetNumberOfTasks();
    const BaseType_t made = xTaskCreatePinnedToCore(idle_child, "t03", CHILD_STACK, NULL, 1, &child, 1);
    const MemDomainStats after = stats_of(DOMAIN_A);
    return made != pdPASS && !child && same_charge(&before, &after) && uxTaskGetNumberOfTasks() == tasks;
}

static void t03_rollback(void *arg)
{
    (void)arg;
    Fill fill;
    const MemDomainStats start = stats_of(DOMAIN_A);
    const bool stack = fill_budget(&fill, CHILD_STACK - 16) && create_must_fail();
    empty_budget(&fill);
    const uint32_t denied = sram_of(DOMAIN_A).quota;
    const bool tcb = fill_budget(&fill, CHILD_STACK + 64) && create_must_fail() &&
                     sram_of(DOMAIN_A).quota == denied + 1;
    empty_budget(&fill);
    unsigned count = 0;
    while (stats_of(DOMAIN_A).records + 1 < start.record_limit && count < 160 &&
           (record_blocks[count] = pvPortMalloc(16))) ++count;
    const uint32_t no_record = sram_of(DOMAIN_A).no_record;
    const bool metadata = create_must_fail() && sram_of(DOMAIN_A).no_record == no_record + 1;
    while (count) vPortFree(record_blocks[--count]);
    const MemDomainStats end = stats_of(DOMAIN_A);
    const bool ok = stack && tcb && metadata && same_charge(&start, &end);
    char text[48];
    snprintf(text, sizeof(text), "stack=%u,tcb=%u,record=%u", stack, tcb, metadata);
    result("T03", text, ok);
    finish(ok);
}

static void never_called(TimerHandle_t timer)
{
    (void)timer;
}

/* Returns how many of the dynamic constructors of FreeRTOS gave an object. */
static unsigned create_every_kind(void)
{
    unsigned made = 0;
    QueueHandle_t queue = xQueueCreate(8, 32);
    SemaphoreHandle_t sem = xSemaphoreCreateBinary(), mutex = xSemaphoreCreateMutex();
    EventGroupHandle_t events = xEventGroupCreate();
    StreamBufferHandle_t stream = xStreamBufferCreate(256, 1);
    MessageBufferHandle_t message = xMessageBufferCreate(256);
    TimerHandle_t timer = xTimerCreate("t07", 50, pdFALSE, NULL, never_called);
    if (queue) ++made, vQueueDelete(queue);
    if (sem) ++made, vSemaphoreDelete(sem);
    if (mutex) ++made, vSemaphoreDelete(mutex);
    if (events) ++made, vEventGroupDelete(events);
    if (stream) ++made, vStreamBufferDelete(stream);
    if (message) ++made, vMessageBufferDelete(message);
    if (timer) ++made, xTimerDelete(timer, portMAX_DELAY);
    return made;
}

static void t07_objects(void *arg)
{
    (void)arg;
    Fill fill;
    const MemDomainStats start = stats_of(DOMAIN_A);
    bool ok = fill_budget(&fill, 0);
    const MemDomainStats full = stats_of(DOMAIN_A);
    const unsigned made_full = create_every_kind();
    const uint32_t denied = sram_of(DOMAIN_A).quota - full.bank[MEM_SRAM].quota;
    MemDomainStats now = stats_of(DOMAIN_A);
    ok = ok && made_full == 0 && denied == 7 && same_charge(&full, &now);
    empty_budget(&fill);
    /* Two allocations per object: the first fits, the second does not. */
    ok = fill_budget(&fill, 160) && ok;
    const MemDomainStats tight = stats_of(DOMAIN_A);
    QueueHandle_t queue = xQueueCreateWithCaps(8, 64, INTERNAL_CAPS);
    StreamBufferHandle_t stream = xStreamBufferCreateWithCaps(512, 1, INTERNAL_CAPS);
    now = stats_of(DOMAIN_A);
    const bool partial = !queue && !stream && same_charge(&tight, &now);
    empty_budget(&fill);
    const unsigned made_free = create_every_kind();
    vTaskDelay(5);
    ok = ok && partial && made_free == 7 && returns_to(DOMAIN_A, &start);
    char text[64];
    snprintf(text, sizeof(text), "full=%u/7,partial_rollback=%u,after=%u/7", made_full, partial, made_free);
    result("T07", text, ok);
    finish(ok);
}

static volatile unsigned b_made;
static void t04_b(void *arg)
{
    (void)arg;
    b_made = create_every_kind();
    finish(b_made == 7);
}

static void t04_a(void *arg)
{
    (void)arg;
    Fill fill;
    const bool ok = fill_budget(&fill, 0) && create_every_kind() == 0;
    xTaskNotify(supervisor, ok ? 1 : 2, eSetValueWithOverwrite);
    ulTaskNotifyTake(pdTRUE, STEP_MS);
    empty_budget(&fill);
    finish(true);
}

static bool check_t04(void)
{
    TaskHandle_t a;
    uint32_t full = 0;
    if (create_worker(t04_a, "t04-A", NULL, 4, &a, 1, DOMAIN_A) != pdPASS) return false;
    xTaskNotifyWait(0, UINT32_MAX, &full, STEP_MS);
    const bool b = run_worker(t04_b, "t04-B", DOMAIN_B, 0);
    xTaskNotifyGive(a);
    const bool ok = ulTaskNotifyTake(pdTRUE, STEP_MS) && full == 1 && b;
    char text[40];
    snprintf(text, sizeof(text), "a_full=%u,b_objects=%u/7", full == 1, b_made);
    result("T04B", text, ok);
    return ok;
}
#endif

/* --------------------------------------- T05, T06: who frees, who is refunded */

static QueueHandle_t shared_queue;
static SemaphoreHandle_t shared_sem;
static void *shared_block;

static void t05_create(void *arg)
{
    (void)arg;
    shared_queue = xQueueCreate(8, 32);
    shared_sem = xSemaphoreCreateMutex();
    shared_block = pvPortMalloc(700);
    finish(shared_queue && shared_sem && shared_block);
}

static void t05_delete(void *arg)
{
    (void)arg;
    const MemDomainStats before = stats_of(DOMAIN_B);
    vQueueDelete(shared_queue);
    vSemaphoreDelete(shared_sem);
    vPortFree(shared_block);
    const MemDomainStats after = stats_of(DOMAIN_B);
    finish(same_charge(&before, &after));
}

static bool check_t05(void)
{
    const MemDomainStats start = stats_of(DOMAIN_A);
    bool ok = run_worker(t05_create, "t05-A", DOMAIN_A, 1);
    MemDomainStats held = stats_of(DOMAIN_A);
    for (unsigned i = 0; i < 300 && held.records != start.records + 3; ++i) {
        vTaskDelay(1); /* The creator goes away. Its objects stay charged to A. */
        held = stats_of(DOMAIN_A);
    }
    ok = ok && held.records == start.records + 3;
    const bool b_unchanged = run_worker(t05_delete, "t05-B", DOMAIN_B, 0);
    const bool refunded = returns_to(DOMAIN_A, &start);
    ok = ok && b_unchanged && refunded;
    char text[64];
    snprintf(text, sizeof(text), "held_after_creator=%u,a_refunded=%u,b_unchanged=%u",
             (unsigned)(held.bank[MEM_SRAM].used - start.bank[MEM_SRAM].used), refunded, b_unchanged);
    result("T05", text, ok);
    return ok;
}

static void self_delete_child(void *arg)
{
    (void)arg;
    vTaskDelete(NULL);
}

static TaskHandle_t volatile orphan;
static void t06_lifecycle(void *arg)
{
    (void)arg;
    enum { ROUNDS = 200 };
    const MemDomainStats start = stats_of(DOMAIN_A);
    unsigned good = 0;
    for (unsigned i = 0; i < ROUNDS; ++i) {
        TaskHandle_t other = NULL;
        bool ok = xTaskCreatePinnedToCore(self_delete_child, "t06-self", CHILD_STACK, NULL, 5, NULL, i & 1) == pdPASS;
        ok = xTaskCreatePinnedToCore(idle_child, "t06-other", CHILD_STACK, NULL, 5, &other, !(i & 1)) == pdPASS && ok;
        delete_parked(other);
        if (ok && returns_to(DOMAIN_A, &start)) ++good;
    }
    TaskHandle_t last = NULL;
    const bool made = xTaskCreatePinnedToCore(idle_child, "t06-system", CHILD_STACK, NULL, 5, &last, 0) == pdPASS;
    orphan = last; /* SYSTEM deletes this one. */
    char text[40];
    snprintf(text, sizeof(text), "rounds=%u,good=%u", ROUNDS, good);
    result("T06", text, good == ROUNDS && made);
    finish(good == ROUNDS && made);
}

static bool check_t06(void)
{
    const bool ok = run_worker(t06_lifecycle, "t06", DOMAIN_A, 1);
    delete_parked(orphan);
    return ok;
}

/* ------------------------------------ T09, T10, T11, T15, T16: the heap port */

static void t09_regions(void *arg)
{
    (void)arg;
    const MemDomainStats start = stats_of(DOMAIN_A);
    void *in = pvMemDomainAlloc(1000, INTERNAL_CAPS, 0);
    const MemDomainStats one = stats_of(DOMAIN_A);
    void *ex = pvMemDomainAlloc(100000, EXTERNAL_CAPS, 0);
    const MemDomainStats two = stats_of(DOMAIN_A);
    const bool internal = in && esp_ptr_internal(in), external = ex && esp_ptr_external_ram(ex);
    bool ok = internal && external &&
              one.bank[MEM_SRAM].used == start.bank[MEM_SRAM].used + 1008 &&
              one.bank[MEM_PSRAM].used == start.bank[MEM_PSRAM].used &&
              two.bank[MEM_PSRAM].used == start.bank[MEM_PSRAM].used + 100000 &&
              two.bank[MEM_SRAM].used == one.bank[MEM_SRAM].used;
    vMemDomainFree(in);
    vMemDomainFree(ex);
    /* No silent fallback to another kind of memory. */
    const uint32_t unsupported[] = {EXTERNAL_CAPS | MALLOC_CAP_INTERNAL, MALLOC_CAP_32BIT, MALLOC_CAP_RTCRAM, 0};
    unsigned refused = 0;
    for (unsigned i = 0; i < sizeof(unsupported) / sizeof(unsupported[0]); ++i) {
        void *ptr = pvMemDomainAlloc(64, unsupported[i], 0);
        if (!ptr) ++refused;
        vMemDomainFree(ptr);
    }
    void *huge = pvMemDomainAlloc(9 * 1024 * 1024, EXTERNAL_CAPS, 0);
    const MemDomainStats end = stats_of(DOMAIN_A);
    ok = ok && refused == 4 && !huge && same_charge(&start, &end);
    char text[80];
    snprintf(text, sizeof(text), "sram=%u,psram=%u,unsupported_refused=%u/4,oversize_refused=%u", internal, external,
             refused, huge == NULL);
    vMemDomainFree(huge);
    result("T09", text, ok);
    finish(ok);
}

static void t10_dma(void *arg)
{
    (void)arg;
    const MemDomainStats start = stats_of(DOMAIN_A);
    void *ptr = pvMemDomainAllocCaps(2048, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    const MemDomainStats held = stats_of(DOMAIN_A);
    const bool capable = ptr && esp_ptr_dma_capable(ptr) && (uintptr_t)ptr % 4 == 0;
    const unsigned charged = held.bank[MEM_SRAM].used - start.bank[MEM_SRAM].used;
    const bool ok = capable && charged == 2048;
    vMemDomainFree(ptr);
    char text[40];
    snprintf(text, sizeof(text), "dma_capable=%u,charged=%u", capable, charged);
    result("T10", text, ok);
    finish(ok);
}

static void t11_charge(void *arg)
{
    (void)arg;
    static const size_t sizes[] = {1, 15, 16, 17, 255, 256, 257, 4096, 10000};
    const MemDomainStats start = stats_of(DOMAIN_A);
    unsigned good = 0;
    for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        void *ptr = pvPortMalloc(sizes[i]);
        const MemDomainStats held = stats_of(DOMAIN_A);
        vPortFree(ptr);
        const MemDomainStats after = stats_of(DOMAIN_A);
        if (ptr && held.records == start.records + 1 && same_charge(&start, &after) &&
            held.bank[MEM_SRAM].used - start.bank[MEM_SRAM].used == (sizes[i] + 15) / 16 * 16) ++good;
    }
    void *zero = pvPortMalloc(0);
    const MemDomainStats end = stats_of(DOMAIN_A);
    const bool ok = good == 9 && !zero && same_charge(&start, &end);
    char text[40];
    snprintf(text, sizeof(text), "sizes=9,exact=%u,zero=%s", good, zero ? "PTR" : "NULL");
    result("T11", text, ok);
    finish(ok);
}

static void *system_block;
static void t15_routes(void *arg)
{
    (void)arg;
    const MemDomainStats start = stats_of(DOMAIN_B);
    /* Blocks without a record belong to nobody and must not change any account. */
    vPortFree(system_block);
    void *raw = heap_caps_malloc(128, INTERNAL_CAPS);
    vMemDomainFree(raw);
    MemDomainStats now = stats_of(DOMAIN_B);
    const bool foreign = raw && same_charge(&start, &now);
    bool ok = foreign;
    unsigned ignored = 0;
#if CONFIG_FREERTOS_MEMDOM_MODE >= 4
    uint8_t *first = pvPortMalloc(64), *second = pvPortMalloc(64);
    ok = ok && xMemDomainPoolAddress(first) && xMemDomainPoolAddress(second);
    vPortFree(first + 16); /* Not the start of a block. */
    if (stats_of(DOMAIN_B).pool_live == start.pool_live + 2) ++ignored;
    vPortFree(first);
    vPortFree(first); /* Freed twice. */
    if (stats_of(DOMAIN_B).pool_live == start.pool_live + 1) ++ignored;
    vPortFree(second);
    now = stats_of(DOMAIN_B);
    ok = ok && ignored == 2 && same_charge(&start, &now);
#endif
    char text[48];
    snprintf(text, sizeof(text), "foreign_free=%u,pool_misuse_ignored=%u", foreign, ignored);
    result("T15", text, ok);
    finish(ok);
}

static void t16_static(void *arg)
{
    (void)arg;
    const MemDomainStats start = stats_of(DOMAIN_A);
    static StaticTask_t tcb;
    static StaticQueue_t queue_storage, sem_storage;
    static uint8_t items[8 * 32];
    StackType_t *stack = pvPortMalloc(CHILD_STACK); /* Storage of the caller, charged once. */
    const MemDomainStats backing = stats_of(DOMAIN_A);
    bool ok = stack != NULL;
    TaskHandle_t task = ok ? xTaskCreateStaticPinnedToCore(idle_child, "t16", CHILD_STACK, NULL, 3, stack, &tcb, 0) : NULL;
    QueueHandle_t queue = xQueueCreateStatic(8, 32, items, &queue_storage);
    SemaphoreHandle_t sem = xSemaphoreCreateMutexStatic(&sem_storage);
    MemDomainStats now = stats_of(DOMAIN_A);
    const unsigned extra = now.bank[MEM_SRAM].used - backing.bank[MEM_SRAM].used;
    ok = ok && task && queue && sem && same_charge(&backing, &now) && xTaskGetMemoryDomain(task) == DOMAIN_A;
    const uint32_t value = 0x5aa51234;
    uint32_t words[8] = {value}, copy[8] = {0};
    ok = ok && xQueueSend(queue, words, 0) == pdPASS && xQueueReceive(queue, copy, 0) == pdPASS && copy[0] == value;
    delete_parked(task);
    if (queue) vQueueDelete(queue);
    if (sem) vSemaphoreDelete(sem);
    vTaskDelay(10); /* Idle has had time to free storage that is not its own. */
    now = stats_of(DOMAIN_A);
    const bool kept = same_charge(&backing, &now);
    ok = ok && kept;
    vPortFree(stack);
    now = stats_of(DOMAIN_A);
    ok = ok && same_charge(&start, &now);
    char text[56];
    snprintf(text, sizeof(text), "extra_charge=%u,caller_storage_kept=%u", extra, kept);
    result("T16", text, ok);
    finish(ok);
}

#if CONFIG_FREERTOS_MEMDOM_MODE >= 4
/* ------------------------------------------------------- T12: the guarantee */

static TaskHandle_t t12_waiting;
static volatile unsigned t12_from_pool, t12_expected;
static volatile bool t12_heap_empty;
static volatile unsigned t12_intruders;

static void t12_b(void *arg)
{
    (void)arg;
    static void *blocks[MEM_POOL_BLOCKS];
    ulTaskNotifyTake(pdTRUE, STEP_MS);
    t12_expected = MEM_POOL_BLOCKS - stats_of(DOMAIN_B).pool_live;
    for (unsigned i = 0; i < t12_expected; ++i) {
        blocks[i] = pvPortMalloc(MEM_POOL_BYTES);
        if (xMemDomainPoolAddress(blocks[i])) ++t12_from_pool;
    }
    void *extra = pvPortMalloc(MEM_POOL_BYTES);
    t12_heap_empty = extra == NULL;
    vPortFree(extra);
    for (unsigned i = 0; i < t12_expected; ++i) vPortFree(blocks[i]);
    finish(true);
}

/* SYSTEM has no quota, so it can empty the common heap down to the last 32 bytes. */
static void t12_hoard(void *arg)
{
    void **head = NULL;
    t12_intruders = 0;
    for (size_t size = 8192; size >= 32;) {
        void **block = pvPortMalloc(size);
        if (!block) {
            size /= 2;
            continue;
        }
        if (xMemDomainPoolAddress(block)) ++t12_intruders;
        *block = head;
        head = block;
    }
    xTaskNotifyGive(t12_waiting);
    ulTaskNotifyTake(pdTRUE, STEP_MS);
    while (head) {
        void **next = *head;
        vPortFree(head);
        head = next;
    }
    (void)arg;
    finish(t12_intruders == 0);
}

static bool check_t12(void)
{
    TaskHandle_t hoard;
    if (create_worker(t12_b, "t12-B", NULL, 6, &t12_waiting, 1, DOMAIN_B) != pdPASS) return false;
    if (create_worker(t12_hoard, "t12-hoard", NULL, 4, &hoard, 0, DOMAIN_SYSTEM) != pdPASS) return false;
    bool ok = ulTaskNotifyTake(pdTRUE, STEP_MS);
    xTaskNotifyGive(hoard);
    ok = ulTaskNotifyTake(pdTRUE, STEP_MS) && passed && ok && t12_expected && t12_from_pool == t12_expected &&
         t12_heap_empty;
    char text[64];
    snprintf(text, sizeof(text), "heap_empty=%u,b_served=%u/%u,intruder=%u", t12_heap_empty, t12_from_pool, t12_expected,
             t12_intruders);
    result("T12", text, ok);
    return ok;
}
#endif

/* ------------------------------------------------ T17: two cores, real data */

enum { SMP_OPS = 10000, SMP_SLOTS = 12, SMP_WORKERS = 4, SMP_ROOM = 4096 };
static volatile bool smp_go;
static volatile unsigned smp_live, smp_corrupt, smp_intruder, smp_served, smp_denied;
static portMUX_TYPE smp_lock = portMUX_INITIALIZER_UNLOCKED;

static void smp_worker(void *arg)
{
    const unsigned id = (unsigned)(uintptr_t)arg;
    struct {
        uint8_t *data;
        size_t size;
        uint8_t seed;
    } slots[SMP_SLOTS] = {0};
    uint32_t random = 2463534242u + id * 7919u;
    unsigned corrupt = 0, served = 0, denied = 0, intruder = 0;
    while (!smp_go) vTaskDelay(1);
    for (unsigned i = 0; i < SMP_OPS + SMP_SLOTS; ++i) {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        const unsigned s = i < SMP_OPS ? random % SMP_SLOTS : i - SMP_OPS;
        if (slots[s].data) {
            for (size_t k = 0; k < slots[s].size; ++k) {
                if (slots[s].data[k] != (uint8_t)(slots[s].seed + k)) {
                    ++corrupt;
                    break;
                }
            }
            vMemDomainFree(slots[s].data);
            slots[s].data = NULL;
        } else if (i < SMP_OPS) {
            const size_t size = 1 + (random >> 8) % 900;
            slots[s].data = pvMemDomainAlloc(size, random >> 31 ? EXTERNAL_CAPS : INTERNAL_CAPS, 0);
            if (!slots[s].data) {
                ++denied;
                continue;
            }
            ++served;
            if (id < 2 && xMemDomainPoolAddress(slots[s].data)) ++intruder; /* The pool belongs to B. */
            slots[s].size = size;
            slots[s].seed = (uint8_t)(random >> 3) + id;
            for (size_t k = 0; k < size; ++k) slots[s].data[k] = (uint8_t)(slots[s].seed + k);
        }
    }
    portENTER_CRITICAL(&smp_lock);
    smp_corrupt += corrupt;
    smp_intruder += intruder;
    smp_served += served;
    smp_denied += denied;
    --smp_live;
    portEXIT_CRITICAL(&smp_lock);
    vTaskDelete(NULL);
}

#if CONFIG_FREERTOS_MEMDOM_MODE >= 2
/* Leaves the workers of A so little budget that both cores compete for the last bytes. */
static void smp_holder(void *arg)
{
    Fill fill;
    const bool ok = fill_budget(&fill, SMP_ROOM);
    smp_go = true;
    ulTaskNotifyTake(pdTRUE, STEP_MS * 4);
    empty_budget(&fill);
    (void)arg;
    finish(ok);
}
#endif

static bool check_t17(bool tight)
{
    smp_live = SMP_WORKERS;
    smp_corrupt = smp_intruder = smp_served = smp_denied = 0;
    smp_go = !tight;
    unsigned broken = 0, snapshots = 0;
    bool ok = true;
    /* A and B have one worker each that is pinned and one that may move between the cores.
     * All have one priority: otherwise the free ones take both cores and A never meets A. */
    for (unsigned i = 0; ok && i < SMP_WORKERS; ++i) {
        ok = create_worker(smp_worker, "t17", (void *)(uintptr_t)i, 4, NULL, i & 1 ? tskNO_AFFINITY : i / 2,
                           i < 2 ? DOMAIN_A : DOMAIN_B) == pdPASS;
    }
#if CONFIG_FREERTOS_MEMDOM_MODE >= 2
    TaskHandle_t holder = NULL;
    if (tight) ok = ok && create_worker(smp_holder, "t17-full", NULL, 5, &holder, 0, DOMAIN_A) == pdPASS;
#endif
    for (unsigned i = 0; ok && smp_live && i < 15000; ++i) {
        for (unsigned id = DOMAIN_A; id <= DOMAIN_B; ++id) {
            const MemDomainStats s = stats_of(id);
            for (unsigned bank = 0; bank < MEM_BANKS; ++bank) {
                if (s.bank[bank].used + s.bank[bank].pending > s.bank[bank].hard_limit) ++broken;
            }
            if (s.records > s.record_limit || s.pool_live > MEM_POOL_BLOCKS) ++broken;
        }
        ++snapshots;
        vTaskDelay(1);
    }
#if CONFIG_FREERTOS_MEMDOM_MODE >= 2
    if (holder) {
        xTaskNotifyGive(holder);
        ok = ulTaskNotifyTake(pdTRUE, STEP_MS) && passed && smp_denied && ok;
    }
#endif
    /* The kernel records every peak at the moment it happens, so nothing hides between snapshots. */
    for (unsigned id = DOMAIN_A; id <= DOMAIN_B; ++id) {
        const MemDomainStats s = stats_of(id);
        for (unsigned bank = 0; bank < MEM_BANKS; ++bank) broken += s.bank[bank].peak > s.bank[bank].hard_limit;
        broken += s.record_peak > s.record_limit || s.pool_peak > MEM_POOL_BLOCKS;
    }
    ok = ok && !smp_live && !smp_corrupt && !smp_intruder && !broken && smp_served > SMP_OPS;
    char text[160];
    snprintf(text, sizeof(text), "budget=%s,ops_per_task=%u,tasks=%u,served=%u,denied=%u,corrupt=%u,a_in_pool=%u,snapshots=%u,broken=%u",
             tight ? "tight" : "free", SMP_OPS, SMP_WORKERS, smp_served, smp_denied, smp_corrupt, smp_intruder, snapshots, broken);
    result("T17", text, ok);
    return ok;
}

#if CONFIG_FREERTOS_MEMDOM_MODE >= 3
/* ------------------------------------------------------ T26: lost wake-ups */

/* The boot test frees only after it has seen the waiter Blocked, so it never meets the
 * window between "no budget" and "on the waiting list". Here the other core frees at a
 * random moment around that window. A lost wake-up shows as a wait of RACE_WAIT ticks. */
enum { RACE_WAIT = 500, RACE_MIN = 20000,
       RACE_ROUNDS = CONFIG_MEMDOM_STRESS_ROUNDS > RACE_MIN ? CONFIG_MEMDOM_STRESS_ROUNDS : RACE_MIN };
/* A successful allocation requires the previous block to have been freed.
 * Publish each block before its round number, without locking the allocator. */
static _Atomic(void *) race_block;
static atomic_uint race_ask;
static unsigned race_lost, race_rounds;

static void spin_random(uint32_t *random)
{
    *random = *random * 1664525u + 1013904223u;
    const uint32_t start = esp_cpu_get_cycle_count(), delay = (*random >> 16) % 2000;
    while (esp_cpu_get_cycle_count() - start < delay) {}
}

static void race_waiter(void *arg)
{
    (void)arg;
    uint32_t random = 362436069;
    const size_t limit = stats_of(DOMAIN_A).bank[MEM_PSRAM].hard_limit;
    void *held = pvMemDomainAlloc(limit - UNIT, EXTERNAL_CAPS, 0);
    void *block = pvMemDomainAlloc(UNIT, EXTERNAL_CAPS, 0);
    for (unsigned i = 1; held && block && i <= RACE_ROUNDS && race_lost < 5; ++i) {
        atomic_store_explicit(&race_block, block, memory_order_relaxed);
        const TickType_t start = xTaskGetTickCount();
        atomic_store_explicit(&race_ask, i, memory_order_release);
        spin_random(&random); /* Both sides move, so either one can be first. */
        block = pvMemDomainAlloc(UNIT, EXTERNAL_CAPS, RACE_WAIT);
        if (!block || xTaskGetTickCount() - start >= RACE_WAIT) ++race_lost;
        race_rounds = i;
    }
    atomic_store_explicit(&race_ask, UINT32_MAX, memory_order_release);
    vMemDomainFree(block);
    vMemDomainFree(held);
    finish(race_lost == 0 && race_rounds == RACE_ROUNDS);
}

static void race_releaser(void *arg)
{
    uint32_t random = 88172645;
    for (unsigned i = 1;; ++i) {
        unsigned request;
        do {
            request = atomic_load_explicit(&race_ask, memory_order_acquire);
        } while (request != i && request != UINT32_MAX);
        if (request == UINT32_MAX) break;
        spin_random(&random);
        vMemDomainFree(atomic_exchange_explicit(&race_block, NULL, memory_order_relaxed));
        if (i % 512 == 0) vTaskDelay(1); /* Let Idle of this core run. */
    }
    /* On timeout the stop signal can overtake the final request. */
    void *pending = atomic_exchange_explicit(&race_block, NULL, memory_order_relaxed);
    if (pending) vMemDomainFree(pending);
    xTaskNotifyGive(supervisor);
    (void)arg;
    vTaskDelete(NULL);
}

static bool check_t26(void)
{
    passed = false;
    bool ok = create_worker(race_releaser, "t26-free", NULL, 4, NULL, 1, DOMAIN_SYSTEM) == pdPASS &&
              create_worker(race_waiter, "t26-wait", NULL, 5, NULL, 0, DOMAIN_A) == pdPASS;
    ok = ok && ulTaskNotifyTake(pdFALSE, STEP_MS * 12) && ulTaskNotifyTake(pdFALSE, STEP_MS * 12) && passed;
    const unsigned blocked = stats_of(DOMAIN_A).bank[MEM_PSRAM].waits;
    ok = ok && blocked > RACE_ROUNDS / 20 && blocked < RACE_ROUNDS - RACE_ROUNDS / 20; /* Otherwise the window was never open. */
    char text[64];
    snprintf(text, sizeof(text), "rounds=%u,blocked=%u,lost=%u", race_rounds, blocked, race_lost);
    result("T26", text, ok);
    return ok;
}
#endif

#if CONFIG_FREERTOS_MEMDOM_MODE >= 5
/* --------------------------------------------------- T19: the adaptive limit */

enum { STEP = 512 * 1024, STEPS = 15 }; /* 15 steps reach the hard limit. */
static uint8_t *steps[STEPS];

static unsigned take_steps(unsigned count, unsigned target, TickType_t wait)
{
    while (count < target && (steps[count] = pvMemDomainAlloc(STEP, EXTERNAL_CAPS, wait))) {
        memset(steps[count], count, 64);
        ++count;
    }
    return count;
}

static void t19_adaptive(void *arg)
{
    (void)arg;
    unsigned count = 0;
    bool ok, covered = true;
    const size_t floor_limit = stats_of(DOMAIN_A).bank[MEM_PSRAM].limit;
    count = take_steps(count, 4, 0);
    void *refused = pvMemDomainAlloc(STEP, EXTERNAL_CAPS, 0);
    ok = count == 4 && !refused && stats_of(DOMAIN_A).bank[MEM_PSRAM].limit == floor_limit;
    count = take_steps(count, STEPS, 2); /* Each wait lets the limit grow one step. */
    const MemBankStats high = stats_of(DOMAIN_A).bank[MEM_PSRAM];
    ok = ok && count == STEPS && high.limit == high.hard_limit;
    /* Half full is the edge where the limit starts to shrink. Move around it. */
    while (count > 8) vMemDomainFree(steps[--count]);
    const MemBankStats before = stats_of(DOMAIN_A).bank[MEM_PSRAM];
    for (unsigned i = 0; i < 100; ++i) {
        vMemDomainFree(steps[--count]);
        if (take_steps(count, 8, 0) != 8) break;
        count = 8;
        const MemBankStats s = stats_of(DOMAIN_A).bank[MEM_PSRAM];
        covered &= s.limit >= s.used + s.pending;
    }
    const MemBankStats after = stats_of(DOMAIN_A).bank[MEM_PSRAM];
    const unsigned changes = after.contractions - before.contractions + after.expansions - before.expansions;
    ok = ok && count == 8 && changes <= 2; /* Then half the limit is below the use. */
    bool intact = true;
    while (count) {
        --count;
        for (unsigned k = 0; k < 64; ++k) intact &= steps[count][k] == count;
        vMemDomainFree(steps[count]);
        const MemBankStats s = stats_of(DOMAIN_A).bank[MEM_PSRAM];
        covered &= s.limit >= s.used + s.pending;
    }
    ok = ok && intact && covered && stats_of(DOMAIN_A).bank[MEM_PSRAM].limit == floor_limit;
    char text[96];
    snprintf(text, sizeof(text), "floor=%u,top=%u,edge_rounds=100,limit_changes=%u,data_intact=%u,limit_covers_use=%u",
             (unsigned)floor_limit, (unsigned)high.limit, changes, intact, covered);
    result("T19", text, ok);
    finish(ok);
}
#endif

bool kernel_contract_tests(bool (*step)(const char *name, bool ok))
{
    bool ok = step("t01", run_worker(t01_rules, "t01", DOMAIN_A, 0));
    ok = ok && step("t02", check_t02());
#if CONFIG_FREERTOS_MEMDOM_MODE >= 2
    ok = ok && step("t03", run_worker(t03_rollback, "t03", DOMAIN_A, 1));
    ok = ok && step("t04", check_t04());
    ok = ok && step("t07", run_worker(t07_objects, "t07", DOMAIN_A, 1));
#endif
    ok = ok && step("t05", check_t05());
    ok = ok && step("t06", check_t06());
    ok = ok && step("t09", run_worker(t09_regions, "t09", DOMAIN_A, 1));
    ok = ok && step("t10", run_worker(t10_dma, "t10", DOMAIN_A, 1));
    ok = ok && step("t11", run_worker(t11_charge, "t11", DOMAIN_A, 1));
#if CONFIG_FREERTOS_MEMDOM_MODE >= 4
    ok = ok && step("t12", check_t12());
#endif
    system_block = pvPortMalloc(128);
    ok = ok && step("t15", run_worker(t15_routes, "t15", DOMAIN_B, 1));
    ok = ok && step("t16", run_worker(t16_static, "t16", DOMAIN_A, 1));
    ok = ok && step("t17", check_t17(false));
#if CONFIG_FREERTOS_MEMDOM_MODE >= 2
    ok = ok && step("t17_tight", check_t17(true));
#endif
#if CONFIG_FREERTOS_MEMDOM_MODE >= 3
    ok = ok && step("t26", check_t26());
#endif
#if CONFIG_FREERTOS_MEMDOM_MODE >= 5
    ok = ok && step("t19", run_worker(t19_adaptive, "t19", DOMAIN_A, 1));
#endif
    return ok;
}
#endif
