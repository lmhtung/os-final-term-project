cmake_minimum_required(VERSION 3.22)

set(IDF_TARGET esp32s3)
set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
set(kernel_dir "${CMAKE_CURRENT_SOURCE_DIR}/kernel")
set(kernel_override "${CMAKE_BINARY_DIR}/kernel_src/freertos")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${kernel_dir}/prepare.py" "${kernel_dir}/Kconfig" "${kernel_dir}/memdom.c"
    "${kernel_dir}/memdom.h" "${kernel_dir}/memdom_tasks.inc")
execute_process(COMMAND "${PYTHON}" "${kernel_dir}/prepare.py" "$ENV{IDF_PATH}" "${kernel_override}"
                COMMAND_ERROR_IS_FATAL ANY)
list(APPEND EXTRA_COMPONENT_DIRS "${kernel_override}")
set(COMPONENTS main)
project(os-btl)
idf_component_get_property(selected_kernel freertos COMPONENT_DIR)
if(NOT selected_kernel STREQUAL kernel_override)
    message(FATAL_ERROR "Wrong FreeRTOS component: ${selected_kernel}")
endif()
