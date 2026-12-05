#ifndef SCHED_H
#define SCHED_H

#include "task.h"

void   sched_init(void);
void   sched_add(tcb_t *t);
void   sched_remove(tcb_t *t);
tcb_t *sched_pick_next(tcb_t *curr);

#endif
