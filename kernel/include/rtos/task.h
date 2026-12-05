#ifndef TASK_H
#define TASK_H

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

    uint32_t period;
    uint32_t rel_deadline;
    uint32_t next_release;
    uint32_t abs_deadline;
    uint32_t wake_tick;
    uint32_t jobs_skipped;

    struct tcb *sched_next;
    struct tcb *sched_prev;
    struct tcb *sleep_next;

    uint32_t stack[RTOS_STACK_WORDS] __attribute__((aligned(8)));
} tcb_t;

#define TCB_OFFSET_SP       0
#define TCB_OFFSET_CONTROL  4

_Static_assert(offsetof(tcb_t, sp) == TCB_OFFSET_SP, "pendsv.S expects sp at offset 0");
_Static_assert(offsetof(tcb_t, control) == TCB_OFFSET_CONTROL, "pendsv.S expects control at offset 4");

#endif
