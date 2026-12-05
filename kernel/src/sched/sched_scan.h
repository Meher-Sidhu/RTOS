#ifndef SCHED_SCAN_H
#define SCHED_SCAN_H

#include <stdbool.h>
#include <stddef.h>
#include "os_internal.h"
#include "sched.h"

/* Table-scan schedulers. better(a, b) is true if a should run before b;
 * ties go to the task READY longest, so equal tasks take turns in FIFO order
 * across both cores. */

static inline bool scan_keeps(const tcb_t *curr)
{
    return curr != NULL && !task_is_idle(curr) && curr->state == TASK_RUNNING;
}

#define SCAN_PICK(curr, core, better)                                        \
    do {                                                                     \
        tcb_t *best_ = NULL;                                                 \
        for (int i_ = 0; i_ < RTOS_MAX_TASKS; i_++) {                        \
            tcb_t *t_ = task_table_get(i_);                                  \
            if (task_is_idle(t_) || !sched_can_take(t_, core)) {             \
                continue;                                                    \
            }                                                                \
            if (best_ == NULL || better(t_, best_) ||                        \
                (!better(best_, t_) && ready_before(t_, best_))) {           \
                best_ = t_;                                                  \
            }                                                                \
        }                                                                    \
        if (scan_keeps(curr) && (best_ == NULL || better((curr), best_))) {  \
            return (curr);                                                   \
        }                                                                    \
        return best_ != NULL ? best_ : task_idle(core);                      \
    } while (0)

#define SCAN_PREEMPT(curr, core, better)                                     \
    do {                                                                     \
        bool keep_ = scan_keeps(curr);                                       \
        for (int i_ = 0; i_ < RTOS_MAX_TASKS; i_++) {                        \
            tcb_t *t_ = task_table_get(i_);                                  \
            if (task_is_idle(t_) || t_ == (curr) || !sched_wants(t_, core)) { \
                continue;                                                    \
            }                                                                \
            if (!keep_ || better(t_, (curr))) {                              \
                return true;                                                 \
            }                                                                \
        }                                                                    \
        return false;                                                        \
    } while (0)

#define SCAN_NO_STATE                                                        \
    void sched_init(void) {}                                                 \
    void sched_add(tcb_t *t) { (void)t; }                                    \
    void sched_remove(tcb_t *t) { (void)t; }

#endif
