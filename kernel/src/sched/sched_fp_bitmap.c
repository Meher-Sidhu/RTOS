#include <stddef.h>
#include "os_internal.h"
#include "sched.h"

#define LEVELS (RTOS_MAX_PRIORITY + 1)
#define PERIODIC_BASE 16

static tcb_t *heads[LEVELS] KERNEL_DATA;
static uint32_t ready_bits KERNEL_DATA;
static uint32_t seen_generation KERNEL_DATA;

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* Ready level: the assigned priority, raised to a donor's under priority
 * inheritance. */
static int level(const tcb_t *t)
{
    int p = t->eff_priority;
    for (const tcb_t *d = t->donor; d != NULL; d = d->donor) {
        if (d->eff_priority > p) {
            p = d->eff_priority;
        }
    }
    return p;
}

static bool queued(const tcb_t *t)
{
    return t->sched_prev != NULL;
}

static void link(tcb_t *t)
{
    int p = level(t);
    tcb_t *h = heads[p];

    t->sched_key = p;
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
    int p = t->sched_key;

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

/* Rare (task set changed), so kept out of line: inlined, its register use
 * would slow every sched_add(). */
static __attribute__((noinline)) void reassign_all(void)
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
    if (task_is_idle(t) || queued(t)) {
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

/* The rings hold READY tasks only, oldest at the head: a task leaves its
 * ring when chosen to run and rejoins at the tail when switched out, so equal
 * tasks take turns in FIFO order across both cores. A head can still be
 * unusable for this core (pinned elsewhere, or still being switched out), so
 * each ring is walked to the first task this core can take. */

static bool keeps(const tcb_t *curr)
{
    return curr != NULL && !task_is_idle(curr) && curr->state == TASK_RUNNING;
}

bool sched_preempt_needed(const tcb_t *curr, int core)
{
    uint32_t bits = ready_bits;

    if (keeps(curr)) {
        bits &= ~((2u << level(curr)) - 1u);
    }
    while (bits != 0) {
        int top = 31 - __builtin_clz(bits);
        tcb_t *h = heads[top];
        tcb_t *t = h;
        do {
            if (task_allowed_on(t, core)) {
                return true;
            }
            t = t->sched_next;
        } while (t != h);
        bits &= ~(1u << top);
    }
    return false;
}

static tcb_t *first_takeable(tcb_t *h, int core)
{
    tcb_t *t = h;
    do {
        if (sched_can_take(t, core)) {
            return t;
        }
        t = t->sched_next;
    } while (t != h);
    return NULL;
}

/* Levels below `floor` lose to curr. Walks past levels with nothing this
 * core can take; only reached when the top head is unusable. */
static __attribute__((noinline)) tcb_t *pick_slow(tcb_t *curr, int core, int floor, uint32_t bits)
{
    while (bits != 0) {
        int top = 31 - __builtin_clz(bits);
        if (top < floor) {
            break;
        }
        tcb_t *t = first_takeable(heads[top], core);
        if (t != NULL) {
            return t;
        }
        bits &= ~(1u << top);
    }
    return floor >= 0 ? curr : task_idle(core);
}

/* Highest level first. curr keeps the core unless a task at a higher level,
 * or at its own level, can take it. The common case is the head of the top
 * level, which on one core is always takeable. */
tcb_t *sched_pick_next(tcb_t *curr, int core)
{
    int floor = keeps(curr) ? level(curr) : -1;
    uint32_t bits = ready_bits;

    if (bits == 0) {
        return floor >= 0 ? curr : task_idle(core);
    }
    int top = 31 - __builtin_clz(bits);
    if (top < floor) {
        return curr;
    }
    tcb_t *h = heads[top];
    if (sched_can_take(h, core)) {
        return h;
    }
    return pick_slow(curr, core, floor, bits);
}

bool sched_better(const tcb_t *a, const tcb_t *b)
{
    return level(a) > level(b);
}
