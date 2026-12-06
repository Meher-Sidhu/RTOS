#include "os.h"

#include <stddef.h>
#include <string.h>
#include "os_internal.h"
#include "port.h"
#include "sched.h"

/* SMP model
 *
 * Both cores schedule from one global ready set under one kernel lock
 * (port_lock). Each core has its own SysTick, idle task and current task;
 * core 0's tick also advances time and wakes sleepers.
 *
 * Any core can choose the next task for any core: choosing marks the task
 * RUNNING (reserving it) and sets os_next_tcb[core]; that core then switches
 * to it in PendSV, pended locally or by an inter-core interrupt (port_ipi).
 * When the ready set gains work, the core running the weaker task is
 * preempted first, so new work lands on an idle core instead of displacing
 * a running task.
 *
 * A task stays on_cpu from the moment PendSV loads it until PendSV has saved
 * it again, so a task switched out (or blocked) on one core can't be resumed
 * on the other from a half-saved context. A core that wanted such a task
 * sets kick_wanted, and the core saving it interrupts it once it is free.
 */

tcb_t *volatile os_curr_tcb[RTOS_NUM_CORES] KERNEL_DATA;
tcb_t *volatile os_next_tcb[RTOS_NUM_CORES] KERNEL_DATA;
uint32_t os_ready_seq KERNEL_DATA;

/* Read without a system call by os_ticks(), os_tick_to_us() and the sync
 * wrappers, so unprivileged tasks can use them. */
volatile bool os_started KERNEL_PUBLIC;
static volatile uint32_t os_tick_count KERNEL_PUBLIC;
static uint32_t os_start_us KERNEL_PUBLIC;

static os_trace_t trace KERNEL_DATA;
static tcb_t *sleep_head KERNEL_DATA;
static uint32_t cycle_bias KERNEL_DATA;
/* Set when a core switched a task in after more than half of its current
 * tick had gone, so the next tick doesn't take its slice away after only a
 * fraction of it. Slices then last 0.5-1.5 ticks, 1 on average. */
static bool slice_fresh[RTOS_NUM_CORES] KERNEL_DATA;
#if RTOS_NUM_CORES > 1
static volatile bool kick_wanted[RTOS_NUM_CORES] KERNEL_DATA;
#endif

/* The kernel block is NOLOAD and outside .bss, so crt0 does not clear it. */
static void __attribute__((constructor)) kernel_block_zero(void)
{
    memset(__rtos_kernel_start, 0, (size_t)(__rtos_kernel_end - __rtos_kernel_start));
}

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

static tcb_t *pick(int core, tcb_t *curr)
{
#ifdef RTOS_TRACE
    uint32_t mark = port_cycle_mark();
    tcb_t *next = sched_pick_next(curr, core);
    stat_add(&trace.pick, cycles_since(mark));
#else
    tcb_t *next = sched_pick_next(curr, core);
#endif
#if RTOS_NUM_CORES > 1
    /* Something better is still being switched out on the other core. */
    if (sched_preempt_needed(next, core)) {
        kick_wanted[core] = true;
    }
#endif
    return next;
}

#ifdef RTOS_TRACE
/* An inversion: a READY task this core could run outranks the one it chose.
 * Tasks running on the other core are not counted. */
static void check_inversions(int core, tcb_t *next)
{
    int max_prio = -1;
    uint32_t min_deadline = TASK_NO_DEADLINE;

    for (int i = 0; i < RTOS_MAX_TASKS; i++) {
        tcb_t *t = task_table_get(i);
        if (task_is_idle(t) || (t != next && !sched_wants(t, core))) {
            continue;
        }
        if (task_prio(t) > max_prio) {
            max_prio = task_prio(t);
        }
        if (deadline_before(task_deadline(t), min_deadline)) {
            min_deadline = task_deadline(t);
        }
    }
    if (task_is_idle(next) || max_prio < 0) {
        return;
    }
    if (task_prio(next) < max_prio) {
        trace.prio_inversions++;
    }
    if (deadline_before(min_deadline, task_deadline(next))) {
        trace.deadline_inversions++;
    }
}
#endif

