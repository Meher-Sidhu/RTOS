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
    # Kernel block first in RAM (see the file for the layout).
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
        # Output before a host opens the port is lost: give it up to 3 s.
        target_compile_definitions(${name} PRIVATE PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=3000)
    endif()
    pico_add_extra_outputs(${name})
endfunction()

rtos_app(hello apps/hello/main.c)

# Privilege rules and MPU checks for the emulator model (tools/emu/run.mjs --mpu).
# Bare metal: no RTOS.
rtos_app(mpu_test apps/mpu_test/main.c)
target_link_libraries(mpu_test PRIVATE hardware_exception)

# The kernel's MPU layout probed one access per task, faults contained
# (run with tools/emu/run.mjs --mpu). Faulted tasks keep their slots.
rtos_app(mpu_probe apps/mpu_probe/main.c)
target_link_libraries(mpu_probe PRIVATE rtos)
target_compile_definitions(mpu_probe PRIVATE RTOS_MPU=1 RTOS_MAX_TASKS=32)

# What memory protection costs: the same measurements with RTOS_MPU off and on,
# on one core (run with tools/emu/run.mjs --mpu).
foreach(mpu 0 1)
    if(mpu)
        set(name mpu_bench_on)
    else()
        set(name mpu_bench_off)
    endif()
    rtos_app(${name} apps/mpu_bench/main.c)
    target_link_libraries(${name} PRIVATE rtos)
    target_compile_definitions(${name} PRIVATE RTOS_MPU=${mpu} RTOS_NUM_CORES=1 RTOS_MAX_TASKS=24)
    rtos_use_scheduler(${name} fp_bitmap)
endforeach()
rtos_use_scheduler(mpu_probe fp_bitmap)

set(GAME_DEMO_SRCS
    apps/game_demo/main.c
    apps/game_demo/audio.c
    apps/game_demo/display.c
    apps/game_demo/input.c
    apps/game_demo/arcade/arcade.c
    apps/game_demo/arcade/snake.c
    apps/game_demo/arcade/maze.c
    apps/game_demo/arcade/blocks.c
    apps/game_demo/arcade/breaker.c
    apps/game_demo/arcade/duel.c
    apps/game_demo/arcade/runner.c
)
function(game_demo_app name sched)
    rtos_app(${name} ${GAME_DEMO_SRCS})
    target_link_libraries(${name} PRIVATE rtos hardware_gpio hardware_spi hardware_pwm hardware_sync)
    # Tasks run unprivileged (apps/game_demo/main.c); the MPU confines them.
    target_compile_definitions(${name} PRIVATE RTOS_MPU=1)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/apps/game_demo
                                               ${CMAKE_CURRENT_LIST_DIR}/apps/game_demo/arcade)
    if(RTOS_EMU)
        target_compile_definitions(${name} PRIVATE RTOS_EMU)
    endif()
    rtos_use_scheduler(${name} ${sched})
endfunction()

game_demo_app(game_demo ${RTOS_SCHED})

# ---- Atari 2600 player ---------------------------------------------------------
# Test cartridges are assembled at build time; every .bin/.a26 dropped into
# apps/atari/roms/ is compiled into flash too (re-run cmake after adding one).
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(ATARI_DIR ${CMAKE_CURRENT_LIST_DIR}/apps/atari)
set(ATARI_GEN ${CMAKE_CURRENT_BINARY_DIR}/atari)
file(MAKE_DIRECTORY ${ATARI_GEN})

set(ATARI_ROM_FILES)
set(ATARI_ROM_NAMES)
foreach(cart patrol cputest)
    set(bin ${ATARI_GEN}/${cart}.bin)
    add_custom_command(OUTPUT ${bin}
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_LIST_DIR}/tools/asm6502.py
                ${ATARI_DIR}/testcart/${cart}.asm ${bin} --base 0xF000 --size 4096
        DEPENDS ${ATARI_DIR}/testcart/${cart}.asm ${ATARI_DIR}/testcart/vcs.inc
                ${CMAKE_CURRENT_LIST_DIR}/tools/asm6502.py
        COMMENT "Assembling Atari test cartridge ${cart}")
    list(APPEND ATARI_ROM_FILES ${bin})
endforeach()
list(APPEND ATARI_ROM_NAMES "STAR PATROL" "CPU TEST")

