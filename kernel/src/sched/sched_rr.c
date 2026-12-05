#include "sched_scan.h"

SCAN_NO_STATE

static inline bool never_better(const tcb_t *a, const tcb_t *b)
{
    (void)a;
    (void)b;
    return false;
}

tcb_t *sched_pick_next(tcb_t *curr, int core)
{
    SCAN_PICK(curr, core, never_better);
}

bool sched_preempt_needed(const tcb_t *curr, int core)
{
    SCAN_PREEMPT(curr, core, never_better);
}

bool sched_better(const tcb_t *a, const tcb_t *b)
{
    return never_better(a, b);
}