void os_init(void)
{
    for (int c = 0; c < RTOS_NUM_CORES; c++) {
        os_curr_tcb[c] = NULL;
        os_next_tcb[c] = NULL;
        slice_fresh[c] = false;
#if RTOS_NUM_CORES > 1
        kick_wanted[c] = false;
#endif
    }
    os_started = false;
    os_tick_count = 0;
    os_ready_seq = 0;
    sleep_head = NULL;
    os_trace_reset();
    sched_init();
    task_table_init();
}

void os_start(void)
{
    os_start_us = port_time_us();
    os_started = true;
    port_start();
}

uint32_t os_ticks(void)
{
    return os_tick_count;
}

uint32_t os_tick_to_us(uint32_t tick)
{
    return os_start_us + tick * (1000000u / RTOS_TICK_HZ);
}

uint32_t os_time_us(void)
{
    if (!port_unprivileged()) {
        return port_time_us();
    }
    register uint32_t r0 __asm("r0");
    __asm volatile ("svc #16" : "=r"(r0) : : "memory");
    return r0;
}

int os_core(void)
{
    return port_core_id();
}

uint32_t os_critical_enter(void)
{
    if (port_unprivileged()) {
        /* CPSID would be ignored: fault rather than run unprotected. */
        port_unprivileged_trap();
    }
#if RTOS_NUM_CORES > 1
    return port_spin_lock(PORT_CRITICAL_SPINLOCK);
#else
    return save_and_disable_interrupts();
#endif
}

void os_critical_exit(uint32_t saved)
{
#if RTOS_NUM_CORES > 1
    port_spin_unlock(PORT_CRITICAL_SPINLOCK, saved);
#else
    restore_interrupts(saved);
#endif
}

const os_trace_t *os_trace_get(void)
{
    return &trace;
}

int os_trace_fill(os_trace_t *out)
{
    if (out == NULL) {
        return -1;
    }
    *out = trace;
    return 0;
}

int os_trace_copy(os_trace_t *out)
{
    if (!port_unprivileged()) {
        return os_trace_fill(out);
    }
    register uint32_t r0 __asm("r0") = (uint32_t)out;
    __asm volatile ("svc #11" : "+r"(r0) : : "memory");
    return (int)r0;
}

void os_trace_reset(void)
{
    memset(&trace, 0, sizeof trace);
}

/* In a handler the core can't change under us. In a task, the stack pointer
 * says which task is running without reading the core (the task may migrate
 * between that read and the next) or masking interrupts (an unprivileged
 * task can't). */
tcb_t *os_current(void)
{
    if (port_in_handler()) {
        return os_curr_tcb[port_core_id()];
    }
    return task_from_sp(port_sp());
}

/* Make `next` the task `core` runs, on behalf of the calling core `me`.
 * Returns true if that differs from the task `core` is running now. */
static bool switch_core(int me, int core, tcb_t *next)
{
    tcb_t *curr = os_curr_tcb[core];
    tcb_t *chosen = os_next_tcb[core];

    if (next == chosen) {
        return next != curr;
    }
    if (chosen != NULL && chosen->state == TASK_RUNNING && !task_is_idle(chosen)) {
        task_make_ready(chosen);
    } else if (chosen != NULL && chosen->state == TASK_RUNNING) {
        chosen->state = TASK_READY;
    }
    sched_remove(next);
    next->state = TASK_RUNNING;
    os_next_tcb[core] = next;
    if (next == curr) {
        return false;
    }
    trace.switches++;
    if (core == me) {
        port_pend_switch();
    } else {
        trace.ipis++;
        port_ipi(core);
    }
    return true;
}

/* Re-run the policy for `core`. Its current task is os_next_tcb[core]. */
static bool repick(int me, int core)
{
    return switch_core(me, core, pick(core, os_next_tcb[core]));
}

