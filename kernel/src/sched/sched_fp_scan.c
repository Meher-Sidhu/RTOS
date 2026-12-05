#include "sched_scan.h"

SCAN_NO_STATE

static inline bool higher_priority(const tcb_t *a, const tcb_t *b)
{
    return a->priority > b->priority;
}

tcb_t *sched_pick_next(tcb_t *curr)
{
    SCAN_PICK(curr, higher_priority);
}
