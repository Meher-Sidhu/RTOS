#ifndef OS_INTERNAL_H
#define OS_INTERNAL_H

#include <stdbool.h>
#include "task.h"

enum {
    SVC_START  = 0,
    SVC_YIELD  = 1,
    SVC_EXIT   = 2,
    SVC_CREATE = 3,
};

extern tcb_t *volatile os_curr_tcb;
extern tcb_t *volatile os_next_tcb;
extern volatile bool os_started;

void os_tick(void);
void os_request_switch(tcb_t *next);
void os_svc_dispatch(uint32_t *frame);

void   task_table_init(void);
tcb_t *task_table_get(int id);
tcb_t *task_idle(void);
int    task_create_internal(task_entry_t entry, void *arg, int priority, bool privileged);
void   task_exit_internal(tcb_t *t);

#endif