#if RTOS_NUM_CORES > 1
static bool vacant(const tcb_t *t)
{
    return task_is_idle(t) || t->state != TASK_RUNNING;
}

/* True if core a runs a weaker task than core b (idle or blocked is weakest). */
static bool runs_weaker(int a, int b)
{
    tcb_t *ta = os_next_tcb[a];
    tcb_t *tb = os_next_tcb[b];

    if (ta == NULL || vacant(tb)) {
        return false;
    }
    return vacant(ta) || sched_better(tb, ta);
}

static void preempt_if_needed(int me, int core)
{
    tcb_t *running = os_next_tcb[core];
    if (running != NULL && sched_preempt_needed(running, core)) {
        repick(me, core);
    }
}
#endif

/* Re-run the policy after the ready set or this core's task changed.
 * repick_self: this core's task blocked, yielded or used up its slice, so
 * choose again even if nothing strictly better is waiting. mid_tick: called
 * outside the tick, so a task switched in late in the tick keeps the CPU
 * through the next one. */
static void reschedule(int me, bool repick_self, bool mid_tick)
{
#if RTOS_NUM_CORES > 1
    int other = me ^ 1;
    bool other_first = runs_weaker(other, me);
    if (other_first) {
        preempt_if_needed(me, other);
    }
#endif
    if (repick_self || sched_preempt_needed(os_next_tcb[me], me)) {
        bool switched = repick(me, me);
        if (mid_tick) {
            slice_fresh[me] = switched && port_tick_past_half();
        }
    }
#if RTOS_NUM_CORES > 1
    if (!other_first) {
        preempt_if_needed(me, other);
    }
#endif
}

tcb_t *os_switch_context(uint32_t *saved_sp)
{
    int core = port_core_id();
    uint32_t saved = port_lock();
    tcb_t *prev = os_curr_tcb[core];
    tcb_t *next = os_next_tcb[core];

    if (prev != NULL) {
        prev->sp = saved_sp;
        prev->on_cpu = false;
    }
    if (next->core != core && next->core >= 0) {
        trace.migrations++;
    }
    next->on_cpu = true;
    next->core = (int8_t)core;
    os_curr_tcb[core] = next;
    port_mpu_switch(next);
#if RTOS_NUM_CORES > 1
    /* prev may be what another core was waiting for. */
    for (int c = 0; c < RTOS_NUM_CORES; c++) {
        if (c != core && kick_wanted[c]) {
            kick_wanted[c] = false;
            trace.ipis++;
            port_ipi(c);
        }
    }
#endif
    port_unlock(saved);
    return next;
}

/* Stop t for good: its context is never restored and its slot is not
 * reused, so task_info() keeps reporting the fault. Mutexes it owned pass to
 * their next waiters. Kernel lock held; the caller reschedules. */
static void fault_task(tcb_t *t, uint32_t pc)
{
    t->state = TASK_FAULTED;
    t->fault_pc = pc;
    sched_remove(t);
    sync_task_gone(t);
    task_set_generation++;
    trace.task_faults++;
}

/* Fault the running task if its stack canaries were overwritten. pc: where
 * it was found, 0 if unknown. Returns true if it faulted. */
static bool check_stack(tcb_t *t, uint32_t pc)
{
    if (t == NULL || task_is_idle(t) || t->state != TASK_RUNNING || task_stack_ok(t)) {
        return false;
    }
    fault_task(t, pc);
    return true;
}

#define EXC_RETURN_THREAD_PSP 0xfffffffdu

__attribute__((weak)) void os_fatal_hook(const uint32_t *frame, uint32_t exc_return)
{
    (void)frame;
    (void)exc_return;
}

/* A fault the kernel cannot pin on one task: stop this core. */
static void __attribute__((noreturn)) os_fatal_fault(uint32_t *frame, uint32_t exc_return)
{
    __asm volatile ("cpsid i" ::: "memory");
    os_fatal_hook(frame, exc_return);
    os_fatal_halt(frame);
}

