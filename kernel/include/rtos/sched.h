#ifndef SCHED_H
#define SCHED_H

#include <stdbool.h>
#include "task.h"

/* Scheduler policy. The kernel calls these with its lock held.
 *
 * `curr` is the task core `core` is running (state TASK_RUNNING), a task it
 * just blocked or ended, or NULL. Tasks RUNNING on another core belong to
 * that core and are never candidates.
 */
void   sched_init(void);

/* t became READY (created, woken, or switched out while still runnable). */
void   sched_add(tcb_t *t);
/* t is no longer READY: it was chosen to run, blocked, ended or faulted. */
void   sched_remove(tcb_t *t);

/* Task for `core` to run next: a task sched_can_take() accepts, curr if it
 * is still RUNNING, or the core's idle task. Among equally ranked tasks the
 * one READY longest goes first, and a RUNNING curr yields to such a task. */
tcb_t *sched_pick_next(tcb_t *curr, int core);

/* True if some READY task allowed on `core` should run instead of curr
 * (strictly better, not merely equal). Counts tasks still being switched
 * out elsewhere. Does not change any scheduler state. */
bool   sched_preempt_needed(const tcb_t *curr, int core);

/* True if a should run before b under this policy (neither is idle). Used to
 * send newly ready work to the core running the weaker task. */
bool   sched_better(const tcb_t *a, const tcb_t *b);

#endif
