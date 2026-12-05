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

typedef struct tcb {
    uint32_t *sp;
    uint32_t control;

    int id;
    int priority;
    volatile task_state_t state;
    task_entry_t entry;
    void *arg;

    uint32_t stack[RTOS_STACK_WORDS] __attribute__((aligned(8)));
} tcb_t;

#define TCB_OFFSET_SP       0
#define TCB_OFFSET_CONTROL  4

_Static_assert(offsetof(tcb_t, sp) == TCB_OFFSET_SP, "pendsv.S expects sp at offset 0");
_Static_assert(offsetof(tcb_t, control) == TCB_OFFSET_CONTROL, "pendsv.S expects control at offset 4");

#endif