/* HardFault (port/rp2040/hardfault.S). A fault in an unprivileged task's own
 * code is contained: the task is stopped and the core switches away from it
 * (PendSV runs as soon as this handler returns). Such a task holds no
 * hardware lock and cannot mask interrupts, so nothing is left half done. Any
 * other fault (in a handler, the kernel, a privileged task, or an idle task)
 * may have left kernel state, PRIMASK or a spinlock behind, so it is fatal. */
void os_fault(uint32_t *frame, uint32_t exc_return)
{
    int me = port_core_id();
    tcb_t *t = os_curr_tcb[me];
    if (exc_return != EXC_RETURN_THREAD_PSP || t == NULL || task_is_idle(t) || !task_is_unprivileged(t) ||
        t->state != TASK_RUNNING) {
        os_fatal_fault(frame, exc_return);
    }
    uint32_t saved = port_lock();
    fault_task(t, frame[6]);
    reschedule(me, true, false);
    port_unlock(saved);
}

void os_sleep_insert(tcb_t *t, uint32_t wake_tick)
{
#ifdef RTOS_TRACE
    uint32_t mark = port_cycle_mark();
#endif
    tcb_t **link = &sleep_head;

    t->wake_tick = wake_tick;

    while (*link != NULL && (int32_t)((*link)->wake_tick - t->wake_tick) <= 0) {
        link = &(*link)->sleep_next;
    }
    t->sleep_next = *link;
    *link = t;
#ifdef RTOS_TRACE
    stat_add(&trace.sleep_insert, cycles_since(mark));
#endif
}

/* Take t off the sleep list if it is on it. */
void os_sleep_remove(tcb_t *t)
{
    for (tcb_t **link = &sleep_head; *link != NULL; link = &(*link)->sleep_next) {
        if (*link == t) {
            *link = t->sleep_next;
            t->sleep_next = NULL;
            return;
        }
    }
}

static void block_until(tcb_t *t, uint32_t tick)
{
    t->state = TASK_BLOCKED;
    sched_remove(t);
    os_sleep_insert(t, tick);
}

