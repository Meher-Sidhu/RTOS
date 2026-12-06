#ifndef RTOS_CONFIG_H
#define RTOS_CONFIG_H

/* Cores the scheduler runs tasks on: 1 (core 0 only) or 2 (both RP2040
 * cores, one global ready set, tasks migrate unless pinned). */
#ifndef RTOS_NUM_CORES
#define RTOS_NUM_CORES     2
#endif

#if RTOS_NUM_CORES != 1 && RTOS_NUM_CORES != 2
#error "RTOS_NUM_CORES must be 1 or 2"
#endif

/* Task slots, including one idle task per core. */
#ifndef RTOS_MAX_TASKS
#define RTOS_MAX_TASKS     8
#endif

#ifndef RTOS_STACK_WORDS
#define RTOS_STACK_WORDS   256
#endif

#ifndef RTOS_TICK_HZ
#define RTOS_TICK_HZ       1000
#endif

#define RTOS_MAX_PRIORITY  31

#define RTOS_STACK_CANARY  0xDEADBEEFu

/* Canary words at the bottom of every stack, checked on each tick and on
 * every system call. */
#ifndef RTOS_STACK_GUARD_WORDS
#define RTOS_STACK_GUARD_WORDS 8
#endif

/* Run tasks privileged. The Pico SDK (stdio, mutexes, IRQ helpers) touches
 * the NVIC and uses CPSID, which fault or are ignored when unprivileged. */
#ifndef RTOS_TASKS_PRIVILEGED
#define RTOS_TASKS_PRIVILEGED 1
#endif

/* Program the MPU on both cores so unprivileged tasks can reach only flash,
 * the boot ROM, SRAM outside the kernel block, their own stack, the
 * kernel's public page (read-only), part of SIO, and an optional peripheral
 * grant. Privileged code is unaffected. */
#ifndef RTOS_MPU
#define RTOS_MPU 0
#endif

/* Make SRAM non-executable for unprivileged tasks. Off by default: SDK code
 * placed in RAM (__not_in_flash_func, .time_critical) would fault. */
#ifndef RTOS_MPU_SRAM_XN
#define RTOS_MPU_SRAM_XN 0
#endif

/* Kernel pools for mutexes, semaphores and queues (sync.h). Objects take a
 * slot on first use and keep it. Queue storage comes from one arena. */
#ifndef RTOS_MAX_MUTEXES
#define RTOS_MAX_MUTEXES 8
#endif
#ifndef RTOS_MAX_SEMS
#define RTOS_MAX_SEMS 8
#endif
#ifndef RTOS_MAX_QUEUES
#define RTOS_MAX_QUEUES 4
#endif
#ifndef RTOS_QUEUE_ARENA_BYTES
#define RTOS_QUEUE_ARENA_BYTES 512
#endif
/* Largest queue message. Messages are copied with interrupts off. */
#ifndef RTOS_QUEUE_MAX_MSG
#define RTOS_QUEUE_MAX_MSG 64
#endif

/* Kernel stdout buffer (io.h), drained by the stdout server. */
#ifndef RTOS_STDOUT_BUF
#define RTOS_STDOUT_BUF 512
#endif

#endif
