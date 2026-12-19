/* A burst of grayscale test frames competes with periodic chip telemetry.
 * Frame ownership moves from producer to consumer only on successful enqueue. */
#include "demo.h"
#include "driver/temperature_sensor.h"
#include "esp_memory_utils.h"
#include "esp_timer.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    WIDTH = 1024, HEIGHT = 512, FRAME_BYTES = WIDTH * HEIGHT,
    QUEUE_DEPTH = 16, MAX_QUEUES = 40, SRAM_FLOOR = 48 * 1024,
    PERIOD_MS = 10, KEY_POLL_MS = 100, FRAME_WAIT_MS = CONFIG_MEMDOM_FRAME_WAIT_MS, SAMPLE_INTERVAL = 8,
    START = 1, FRAMES_READY = 2, PRODUCER_DONE = 4, CONSUMER_DONE = 8,
    STOP = 16, SENSOR_DONE = 32, ABORT_RUN = 128, ROWS_READY = 256,
};

typedef struct {
    uint8_t *pixels;
    uint32_t sequence;
    TickType_t scheduled;
} Frame;

typedef struct {
    float temperature;
    TickType_t scheduled;
} Packet;

typedef struct {
    unsigned samples, delivered, on_time, sensor_errors, allocation_errors, pool_hits;
    TickType_t worst_ticks;
    float last_celsius;
} Telemetry;

static EventGroupHandle_t signals;
static StaticEventGroup_t signal_storage;
static QueueHandle_t frames;
static TaskHandle_t producer_handle;
static temperature_sensor_handle_t sensor;
static unsigned submitted, dropped, processed, queues_held, queue_denials;
static size_t lowest_sram, lowest_psram;
static uint32_t checksum;
static Telemetry telemetry;
static int64_t started_us;

#if CONFIG_MEMDOM_FRAME_PERIOD_MS
/* W2: a receiver that is slow for one twelfth of the frames. The rest of the run is long
 * enough to catch up, also at the 128 ms per frame measured on the chip. */
enum { SLOW_FROM = CONFIG_MEMDOM_FRAMES / 6, SLOW_TO = CONFIG_MEMDOM_FRAMES / 4 };
static struct {
    TickType_t blocked, worst_age, slow_end, recovered;
    uint64_t total_age;
    unsigned worst_backlog;
} w2;

/* Frame age counts from the capture schedule, so time spent waiting for memory is in it. */
static void w2_consumed(const Frame *frame)
{
    const TickType_t age = xTaskGetTickCount() - frame->scheduled;
    const unsigned backlog = uxQueueMessagesWaiting(frames);
    w2.total_age += age;
    if (age > w2.worst_age) w2.worst_age = age;
    if (backlog > w2.worst_backlog) w2.worst_backlog = backlog;
    if (frame->sequence >= SLOW_FROM && frame->sequence < SLOW_TO) {
        vTaskDelay(pdMS_TO_TICKS(CONFIG_MEMDOM_SLOW_MS));
        w2.slow_end = xTaskGetTickCount();
    } else if (w2.slow_end && !w2.recovered && age <= pdMS_TO_TICKS(2 * CONFIG_MEMDOM_FRAME_PERIOD_MS)) {
        w2.recovered = xTaskGetTickCount();
    }
}
#endif

#if CONFIG_MEMDOM_EMULATED
static esp_err_t read_sensor(float *celsius)
{
    *celsius = 25.0f;
    return ESP_OK;
}
#else
static esp_err_t read_sensor(float *celsius)
{
    return temperature_sensor_get_celsius(sensor, celsius);
}
#endif

static bool start_requested(void)
{
    const EventBits_t bits = xEventGroupWaitBits(signals, START | ABORT_RUN, pdFALSE, pdFALSE, portMAX_DELAY);
    return !(bits & ABORT_RUN);
}

/* Deterministic moving test pattern, generated on the ESP32-S3 itself. */
static void generate_frame(Frame frame)
{
    for (unsigned y = 0; y < HEIGHT; ++y) {
        uint8_t *row = frame.pixels + y * WIDTH;
        for (unsigned x = 0; x < WIDTH; ++x) {
            row[x] = (uint8_t)(((x + frame.sequence * 7) ^ (y * 3)) + (x * y >> 5));
        }
    }
}

/* The consumer keeps the edge checksum, so every pixel is read from PSRAM
 * without storing an additional full-sized image. */
