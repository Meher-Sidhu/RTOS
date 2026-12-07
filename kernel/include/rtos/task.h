#ifndef TASK_H
#define TASK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "rtos_config.h"

typedef enum {
    TASK_UNUSED = 0,
    TASK_READY,
    TASK_RUNNING,
    TASK_BLOCKED,
    TASK_FAULTED,
} task_state_t;

typedef void (*task_entry_t)(void *arg);

#define TASK_NO_DEADLINE UINT32_MAX

#define TASK_NAME_LEN 16

typedef struct tcb {
    uint32_t *sp;
    uint32_t control;

    int id;
    int priority;
    int eff_priority;
    volatile task_state_t state;
    task_entry_t entry;
    void *arg;
    const char *name;
    char name_buf[TASK_NAME_LEN];

    uint32_t period;
    uint32_t rel_deadline;
    uint32_t next_release;
    uint32_t abs_deadline;
    uint32_t wake_tick;
    uint32_t jobs_skipped;
    uint32_t ready_seq;

    uint32_t affinity;      // bit n: may run on core n
    volatile int8_t core;   // last core run on, -1 before first run
    // Context still live on a core; must not start elsewhere until cleared
    volatile bool on_cpu;

    struct tcb *sched_next;
    struct tcb *sched_prev;
    struct tcb *sleep_next;
    int sched_key;

    struct sync_waitq *wait_q;
    struct tcb *wait_next;
    uint32_t *wait_frame;
    struct sync_mutex *wait_mutex;
    void *wait_buf;

    struct sync_mutex *held;
    struct tcb *donor;      // best waiter on a held mutex (priority inheritance)

    uint32_t fault_pc;

    uint32_t *stack;        // lowest word of the stack

    uint32_t mpu_stack_rbar;
    uint32_t mpu_stack_rasr;
    uint32_t mpu_grant_rbar;
    uint32_t mpu_grant_rasr;
} tcb_t;

#define TCB_OFFSET_SP       0
#define TCB_OFFSET_CONTROL  4

_Static_assert(offsetof(tcb_t, sp) == TCB_OFFSET_SP, "pendsv.S expects sp at offset 0");
_Static_assert(offsetof(tcb_t, control) == TCB_OFFSET_CONTROL, "pendsv.S expects control at offset 4");

#endif