file(GLOB ATARI_USER_ROMS CONFIGURE_DEPENDS ${ATARI_DIR}/roms/*.bin ${ATARI_DIR}/roms/*.a26)
list(SORT ATARI_USER_ROMS)
foreach(rom ${ATARI_USER_ROMS})
    get_filename_component(name ${rom} NAME_WE)
    string(TOUPPER "${name}" name)
    string(REGEX REPLACE "[^A-Z0-9:!.+-]" " " name "${name}")
    string(SUBSTRING "${name}" 0 22 name)
    list(APPEND ATARI_ROM_FILES ${rom})
    list(APPEND ATARI_ROM_NAMES "${name}")
endforeach()

set(asm "/* Generated by CMakeLists.txt: Atari ROM table. */\n")
string(APPEND asm "    .section .rodata.atari_roms, \"a\"\n")
list(LENGTH ATARI_ROM_FILES nroms)
set(table "")
set(names "")
set(i 0)
foreach(rom ${ATARI_ROM_FILES})
    list(GET ATARI_ROM_NAMES ${i} name)
    string(APPEND asm "    .balign 4\nrom_${i}:\n    .incbin \"${rom}\"\nrom_${i}_end:\n")
    string(APPEND table "    .word name_${i}, rom_${i}, rom_${i}_end - rom_${i}\n")
    string(APPEND names "name_${i}: .asciz \"${name}\"\n")
    math(EXPR i "${i} + 1")
endforeach()
string(APPEND asm "    .balign 4\n    .global atari_roms\natari_roms:\n${table}")
string(APPEND asm "    .global atari_rom_count\natari_rom_count: .word ${nroms}\n${names}")
file(CONFIGURE OUTPUT ${ATARI_GEN}/atari_roms.S CONTENT "${asm}")
set_source_files_properties(${ATARI_GEN}/atari_roms.S PROPERTIES OBJECT_DEPENDS "${ATARI_ROM_FILES}")
add_custom_target(atari_rom_images DEPENDS ${ATARI_ROM_FILES})

rtos_app(atari
    apps/game_demo/main.c
    apps/game_demo/audio.c
    apps/game_demo/display.c
    apps/game_demo/input.c
    apps/atari/atari_game.c
    apps/atari/core/a2600.c
    apps/atari/core/tia.c
    ${ATARI_GEN}/atari_roms.S
)
add_dependencies(atari atari_rom_images)
target_link_libraries(atari PRIVATE rtos hardware_gpio hardware_spi hardware_pwm hardware_sync)
target_include_directories(atari PRIVATE ${ATARI_DIR} ${ATARI_DIR}/core ${CMAKE_CURRENT_LIST_DIR}/apps/game_demo)
# The emulator's per-instruction code runs from RAM (copied at boot), not XIP flash.
target_compile_definitions(atari PRIVATE RTOS_MPU=1 RTOS_STACK_WORDS=512
    "A26_HOT=__attribute__((section(\".time_critical.a26\")))")
if(RTOS_EMU)
    target_compile_definitions(atari PRIVATE RTOS_EMU)
endif()
rtos_use_scheduler(atari ${RTOS_SCHED})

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
    game_demo_app(game_demo_${sched} ${sched})

    rtos_app(kernel_tests_${sched} apps/kernel_tests/main.c)
    target_link_libraries(kernel_tests_${sched} PRIVATE rtos)
    target_compile_definitions(kernel_tests_${sched} PRIVATE RTOS_MAX_TASKS=16 RTOS_MPU=1)
    rtos_use_scheduler(kernel_tests_${sched} ${sched})

    rtos_app(kernel_tests_1core_${sched} apps/kernel_tests/main.c)
    target_link_libraries(kernel_tests_1core_${sched} PRIVATE rtos)
    target_compile_definitions(kernel_tests_1core_${sched} PRIVATE RTOS_MAX_TASKS=16 RTOS_NUM_CORES=1 RTOS_MPU=1)
    rtos_use_scheduler(kernel_tests_1core_${sched} ${sched})

    target_link_libraries(sched_bench_${sched} PRIVATE rtos hardware_gpio)
    # Scheduler cost and policy comparison on one core, so results stay
    # comparable across schedulers and with earlier runs.
    target_compile_definitions(sched_bench_${sched} PRIVATE RTOS_TRACE RTOS_MAX_TASKS=20 RTOS_NUM_CORES=1)
    rtos_use_scheduler(sched_bench_${sched} ${sched})
endforeach()