static uint32_t sobel(const uint8_t *pixels, uint8_t *rows)
{
    uint32_t sum = 0;
    uint8_t *top = rows;
    uint8_t *mid = rows + WIDTH;
    uint8_t *bottom = rows + 2 * WIDTH;
    memcpy(top, pixels, WIDTH);
    memcpy(mid, pixels + WIDTH, WIDTH);
    for (unsigned y = 1; y < HEIGHT - 1; ++y) {
        /* One sequential PSRAM read per row, reuse the other two in SRAM. */
        memcpy(bottom, pixels + (y + 1) * WIDTH, WIDTH);
        for (unsigned x = 1; x < WIDTH - 1; ++x) {
            int gx = top[x + 1] + 2 * mid[x + 1] + bottom[x + 1]
                     - top[x - 1] - 2 * mid[x - 1] - bottom[x - 1];
            int gy = bottom[x - 1] + 2 * bottom[x] + bottom[x + 1]
                     - top[x - 1] - 2 * top[x] - top[x + 1];
            int edge = abs(gx) + abs(gy);
            sum += edge > 255 ? 255 : edge;
        }
        uint8_t *reuse = top;
        top = mid;
        mid = bottom;
        bottom = reuse;
    }
    return sum;
}

static void produce(void *arg)
{
    (void)arg;
    if (!start_requested()) {
        vTaskDelete(NULL);
        return;
    }
    QueueHandle_t burst[MAX_QUEUES];
    if (xEventGroupWaitBits(signals, ROWS_READY | ABORT_RUN, pdFALSE, pdFALSE, portMAX_DELAY) & ABORT_RUN) {
        xEventGroupSetBits(signals, PRODUCER_DONE);
        vTaskDelete(NULL);
        return;
    }
    frames = xQueueCreate(QUEUE_DEPTH, sizeof(Frame));
    if (!frames) {
        xEventGroupSetBits(signals, ABORT_RUN | PRODUCER_DONE);
        vTaskDelete(NULL);
        return;
    }
    while (queues_held < MAX_QUEUES && heap_caps_get_free_size(INTERNAL_CAPS) > SRAM_FLOOR + 9 * 1024) {
        QueueHandle_t q = xQueueCreate(64, 128);
        if (!q) {
            ++queue_denials;
            break;
        }
        burst[queues_held++] = q;
    }
    lowest_sram = heap_caps_get_free_size(INTERNAL_CAPS);
    lowest_psram = heap_caps_get_free_size(EXTERNAL_CAPS);
    printf("BURST,queues=%u,denials=%u,sram_free=%u,largest=%u\n",
           queues_held, queue_denials, lowest_sram, heap_caps_get_largest_free_block(INTERNAL_CAPS));
    xEventGroupSetBits(signals, FRAMES_READY);
#if CONFIG_MEMDOM_FRAME_PERIOD_MS
    TickType_t next = xTaskGetTickCount();
#endif
    for (unsigned i = 0; i < CONFIG_MEMDOM_FRAMES; ++i) {
        Frame frame = { .sequence = i };
#if CONFIG_MEMDOM_FRAME_PERIOD_MS
        vTaskDelayUntil(&next, pdMS_TO_TICKS(CONFIG_MEMDOM_FRAME_PERIOD_MS));
        frame.scheduled = next;
        const TickType_t asked = xTaskGetTickCount();
        frame.pixels = allocate_buffer(FRAME_BYTES, EXTERNAL_CAPS, FRAME_WAIT_MS);
        w2.blocked += xTaskGetTickCount() - asked;
#else
        frame.pixels = allocate_buffer(FRAME_BYTES, EXTERNAL_CAPS, FRAME_WAIT_MS);
#endif
        if (!frame.pixels) {
            ++dropped;
            continue;
        }
        configASSERT(esp_ptr_external_ram(frame.pixels));
        size_t free_bytes = heap_caps_get_free_size(EXTERNAL_CAPS);
        if (free_bytes < lowest_psram) lowest_psram = free_bytes;
        generate_frame(frame);
        if (xQueueSend(frames, &frame, pdMS_TO_TICKS(FRAME_WAIT_MS)) == pdPASS) ++submitted;
        else {
            release_buffer(frame.pixels);
            ++dropped;
        }
    }
    Frame end = {0};
    xQueueSend(frames, &end, portMAX_DELAY);
    xEventGroupWaitBits(signals, CONSUMER_DONE, pdFALSE, pdTRUE, portMAX_DELAY);
    for (unsigned i = 0; i < queues_held; ++i) vQueueDelete(burst[i]);
    xEventGroupSetBits(signals, PRODUCER_DONE);
    vTaskDelete(NULL);
}

