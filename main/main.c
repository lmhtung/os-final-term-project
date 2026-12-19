#include "demo.h"
#include "esp_ipc.h"
#include "esp_psram.h"
#include "esp_system.h"
#include "freertos/memdom.h"
#include <stdio.h>

#if !CONFIG_SPIRAM || !CONFIG_SPIRAM_MODE_OCT || CONFIG_FREERTOS_HZ != 1000 || CONFIG_FREERTOS_UNICORE
#error "Use the ESP32-S3 N16R8 defaults in a fresh build directory."
#endif

#if CONFIG_FREERTOS_MEMDOM_GUARD
static volatile bool other_core_armed;

static void arm_guard(void *arg)
{
    (void)arg;
    other_core_armed = xMemDomainGuardCore();
}
#endif

#if CONFIG_MEMDOM_EMULATED
#define SENSOR_SOURCE "emulated"
#else
#define SENSOR_SOURCE "chip"
#endif

void app_main(void)
{
#if CONFIG_FREERTOS_MEMDOM_GUARD
    /* One task per core arms the watchpoints, because the registers are per core. */
    bool armed = xMemDomainGuardCore();
    armed &= esp_ipc_call_blocking(1, arm_guard, NULL) == ESP_OK && other_core_armed;
    printf("GUARD,pool=%s\n", armed ? "ARMED" : "FAIL");
#endif
    printf("BOOT,mode=M%d,idf=%s,kernel=%s,cores=%d,tick_hz=%d,tcb=%u,psram=%u,sensor=%s\n",
           MEMDOM_MODE, esp_get_idf_version(), tskKERNEL_VERSION_NUMBER, configNUMBER_OF_CORES,
           configTICK_RATE_HZ, (unsigned)sizeof(StaticTask_t), (unsigned)esp_psram_get_size(),
           SENSOR_SOURCE);
    if (esp_psram_get_size() < 8 * 1024 * 1024 || !kernel_domain_tests() || !kernel_extended_tests()) {
        puts("END,FAIL,preflight");
        return;
    }
    puts(camera_demo_run() ? "END,PASS" : "END,FAIL,workload");
}
