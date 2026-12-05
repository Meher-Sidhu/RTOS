#ifndef SCHED_SCAN_H
#define SCHED_SCAN_H

#include <stdbool.h>
#include <stddef.h>
#include "os_internal.h"
#include "sched.h"

static inline bool scan_ready(const tcb_t *t)
{
    return t->state == TASK_READY || t->state == TASK_RUNNING;
}

#define SCAN_PICK(curr, better)                                              \
    do {                                                                     \
        tcb_t *idle_ = task_idle();                                          \
        tcb_t *best_ = NULL;                                                 \
        int start_ = (curr) != NULL ? (curr)->id : 0;                        \
        for (int k_ = 1; k_ <= RTOS_MAX_TASKS; k_++) {                       \
            int i_ = start_ + k_;                                            \
            if (i_ >= RTOS_MAX_TASKS) {                                      \
                i_ -= RTOS_MAX_TASKS;                                        \
            }                                                                \
            tcb_t *t_ = task_table_get(i_);                                  \
            if (t_ == idle_ || !scan_ready(t_)) {                            \
                continue;                                                    \
            }                                                                \
            if (best_ == NULL || better(t_, best_)) {                        \
                best_ = t_;                                                  \
            }                                                                \
        }                                                                    \
        return best_ != NULL ? best_ : idle_;                                \
    } while (0)

#define SCAN_NO_STATE                                                        \
    void sched_init(void) {}                                                 \
    void sched_add(tcb_t *t) { (void)t; }                                    \
    void sched_remove(tcb_t *t) { (void)t; }

#endif
