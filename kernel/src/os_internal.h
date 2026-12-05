#ifndef OS_INTERNAL_H
#define OS_INTERNAL_H

#include <stdbool.h>
#include "task.h"
#include "task_api.h"

enum {
    SVC_START       = 0,
    SVC_YIELD       = 1,
    SVC_EXIT        = 2,
    SVC_CREATE      = 3,
    SVC_SLEEP       = 4,
    SVC_WAIT_PERIOD = 5,
};

extern tcb_t *volatile os_curr_tcb;
extern tcb_t *volatile os_next_tcb;
extern volatile bool os_started;
extern volatile uint32_t task_set_generation;

void os_tick(void);
void os_request_switch(tcb_t *next);
void os_svc_dispatch(uint32_t *frame);

extern tcb_t task_table[RTOS_MAX_TASKS];

static inline tcb_t *task_table_get(int id)
{
    return (id < 0 || id >= RTOS_MAX_TASKS) ? NULL : &task_table[id];
}

static inline tcb_t *task_idle(void)
{
    return &task_table[0];
}

void   task_table_init(void);
int    task_create_internal(task_entry_t entry, void *arg, const task_attr_t *attr, bool privileged);
void   task_exit_internal(tcb_t *t);

#endif