static void print_progress(void)
{
    /* Sensor and consumer are pinned to the same core. */
    vTaskSuspendAll();
    const Telemetry snapshot = telemetry;
    xTaskResumeAll();
    char domain[96] = "";
#if CONFIG_FREERTOS_MEMDOM
    MemDomainStats stats;
    TaskStatus_t task;
    xMemDomainStats(DOMAIN_A, &stats);
    vTaskGetInfo(producer_handle, &task, pdFALSE, eInvalid);
    MemBankStats *ext = &stats.bank[MEM_PSRAM];
    snprintf(domain, sizeof(domain), ",limit=%u,used=%u,waits=%lu,producer=%s", ext->limit, ext->used,
             (unsigned long)ext->waits, task.ucMemWaitReason == MEMWAIT_QUOTA ? "MEMWAIT_QUOTA" : "OTHER");
#endif
    /* One call per record: another task may print too. */
    printf("FRAME,processed=%u,elapsed_ms=%" PRId64 ",sram_free=%u,psram_free=%u,temp=%.1f,samples=%u,on_time=%u%s\n",
           processed, (esp_timer_get_time() - started_us) / 1000,
           heap_caps_get_free_size(INTERNAL_CAPS), heap_caps_get_free_size(EXTERNAL_CAPS),
           snapshot.last_celsius, snapshot.samples, snapshot.on_time, domain);
}

static void consume(void *arg)
{
    (void)arg;
    if (start_requested()) {
        uint8_t *rows = allocate_buffer(3 * WIDTH, INTERNAL_CAPS, 0);
        xEventGroupSetBits(signals, rows ? ROWS_READY : ABORT_RUN);
        EventBits_t bits = xEventGroupWaitBits(signals, FRAMES_READY | ABORT_RUN, pdFALSE, pdFALSE, portMAX_DELAY);
        if (!(bits & ABORT_RUN)) {
            Frame frame;
            while (xQueueReceive(frames, &frame, portMAX_DELAY) == pdTRUE && frame.pixels) {
                checksum = checksum * 31u + sobel(frame.pixels, rows) + frame.sequence;
                ++processed;
#if CONFIG_MEMDOM_FRAME_PERIOD_MS
                w2_consumed(&frame);
#endif
                if (processed % SAMPLE_INTERVAL == 0 || processed == 1) print_progress();
                if (processed == SAMPLE_INTERVAL) print_memtop();
                release_buffer(frame.pixels);
                if (processed % SAMPLE_INTERVAL == 0) vTaskDelay(1);
            }
            vQueueDelete(frames);
        }
        release_buffer(rows);
    }
    xEventGroupSetBits(signals, CONSUMER_DONE);
    vTaskDelete(NULL);
}

static void sample_temperature(TickType_t scheduled)
{
    ++telemetry.samples;
    QueueHandle_t queue = xQueueCreate(1, sizeof(Packet));
    Packet *packet = allocate_buffer(sizeof(Packet), INTERNAL_CAPS, 0);
    if (!queue || !packet) {
        ++telemetry.allocation_errors;
    } else if (read_sensor(&packet->temperature) != ESP_OK) {
        ++telemetry.sensor_errors;
    } else {
#if CONFIG_FREERTOS_MEMDOM
        if (xMemDomainPoolAddress(packet)) ++telemetry.pool_hits;
#endif
        packet->scheduled = scheduled;
        Packet received;
        if (xQueueSend(queue, packet, 0) == pdPASS && xQueueReceive(queue, &received, 0) == pdPASS) {
            telemetry.last_celsius = received.temperature;
            ++telemetry.delivered;
            TickType_t ticks = xTaskGetTickCount() - received.scheduled;
            if (ticks <= pdMS_TO_TICKS(PERIOD_MS)) ++telemetry.on_time;
            if (ticks > telemetry.worst_ticks) telemetry.worst_ticks = ticks;
        }
    }
    if (queue) vQueueDelete(queue);
    release_buffer(packet);
}

static void monitor(void *arg)
{
    (void)arg;
    if (start_requested()) {
        TickType_t next = xTaskGetTickCount();
        while (!(xEventGroupGetBits(signals) & STOP)) {
            sample_temperature(next);
            vTaskDelayUntil(&next, pdMS_TO_TICKS(PERIOD_MS));
        }
    }
    xEventGroupSetBits(signals, SENSOR_DONE);
    vTaskDelete(NULL);
}

