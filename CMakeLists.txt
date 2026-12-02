cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT DEFINED PICO_BOARD)
    set(PICO_BOARD pico CACHE STRING "Board type")
endif()

# Must come before project()
include(pico_sdk_import.cmake)

project(RTOS C CXX ASM)

pico_sdk_init()

add_library(rtos_kernel STATIC
    kernel/src/os.c
    kernel/src/scheduler.c
    kernel/src/stack.c
)
target_include_directories(rtos_kernel PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/kernel/include
    ${CMAKE_CURRENT_LIST_DIR}/kernel/include/rtos
)
target_link_libraries(rtos_kernel PUBLIC
    pico_stdlib
    hardware_watchdog
    hardware_exception
    cmsis_core
)

add_library(rtos_port_rp2040 STATIC
    port/rp2040/pendsv.c
    port/rp2040/svc.c
    port/rp2040/systick.c
)
target_include_directories(rtos_port_rp2040 PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/port/rp2040
)
target_link_libraries(rtos_port_rp2040 PUBLIC rtos_kernel)

function(rtos_app name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE pico_stdlib)
    pico_enable_stdio_usb(${name} 1)
    pico_enable_stdio_uart(${name} 0)
    pico_add_extra_outputs(${name})
endfunction()

rtos_app(hello apps/hello/main.c)

rtos_app(cooperative_demo
    apps/cooperative_demo/main.c
    apps/cooperative_demo/code.c
)
target_link_libraries(cooperative_demo PRIVATE rtos_kernel)

rtos_app(context_switch_demo apps/context_switch_demo/main.c)
target_link_libraries(context_switch_demo PRIVATE rtos_kernel rtos_port_rp2040)