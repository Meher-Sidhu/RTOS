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

#endif
