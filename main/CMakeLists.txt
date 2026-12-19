idf_component_register(SRCS "main.c" "kernel_domain_tests.c" "kernel_extended_tests.c" "kernel_contract_tests.c"
                            "memtop.c" "camera_demo.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES freertos esp_timer esp_psram esp_driver_tsens esp_system)
