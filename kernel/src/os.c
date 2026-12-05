#include "os.h"

#include <stddef.h>
#include <string.h>
#include "os_internal.h"
#include "port.h"
#include "sched.h"

tcb_t *volatile os_curr_tcb = NULL;
tcb_t *volatile os_next_tcb = NULL;
volatile bool os_started = false;

static volatile uint32_t os_tick_count = 0;
static uint32_t os_start_us = 0;

static os_trace_t trace;
static tcb_t *sleep_head;
static uint32_t cycle_bias;

__attribute__((weak)) void os_tick_hook(uint32_t tick)
{
    (void)tick;
}

#ifdef RTOS_TRACE
static void stat_add(os_stat_t *s, uint32_t v)
{
    if (s->n == 0 || v < s->min) {
        s->min = v;
    }
    if (v > s->max) {
        s->max = v;
    }
    s->sum += v;
    s->n++;
}

static uint32_t cycles_since(uint32_t mark)
{
    uint32_t d = port_cycle_delta(mark, port_cycle_mark());
    return d > cycle_bias ? d - cycle_bias : 0;
}
#endif

static tcb_t *pick(tcb_t *curr)
{
#ifdef RTOS_TRACE
    uint32_t mark = port_cycle_mark();
    tcb_t *next = sched_pick_next(curr);
    stat_add(&trace.pick, cycles_since(mark));
    return next;
#else
    return sched_pick_next(curr);
#endif
}

#ifdef RTOS_TRACE
static void check_inversions(tcb_t *next)
{
    tcb_t *idle = task_idle();
    int max_prio = -1;
    uint32_t min_deadline = TASK_NO_DEADLINE;

    for (int i = 0; i < RTOS_MAX_TASKS; i++) {
        tcb_t *t = task_table_get(i);
        if (t == idle || (t->state != TASK_READY && t->state != TASK_RUNNING)) {
            continue;
        }
        if (t->priority > max_prio) {
            max_prio = t->priority;
        }
        if (t->abs_deadline < min_deadline) {
            min_deadline = t->abs_deadline;
        }
    }
    if (next == idle || max_prio < 0) {
        return;
    }
    if (next->priority < max_prio) {
        trace.prio_inversions++;
    }
    if (next->abs_deadline > min_deadline) {
        trace.deadline_inversions++;
    }
}
#endif

void os_init(void)
{
    os_curr_tcb = NULL;
    os_next_tcb = NULL;
    os_started = false;
    os_tick_count = 0;
    sleep_head = NULL;
    os_trace_reset();
    sched_init();
    task_table_init();
}

void os_start(void)
{
    os_start_us = port_time_us();
    port_init();
    uint32_t a = port_cycle_mark();
    cycle_bias = port_cycle_delta(a, port_cycle_mark());
    os_started = true;
    port_start_first_task();
}

uint32_t os_ticks(void)
{
    return os_tick_count;
}

uint32_t os_tick_to_us(uint32_t tick)
{
    return os_start_us + tick * (1000000u / RTOS_TICK_HZ);
}

const os_trace_t *os_trace_get(void)
{
    return &trace;
}

void os_trace_reset(void)
{
    memset(&trace, 0, sizeof trace);
}

void os_request_switch(tcb_t *next)
{
    tcb_t *curr = os_curr_tcb;

    if (next == curr) {
        return;
    }
    if (curr != NULL && curr->state == TASK_RUNNING) {
        curr->state = TASK_READY;
    }
    next->state = TASK_RUNNING;
    os_next_tcb = next;
    trace.switches++;
    port_pend_switch();
}

static void sleep_insert(tcb_t *t)
{
#ifdef RTOS_TRACE
    uint32_t mark = port_cycle_mark();
#endif
    tcb_t **link = &sleep_head;

    while (*link != NULL && (int32_t)((*link)->wake_tick - t->wake_tick) <= 0) {
        link = &(*link)->sleep_next;
    }
    t->sleep_next = *link;
    *link = t;
#ifdef RTOS_TRACE
    stat_add(&trace.sleep_insert, cycles_since(mark));
#endif
}

static void block_until(tcb_t *t, uint32_t tick)
{
    t->state = TASK_BLOCKED;
    t->wake_tick = tick;
    sched_remove(t);
    sleep_insert(t);
}

static void wake_due(uint32_t now)
{
    while (sleep_head != NULL && (int32_t)(now - sleep_head->wake_tick) >= 0) {
        tcb_t *t = sleep_head;
        sleep_head = t->sleep_next;
        t->sleep_next = NULL;
        t->state = TASK_READY;
        sched_add(t);
    }
}

static void next_period(tcb_t *t)
{
    uint32_t now = os_tick_count;

    if (t->period == 0) {
        return;
    }
    t->next_release += t->period;
    if ((int32_t)(now - t->next_release) >= (int32_t)t->period) {
        uint32_t behind = (now - t->next_release) / t->period;
        t->next_release += behind * t->period;
        t->jobs_skipped += behind;
    }
    t->abs_deadline = t->next_release + t->rel_deadline;
    if ((int32_t)(t->next_release - now) > 0) {
        block_until(t, t->next_release);
    }
}

void os_tick(void)
{
    uint32_t mark = port_cycle_mark();
    uint32_t now = ++os_tick_count;
    tcb_t *curr = os_curr_tcb;

    if (now == 1) {
        os_start_us = port_time_us() - 1000000u / RTOS_TICK_HZ;
    }
    if (curr == NULL) {
        return;
    }
    wake_due(now);
    if (curr->stack[0] != RTOS_STACK_CANARY && curr->state == TASK_RUNNING) {
        curr->state = TASK_FAULTED;
        sched_remove(curr);
    }
    tcb_t *next = pick(curr);
    os_request_switch(next);
#ifdef RTOS_TRACE
    stat_add(&trace.tick, cycles_since(mark));
    trace.ticks++;
    check_inversions(next);
#else
    (void)mark;
#endif
    os_tick_hook(now);
}

void os_svc_dispatch(uint32_t *frame)
{
    uint8_t svc_number = ((uint8_t *)frame[6])[-2];
    tcb_t *curr = os_curr_tcb;

    switch (svc_number) {
    case SVC_START:
        os_curr_tcb = NULL;
        os_request_switch(pick(NULL));
        break;
    case SVC_YIELD:
        os_request_switch(pick(curr));
        break;
    case SVC_EXIT:
        task_exit_internal(curr);
        os_request_switch(pick(curr));
        break;
    case SVC_CREATE:
        frame[0] = (uint32_t)task_create_internal((task_entry_t)frame[0], (void *)frame[1],
                                                  (const task_attr_t *)frame[2], false);
        break;
    case SVC_SLEEP:
        if (frame[0] > 0) {
            block_until(curr, os_tick_count + frame[0]);
        }
        os_request_switch(pick(curr));
        break;
    case SVC_WAIT_PERIOD:
        next_period(curr);
        os_request_switch(pick(curr));
        break;
    default:
        frame[0] = (uint32_t)-1;
        break;
    }
}
