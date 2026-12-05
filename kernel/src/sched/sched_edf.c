#include "sched_scan.h"

SCAN_NO_STATE

static inline bool earlier_deadline(const tcb_t *a, const tcb_t *b)
{
    return a->abs_deadline < b->abs_deadline;
}

tcb_t *sched_pick_next(tcb_t *curr)
{
    SCAN_PICK(curr, earlier_deadline);
}
