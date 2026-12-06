#include "sched_scan.h"

SCAN_NO_STATE

static inline bool earlier_deadline(const tcb_t *a, const tcb_t *b)
{
    return deadline_before(task_deadline(a), task_deadline(b));
}

tcb_t *sched_pick_next(tcb_t *curr, int core)
{
    SCAN_PICK(curr, core, earlier_deadline);
}

bool sched_preempt_needed(const tcb_t *curr, int core)
{
    SCAN_PREEMPT(curr, core, earlier_deadline);
}

bool sched_better(const tcb_t *a, const tcb_t *b)
{
    return earlier_deadline(a, b);
}
