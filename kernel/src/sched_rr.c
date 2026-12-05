#include <stddef.h>
#include "sched.h"
#include "os_internal.h"

void sched_init(void)
{
}

void sched_add(tcb_t *t)
{
    (void)t;
}

void sched_remove(tcb_t *t)
{
    (void)t;
}

tcb_t *sched_pick_next(tcb_t *curr)
{
    tcb_t *idle = task_idle();
    int start = (curr != NULL) ? curr->id : 0;

    for (int k = 1; k <= RTOS_MAX_TASKS; k++) {
        tcb_t *t = task_table_get((start + k) % RTOS_MAX_TASKS);
        if (t == idle) {
            continue;
        }
        if (t->state == TASK_READY || (t == curr && t->state == TASK_RUNNING)) {
            return t;
        }
    }
    return idle;
}
