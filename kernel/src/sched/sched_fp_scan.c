#include "sched_scan.h"

SCAN_NO_STATE

static inline bool higher_priority(const tcb_t *a, const tcb_t *b)
{
    return task_prio(a) > task_prio(b);
}

tcb_t *sched_pick_next(tcb_t *curr, int core)
{
    SCAN_PICK(curr, core, higher_priority);
}

bool sched_preempt_needed(const tcb_t *curr, int core)
{
    SCAN_PREEMPT(curr, core, higher_priority);
}

bool sched_better(const tcb_t *a, const tcb_t *b)
{
    return higher_priority(a, b);
}
