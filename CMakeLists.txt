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

set(RTOS_SCHEDULERS rr fp_scan fp_bitmap rm dm edf fp_edf)
set(RTOS_SCHED fp_bitmap CACHE STRING "Scheduler used by context_switch_demo")

option(RTOS_EMU "Build for the rp2040js emulator (stdio on UART only)" OFF)

add_library(rtos INTERFACE)
target_sources(rtos INTERFACE
    ${CMAKE_CURRENT_LIST_DIR}/kernel/src/os.c
    ${CMAKE_CURRENT_LIST_DIR}/kernel/src/task_api.c
    ${CMAKE_CURRENT_LIST_DIR}/port/rp2040/port.c
    ${CMAKE_CURRENT_LIST_DIR}/port/rp2040/pendsv.S
    ${CMAKE_CURRENT_LIST_DIR}/port/rp2040/svc.S
)
target_include_directories(rtos INTERFACE
    ${CMAKE_CURRENT_LIST_DIR}/kernel/include/rtos
    ${CMAKE_CURRENT_LIST_DIR}/kernel/src
    ${CMAKE_CURRENT_LIST_DIR}/port/rp2040
)
target_link_libraries(rtos INTERFACE
    pico_stdlib
    hardware_exception
    hardware_clocks
)

function(rtos_use_scheduler target sched)
    set(src ${sched})
    if(sched STREQUAL "rm")
        set(src fp_bitmap)
        target_compile_definitions(${target} PRIVATE RTOS_SCHED_ASSIGN_RM)
    elseif(sched STREQUAL "dm")
        set(src fp_bitmap)
        target_compile_definitions(${target} PRIVATE RTOS_SCHED_ASSIGN_DM)
    endif()
    target_sources(${target} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/kernel/src/sched/sched_${src}.c)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/kernel/src/sched)
    target_compile_definitions(${target} PRIVATE RTOS_SCHED_NAME="${sched}")
endfunction()

function(rtos_app name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE pico_stdlib)
    target_compile_options(${name} PRIVATE -Wall -Wextra)
    pico_enable_stdio_uart(${name} 1)
    if(RTOS_EMU)
        pico_enable_stdio_usb(${name} 0)
    else()
        pico_enable_stdio_usb(${name} 1)
    endif()
    pico_add_extra_outputs(${name})
endfunction()

rtos_app(hello apps/hello/main.c)

rtos_app(context_switch_demo
    apps/context_switch_demo/main.c
    apps/context_switch_demo/reg_stress.S
)
target_link_libraries(context_switch_demo PRIVATE rtos)
rtos_use_scheduler(context_switch_demo ${RTOS_SCHED})

foreach(sched ${RTOS_SCHEDULERS})
    rtos_app(context_switch_demo_${sched}
        apps/context_switch_demo/main.c
        apps/context_switch_demo/reg_stress.S
    )
    target_link_libraries(context_switch_demo_${sched} PRIVATE rtos)
    rtos_use_scheduler(context_switch_demo_${sched} ${sched})

    rtos_app(sched_bench_${sched}
        apps/sched_bench/main.c
        apps/sched_bench/workloads.c
        apps/sched_bench/burn.S
    )
    target_link_libraries(sched_bench_${sched} PRIVATE rtos hardware_gpio)
    target_compile_definitions(sched_bench_${sched} PRIVATE RTOS_TRACE RTOS_MAX_TASKS=20)
    rtos_use_scheduler(sched_bench_${sched} ${sched})
endforeach()
