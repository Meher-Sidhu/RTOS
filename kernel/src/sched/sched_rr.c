#include "sched_scan.h"

SCAN_NO_STATE

static inline bool never_better(const tcb_t *a, const tcb_t *b)
{
    (void)a;
    (void)b;
    return false;
}

tcb_t *sched_pick_next(tcb_t *curr)
{
    SCAN_PICK(curr, never_better);
}
