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

option(RTOS_EMU "Build for the rp2040js emulator (stdio on UART only)" OFF)

add_library(rtos INTERFACE)
target_sources(rtos INTERFACE
    ${CMAKE_CURRENT_LIST_DIR}/kernel/src/os.c
    ${CMAKE_CURRENT_LIST_DIR}/kernel/src/task_api.c
    ${CMAKE_CURRENT_LIST_DIR}/kernel/src/sched_rr.c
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
