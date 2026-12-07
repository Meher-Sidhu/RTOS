#ifndef SCHED_H
#define SCHED_H

#include <stdbool.h>
#include "task.h"

// Called with the kernel lock held
void   sched_init(void);

void   sched_add(tcb_t *t);
void   sched_remove(tcb_t *t);

tcb_t *sched_pick_next(tcb_t *curr, int core);

bool   sched_preempt_needed(const tcb_t *curr, int core);

bool   sched_better(const tcb_t *a, const tcb_t *b);

#endif