static void wake_due(uint32_t now)
{
    while (sleep_head != NULL && (int32_t)(now - sleep_head->wake_tick) >= 0) {
        tcb_t *t = sleep_head;
        sleep_head = t->sleep_next;
        t->sleep_next = NULL;
        if (t->wait_q != NULL) {
            sync_timeout(t);
        } else {
            task_make_ready(t);
        }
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
    t->abs_deadline = deadline_at(t->next_release, t->rel_deadline);
    if ((int32_t)(t->next_release - now) > 0) {
        block_until(t, t->next_release);
    }
}

void os_tick(void)
{
    uint32_t mark = port_cycle_mark();
    int me = port_core_id();
    uint32_t saved = port_lock();
    uint32_t now = os_tick_count;

    if (me == 0) {
        now = ++os_tick_count;
        if (now == 1) {
            os_start_us = port_time_us() - 1000000u / RTOS_TICK_HZ;
        }
        if (os_curr_tcb[me] != NULL) {
            wake_due(now);
        }
    }
    if (os_curr_tcb[me] == NULL) {
        port_unlock(saved);
        return;
    }
    check_stack(os_curr_tcb[me], 0);
    tcb_t *curr = os_next_tcb[me];
    /* Switched in mid-tick: let it keep the CPU for one full tick. */
    bool keep = slice_fresh[me] && curr->state == TASK_RUNNING && !sched_preempt_needed(curr, me);
    reschedule(me, !keep, false);
    slice_fresh[me] = false;
    /* Another core may have chosen a task for this one; switch now rather
     * than when its interrupt arrives. */
    if (os_next_tcb[me] != os_curr_tcb[me]) {
        port_pend_switch();
    }
#ifdef RTOS_TRACE
    stat_add(&trace.tick, cycles_since(mark));
    trace.ticks++;
    check_inversions(me, os_next_tcb[me]);
#else
    (void)mark;
#endif
    port_unlock(saved);
    if (me == 0) {
        os_tick_hook(now);
    }
}

void os_ipi(void)
{
    int me = port_core_id();
    uint32_t saved = port_lock();

    if (os_curr_tcb[me] != NULL) {
        if (os_next_tcb[me] != os_curr_tcb[me]) {
            /* The other core chose a task for this one. */
            port_pend_switch();
            slice_fresh[me] = port_tick_past_half();
        }
        reschedule(me, false, true);
    }
    port_unlock(saved);
}

void os_svc_dispatch(uint32_t *frame)
{
    uint8_t svc_number = ((uint8_t *)frame[6])[-2];
    int me = port_core_id();
    uint32_t saved = port_lock();
    tcb_t *curr = os_curr_tcb[me];

    if (svc_number != SVC_START && check_stack(curr, frame[6])) {
        reschedule(me, true, true);
        port_unlock(saved);
        return;
    }

    switch (svc_number) {
    case SVC_START:
        if (me == 0) {
            /* Cost of reading the cycle counter, now that SysTick runs. */
            uint32_t a = port_cycle_mark();
            cycle_bias = port_cycle_delta(a, port_cycle_mark());
        }
        os_curr_tcb[me] = NULL;
        os_next_tcb[me] = NULL;
        switch_core(me, me, pick(me, NULL));
        break;
    case SVC_YIELD:
        reschedule(me, true, true);
        break;
    case SVC_EXIT:
        task_exit_internal(curr);
        reschedule(me, true, true);
        break;
    case SVC_CREATE: {
        /* Copy attr first: the caller (or a task on the other core) could
         * change it while the kernel is reading it. */
        const task_attr_t *user_attr = (const task_attr_t *)frame[2];
        task_attr_t attr;
        if (user_attr == NULL || !port_user_readable(curr, user_attr, sizeof attr)) {
            frame[0] = (uint32_t)-1;
            break;
        }
        attr = *user_attr;
        frame[0] = (uint32_t)task_create_internal((task_entry_t)frame[0], (void *)frame[1], &attr, curr);
        /* A new task that outranks a running one starts now, not at the
         * next tick: on the core running the weaker task. */
        reschedule(me, false, true);
        break;
    }
    case SVC_SLEEP: {
        /* Wake times are compared as signed tick differences. */
        uint32_t ticks = frame[0] > (uint32_t)INT32_MAX ? (uint32_t)INT32_MAX : frame[0];
        if (ticks > 0) {
            block_until(curr, os_tick_count + ticks);
        }
        reschedule(me, true, true);
        break;
    }
    case SVC_WAIT_PERIOD:
        next_period(curr);
        reschedule(me, true, true);
        break;
    case SVC_TASK_INFO:
        /* The kernel writes the copy, so it must land where the caller could
         * have written it. */
        frame[0] = port_user_writable(curr, (void *)frame[1], sizeof(task_info_t))
                       ? (uint32_t)task_info_fill((int)frame[0], (task_info_t *)frame[1])
                       : (uint32_t)-1;
        break;
    case SVC_TRACE_COPY:
        frame[0] = port_user_writable(curr, (void *)frame[0], sizeof(os_trace_t))
                       ? (uint32_t)os_trace_fill((os_trace_t *)frame[0])
                       : (uint32_t)-1;
        break;
    case SVC_MUTEX_LOCK:
    case SVC_MUTEX_UNLOCK:
    case SVC_SEM_TAKE:
    case SVC_SEM_GIVE:
    case SVC_QUEUE_SEND:
    case SVC_QUEUE_RECV:
        /* Blocked: choose again. Otherwise a woken waiter or a dropped
         * inherited rank may now call for a preemption. */
        reschedule(me, sync_svc(svc_number, frame, curr), true);
        break;
    case SVC_TIME_US:
        frame[0] = port_time_us();
        break;
    case SVC_STDOUT_WRITE:
    case SVC_STDOUT_READ:
        reschedule(me, io_svc(svc_number, frame, curr), true);
        break;
    default:
        frame[0] = (uint32_t)-1;
        break;
    }
    port_unlock(saved);
}
