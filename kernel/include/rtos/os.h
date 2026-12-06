#ifndef OS_H
#define OS_H

#include <stdint.h>

typedef struct {
    uint32_t n;
    uint32_t min;
    uint32_t max;
    uint64_t sum;
} os_stat_t;

typedef struct {
    os_stat_t pick;
    os_stat_t tick;
    os_stat_t sleep_insert;
    uint32_t ticks;
    uint32_t switches;
    uint32_t migrations;
    uint32_t ipis;
    uint32_t prio_inversions;
    uint32_t deadline_inversions;
    uint32_t task_faults;      /* tasks stopped by a contained fault or overwritten canaries */
} os_trace_t;

void os_init(void);
void os_start(void) __attribute__((noreturn));

uint32_t os_ticks(void);
uint32_t os_tick_to_us(uint32_t tick);
/* Microseconds from the hardware timer (wraps every ~71 minutes). Read
 * directly by privileged code; a system call from unprivileged tasks, which
 * cannot reach the timer. */
uint32_t os_time_us(void);

void os_tick_hook(uint32_t tick);

/* Called on a fault the kernel cannot contain to one unprivileged task (in a
 * handler, the kernel, a privileged or idle task), with interrupts off,
 * before the core halts. frame: the stacked r0-r3, r12, lr, pc, xpsr. Weak:
 * an application may log it over a raw UART or reset through the watchdog.
 * Must not block, take locks or call the kernel. */
void os_fatal_hook(const uint32_t *frame, uint32_t exc_return);

/* Core the caller is running on. A task can migrate right after this returns
 * unless it is pinned with an affinity of one core. */
int os_core(void);

/* Short critical section shared by both cores: interrupts off on this core
 * and a hardware spinlock against the other one. Not nestable; keep it to a
 * few hundred cycles and never block or call into the kernel inside it.
 * Privileged code only: an unprivileged task cannot mask interrupts, so the
 * call faults it instead of returning without protection. Unprivileged tasks
 * use os_mutex_t. */
uint32_t os_critical_enter(void);
void os_critical_exit(uint32_t saved);

/* Privileged code only (the counters live in kernel memory). */
const os_trace_t *os_trace_get(void);
/* Copy of the counters, safe for unprivileged tasks. 0, or -1 for NULL. */
int os_trace_copy(os_trace_t *out);
void os_trace_reset(void);

#endif
