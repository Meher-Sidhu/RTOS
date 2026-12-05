#include <stddef.h>
#include "os_internal.h"
#include "sched.h"

#define LEVELS (RTOS_MAX_PRIORITY + 1)
#define PERIODIC_BASE 16

static tcb_t *heads[LEVELS];
static uint32_t ready_bits;
static uint32_t seen_generation;

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static bool queued(const tcb_t *t)
{
    return t->sched_prev != NULL;
}

static void link(tcb_t *t)
{
    int p = t->eff_priority;
    tcb_t *h = heads[p];

    if (h == NULL) {
        t->sched_next = t;
        t->sched_prev = t;
        heads[p] = t;
        ready_bits |= 1u << p;
        return;
    }
    t->sched_next = h;
    t->sched_prev = h->sched_prev;
    h->sched_prev->sched_next = t;
    h->sched_prev = t;
}

static void unlink(tcb_t *t)
{
    int p = t->eff_priority;

    if (t->sched_next == t) {
        heads[p] = NULL;
        ready_bits &= ~(1u << p);
    } else {
        t->sched_prev->sched_next = t->sched_next;
        t->sched_next->sched_prev = t->sched_prev;
        if (heads[p] == t) {
            heads[p] = t->sched_next;
        }
    }
    t->sched_next = NULL;
    t->sched_prev = NULL;
}

#if defined(RTOS_SCHED_ASSIGN_RM) || defined(RTOS_SCHED_ASSIGN_DM)
static uint32_t assign_key(const tcb_t *t)
{
#ifdef RTOS_SCHED_ASSIGN_RM
    return t->period;
#else
    return t->rel_deadline;
#endif
}

static int effective_priority(const tcb_t *t)
{
    if (t->period == 0) {
        return clamp(t->priority, 0, PERIODIC_BASE - 1);
    }
    int rank = 0;
    for (int i = 0; i < RTOS_MAX_TASKS; i++) {
        tcb_t *o = task_table_get(i);
        if (o->state != TASK_UNUSED && o->period != 0 && assign_key(o) < assign_key(t)) {
            rank++;
        }
    }
    return clamp(RTOS_MAX_PRIORITY - rank, PERIODIC_BASE, RTOS_MAX_PRIORITY);
}
#else
static int effective_priority(const tcb_t *t)
{
    return clamp(t->priority, 0, RTOS_MAX_PRIORITY);
}
#endif

static void reassign_all(void)
{
    bool was_queued[RTOS_MAX_TASKS];

    for (int i = 0; i < RTOS_MAX_TASKS; i++) {
        tcb_t *t = task_table_get(i);
        was_queued[i] = queued(t);
        if (was_queued[i]) {
            unlink(t);
        }
    }
    for (int i = 0; i < RTOS_MAX_TASKS; i++) {
        tcb_t *t = task_table_get(i);
        if (t->state != TASK_UNUSED) {
            t->eff_priority = effective_priority(t);
        }
    }
    for (int i = 0; i < RTOS_MAX_TASKS; i++) {
        if (was_queued[i]) {
            link(task_table_get(i));
        }
    }
    seen_generation = task_set_generation;
}

void sched_init(void)
{
    for (int i = 0; i < LEVELS; i++) {
        heads[i] = NULL;
    }
    ready_bits = 0;
    seen_generation = (uint32_t)-1;
}

void sched_add(tcb_t *t)
{
    if (seen_generation != task_set_generation) {
        reassign_all();
    }
    if (t == task_idle() || queued(t)) {
        return;
    }
    link(t);
}

void sched_remove(tcb_t *t)
{
    if (queued(t)) {
        unlink(t);
    }
}

tcb_t *sched_pick_next(tcb_t *curr)
{
    if (ready_bits == 0) {
        return task_idle();
    }
    int top = 31 - __builtin_clz(ready_bits);
    tcb_t *h = heads[top];
    if (h == curr && h->sched_next != h) {
        h = h->sched_next;
        heads[top] = h;
    }
    return h;
}