static bool finish_domains(void)
{
#if CONFIG_FREERTOS_MEMDOM
    MemDomainStats a, b;
    for (int i = 0; i < 500; ++i) {
        xMemDomainStats(DOMAIN_A, &a);
        xMemDomainStats(DOMAIN_B, &b);
        bool drained = b.pool_live == 0;
        for (unsigned j = 0; j < MEM_BANKS; ++j) {
            if (a.bank[j].used || a.bank[j].pending || b.bank[j].used || b.bank[j].pending) drained = false;
        }
        if (drained) {
            MemBankStats *s = &a.bank[MEM_PSRAM];
            printf("ACCOUNT,sram_peak=%u,psram_peak=%u,quota_sram=%lu,quota_psram=%lu,waits=%lu,"
                   "wait_ticks=%lu,timeouts=%lu,grow=%lu,shrink=%lu,limit_final=%u,pending=0,live=0\n",
                   a.bank[MEM_SRAM].peak, s->peak, (unsigned long)a.bank[MEM_SRAM].quota,
                   (unsigned long)s->quota, (unsigned long)s->waits, (unsigned long)s->wait_ticks,
                   (unsigned long)s->timeouts, (unsigned long)s->expansions,
                   (unsigned long)s->contractions, s->limit);
            return true;
        }
        vTaskDelay(1);
    }
    return false;
#else
    return true;
#endif
}

bool camera_demo_run(void)
{
    const temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    ESP_ERROR_CHECK(temperature_sensor_install(&config, &sensor));
    ESP_ERROR_CHECK(temperature_sensor_enable(sensor));
    signals = xEventGroupCreateStatic(&signal_storage);
    if (!signals) return false;
    bool ok = create_worker(monitor, "telemetry-B", NULL, 6, NULL, 1, DOMAIN_B) == pdPASS &&
              create_worker(consume, "sobel-A", NULL, 4, NULL, 1, DOMAIN_A) == pdPASS &&
              create_worker(produce, "frames-A", NULL, 4, &producer_handle, 0, DOMAIN_A) == pdPASS;
    if (!ok) {
        xEventGroupSetBits(signals, ABORT_RUN);
        temperature_sensor_disable(sensor);
        temperature_sensor_uninstall(sensor);
        return false;
    }
    printf("INVENTORY,sram_free=%u,psram_free=%u,frame_bytes=%u,frames=%u,period_ms=%u\n",
           heap_caps_get_free_size(INTERNAL_CAPS), heap_caps_get_free_size(EXTERNAL_CAPS),
           FRAME_BYTES, CONFIG_MEMDOM_FRAMES, CONFIG_MEMDOM_FRAME_PERIOD_MS);
    started_us = esp_timer_get_time();
    xEventGroupSetBits(signals, START);
    const EventBits_t done = PRODUCER_DONE | CONSUMER_DONE;
    while ((xEventGroupWaitBits(signals, done, pdFALSE, pdTRUE, pdMS_TO_TICKS(KEY_POLL_MS)) & done) != done) {
        poll_memtop_key();
    }
    const int64_t elapsed = esp_timer_get_time() - started_us;
    xEventGroupSetBits(signals, STOP);
    EventBits_t result = xEventGroupWaitBits(signals, SENSOR_DONE, pdFALSE, pdTRUE, portMAX_DELAY);
    ESP_ERROR_CHECK(temperature_sensor_disable(sensor));
    ESP_ERROR_CHECK(temperature_sensor_uninstall(sensor));
    ok = !(result & ABORT_RUN) && finish_domains();
    printf("IMAGE,submitted=%u,processed=%u,dropped=%u,elapsed_us=%" PRId64
           ",fps=%.2f,checksum=%08" PRIx32 ",sram_low=%u,psram_low=%u\n",
           submitted, processed, dropped, elapsed, processed * 1000000.0 / elapsed, checksum, lowest_sram, lowest_psram);
#if CONFIG_MEMDOM_FRAME_PERIOD_MS
    printf("W2,period_ms=%u,slow_ms=%u,wait_ms=%u,processed=%u,dropped=%u,blocked_ticks=%lu,age_mean=%lu,"
           "age_max=%lu,backlog_max=%u,recovery_ticks=%ld\n", CONFIG_MEMDOM_FRAME_PERIOD_MS, CONFIG_MEMDOM_SLOW_MS,
           FRAME_WAIT_MS, processed, dropped, (unsigned long)w2.blocked,
           processed ? (unsigned long)(w2.total_age / processed) : 0, (unsigned long)w2.worst_age, w2.worst_backlog,
           w2.recovered ? (long)(w2.recovered - w2.slow_end) : -1L);
#endif
    printf("TEMP,samples=%u,delivered=%u,on_time=%u,worst_ticks=%lu,pool_hits=%u,"
           "alloc_errors=%u,sensor_errors=%u,last_c=%.1f\n",
           telemetry.samples, telemetry.delivered, telemetry.on_time, (unsigned long)telemetry.worst_ticks,
           telemetry.pool_hits, telemetry.allocation_errors, telemetry.sensor_errors, telemetry.last_celsius);
    return ok && processed && submitted == processed && submitted + dropped == CONFIG_MEMDOM_FRAMES &&
           telemetry.samples && !telemetry.sensor_errors && heap_caps_check_integrity_all(true);
}
