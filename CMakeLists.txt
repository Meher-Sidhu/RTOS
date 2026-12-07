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
    ${CMAKE_CURRENT_LIST_DIR}/kernel/src/sync.c
    ${CMAKE_CURRENT_LIST_DIR}/kernel/src/io.c
    ${CMAKE_CURRENT_LIST_DIR}/port/rp2040/port.c
    ${CMAKE_CURRENT_LIST_DIR}/port/rp2040/mpu.c
    ${CMAKE_CURRENT_LIST_DIR}/port/rp2040/pendsv.S
    ${CMAKE_CURRENT_LIST_DIR}/port/rp2040/svc.S
    ${CMAKE_CURRENT_LIST_DIR}/port/rp2040/hardfault.S
)
target_include_directories(rtos INTERFACE
    ${CMAKE_CURRENT_LIST_DIR}/kernel/include/rtos
    ${CMAKE_CURRENT_LIST_DIR}/kernel/src
    ${CMAKE_CURRENT_LIST_DIR}/port/rp2040
)
target_link_libraries(rtos INTERFACE
    pico_stdlib
    pico_multicore
    hardware_exception
    hardware_clocks
    hardware_irq
    hardware_sync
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
    pico_add_linker_script_override_path(${target} ${CMAKE_CURRENT_LIST_DIR}/port/rp2040/ld
                                         FILES section_ram_vector_table.incl)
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
        # Wait up to 3 s for a host to open the port
        target_compile_definitions(${name} PRIVATE PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=3000)
    endif()
    pico_add_extra_outputs(${name})
endfunction()

set(GAME_DEMO_SRCS
    apps/game_demo/main.c
    apps/game_demo/display.c
    apps/game_demo/input.c
    apps/game_demo/arcade/arcade.c
    apps/game_demo/arcade/snake.c
    apps/game_demo/arcade/maze.c
    apps/game_demo/arcade/blocks.c
    apps/game_demo/arcade/breaker.c
    apps/game_demo/arcade/duel.c
    apps/game_demo/arcade/runner.c
    apps/game_demo/arcade/cycles.c
    apps/game_demo/arcade/arena.c
)
function(game_demo_app name sched)
    rtos_app(${name} ${GAME_DEMO_SRCS})
    target_link_libraries(${name} PRIVATE rtos hardware_gpio hardware_spi hardware_adc hardware_sync)
    target_compile_definitions(${name} PRIVATE RTOS_MPU=1)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/apps/game_demo
                                               ${CMAKE_CURRENT_LIST_DIR}/apps/game_demo/arcade)
    if(RTOS_EMU)
        target_compile_definitions(${name} PRIVATE RTOS_EMU)
    else()
        # GP0/GP1 are buttons 4 and 3 on the board; stdio stays on USB
        pico_enable_stdio_uart(${name} 0)
    endif()
    rtos_use_scheduler(${name} ${sched})
endfunction()

game_demo_app(game_demo ${RTOS_SCHED})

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

    game_demo_app(game_demo_${sched} ${sched})
endforeach()
