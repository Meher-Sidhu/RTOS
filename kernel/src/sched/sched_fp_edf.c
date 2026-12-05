#include "sched_scan.h"

SCAN_NO_STATE

static inline bool priority_then_deadline(const tcb_t *a, const tcb_t *b)
{
    if (a->priority != b->priority) {
        return a->priority > b->priority;
    }
    return deadline_before(a->abs_deadline, b->abs_deadline);
}

tcb_t *sched_pick_next(tcb_t *curr, int core)
{
    SCAN_PICK(curr, core, priority_then_deadline);
}

bool sched_preempt_needed(const tcb_t *curr, int core)
{
    SCAN_PREEMPT(curr, core, priority_then_deadline);
}

bool sched_better(const tcb_t *a, const tcb_t *b)
{
    return priority_then_deadline(a, b);
}
