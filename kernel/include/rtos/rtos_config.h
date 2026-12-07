#ifndef RTOS_CONFIG_H
#define RTOS_CONFIG_H

#ifndef RTOS_NUM_CORES
#define RTOS_NUM_CORES     2
#endif

#if RTOS_NUM_CORES != 1 && RTOS_NUM_CORES != 2
#error "Only up to 2 cores are supported"
#endif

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

// Stack guard pattern, checked every tick
#define RTOS_STACK_CANARY  0xDEADBEEFu

#ifndef RTOS_STACK_GUARD_WORDS
#define RTOS_STACK_GUARD_WORDS 8
#endif

// Pico SDK stdio and locks need privileged tasks
#ifndef RTOS_TASKS_PRIVILEGED
#define RTOS_TASKS_PRIVILEGED 1
#endif

// Isolate unprivileged tasks with the MPU
#ifndef RTOS_MPU
#define RTOS_MPU 0
#endif

// SRAM non-executable for unprivileged tasks (breaks SDK code placed in RAM)
#ifndef RTOS_MPU_SRAM_XN
#define RTOS_MPU_SRAM_XN 0
#endif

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
#ifndef RTOS_QUEUE_MAX_MSG
#define RTOS_QUEUE_MAX_MSG 64
#endif
#ifndef RTOS_STDOUT_BUF
#define RTOS_STDOUT_BUF 512
#endif

#endif
