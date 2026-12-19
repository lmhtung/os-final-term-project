#include "demo.h"
#include "esp_psram.h"
#include "esp_system.h"
#include "freertos/memdom.h"
#include <stdio.h>

#if !CONFIG_SPIRAM || !CONFIG_SPIRAM_MODE_OCT || CONFIG_FREERTOS_HZ != 1000 || CONFIG_FREERTOS_UNICORE
#error "Use the ESP32-S3 N16R8 defaults in a fresh build directory."
#endif

void app_main(void)
{
    printf("BOOT,mode=M%d,idf=%s,kernel=%s,cores=%d,tick_hz=%d,tcb=%u,psram=%u\n",
           MEMDOM_MODE, esp_get_idf_version(), tskKERNEL_VERSION_NUMBER, configNUMBER_OF_CORES,
           configTICK_RATE_HZ, (unsigned)sizeof(StaticTask_t), (unsigned)esp_psram_get_size());
    if (esp_psram_get_size() < 8 * 1024 * 1024 || !kernel_domain_tests()) {
        puts("END,FAIL,preflight");
        return;
    }
    puts(camera_demo_run() ? "END,PASS" : "END,FAIL,workload");
}
