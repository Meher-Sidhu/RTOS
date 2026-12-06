#ifndef OS_INTERNAL_H
#define OS_INTERNAL_H

#include <stdbool.h>
#include "sched.h"
#include "task.h"
#include "task_api.h"
#include "os.h"

enum {
    SVC_START       = 0,
    SVC_YIELD       = 1,
    SVC_EXIT        = 2,
    SVC_CREATE      = 3,
    SVC_SLEEP       = 4,
    SVC_WAIT_PERIOD = 5,
    SVC_MUTEX_LOCK  = 6,
    SVC_MUTEX_UNLOCK = 7,
    SVC_SEM_TAKE    = 8,
    SVC_SEM_GIVE    = 9,
    SVC_TASK_INFO   = 10,
    SVC_TRACE_COPY  = 11,
    SVC_QUEUE_SEND  = 12,
    SVC_QUEUE_RECV  = 13,
    SVC_STDOUT_WRITE = 14,
    SVC_STDOUT_READ = 15,
    SVC_TIME_US     = 16,
};

_Static_assert(RTOS_MAX_TASKS > RTOS_NUM_CORES, "need a task slot beyond the idle tasks");

/* Kernel memory: one block at the start of RAM (port/rp2040/ld), zeroed
 * before main(), that the MPU can make privileged-only. Every kernel global
 * goes in one of these sections and must be zero-initialised: the sections
 * are NOLOAD, so an initialiser would be lost.
 *   KERNEL_DATA    privileged only
 *   KERNEL_PUBLIC  unprivileged tasks may read it (256 bytes in all)
 *   KERNEL_STACKS  task stacks */
#define KERNEL_DATA    __attribute__((section(".rtos_kernel.data")))
#define KERNEL_PUBLIC  __attribute__((section(".rtos_kernel.public")))
#define KERNEL_STACKS  __attribute__((section(".rtos_kernel.stacks")))

extern char __rtos_kernel_start[], __rtos_kernel_end[];
extern char __rtos_kernel_public_start[], __rtos_kernel_public_end[];

/* Each stack can be its own MPU region: a power of two, at least 256 bytes,
 * aligned to its size. */
#define RTOS_STACK_BYTES (RTOS_STACK_WORDS * 4u)
_Static_assert(RTOS_STACK_BYTES >= 256 && (RTOS_STACK_BYTES & (RTOS_STACK_BYTES - 1)) == 0,
               "RTOS_STACK_WORDS * 4 must be a power of two of at least 256 bytes");

#define CORE_MASK_ALL ((1u << RTOS_NUM_CORES) - 1u)

/* Per core: the task whose context is loaded, and the one the scheduler
 * chose for it. They differ only while a switch is pending in PendSV. */
extern tcb_t *volatile os_curr_tcb[RTOS_NUM_CORES];
extern tcb_t *volatile os_next_tcb[RTOS_NUM_CORES];
extern volatile bool os_started;
extern volatile uint32_t task_set_generation;
extern uint32_t os_ready_seq;

void   os_tick(void);
void   os_svc_dispatch(uint32_t *frame);
void   os_ipi(void);
tcb_t *os_switch_context(uint32_t *saved_sp);
tcb_t *os_current(void);
void   os_fault(uint32_t *frame, uint32_t exc_return);
/* port/rp2040/hardfault.S: spins forever with r0 = frame. */
void   os_fatal_halt(uint32_t *frame) __attribute__((noreturn));

extern tcb_t task_table[RTOS_MAX_TASKS];

static inline tcb_t *task_table_get(int id)
{
    return (id < 0 || id >= RTOS_MAX_TASKS) ? NULL : &task_table[id];
}

/* Slots 0..RTOS_NUM_CORES-1 hold the idle tasks, one pinned to each core. */
static inline tcb_t *task_idle(int core)
{
    return &task_table[core];
}

static inline bool task_is_idle(const tcb_t *t)
{
    return t->id < RTOS_NUM_CORES;
}

static inline bool task_allowed_on(const tcb_t *t, int core)
{
#if RTOS_NUM_CORES > 1
    return (t->affinity >> core) & 1u;
#else
    (void)t;
    (void)core;
    return true;
#endif
}

/* Every transition into READY goes through here, kernel lock held. */
static inline void task_make_ready(tcb_t *t)
{
    t->state = TASK_READY;
    t->ready_seq = os_ready_seq++;
    sched_add(t);
}

/* True if a became READY before b. */
static inline bool ready_before(const tcb_t *a, const tcb_t *b)
{
    return (int32_t)(a->ready_seq - b->ready_seq) < 0;
}

/* READY, allowed on `core`, and free to start there now. With one core a
 * READY task is never still on_cpu when the scheduler runs: PendSV saves it
 * before the kernel can be entered again. */
static inline bool sched_can_take(const tcb_t *t, int core)
{
#if RTOS_NUM_CORES > 1
    return t->state == TASK_READY && !t->on_cpu && task_allowed_on(t, core);
#else
    (void)core;
    return t->state == TASK_READY;
#endif
}

/* READY and allowed on `core`, possibly still being switched out elsewhere. */
static inline bool sched_wants(const tcb_t *t, int core)
{
    return t->state == TASK_READY && task_allowed_on(t, core);
}

/* True if deadline a is strictly earlier than b. Wrap-safe for deadlines less
 * than 2^31 ticks apart; TASK_NO_DEADLINE always sorts last. */
static inline bool deadline_before(uint32_t a, uint32_t b)
{
    if (a == TASK_NO_DEADLINE) {
        return false;
    }
    if (b == TASK_NO_DEADLINE) {
        return true;
    }
    return (int32_t)(a - b) < 0;
}

/* Absolute deadline for a job released at `release`, never colliding with
 * the TASK_NO_DEADLINE marker. */
static inline uint32_t deadline_at(uint32_t release, uint32_t rel_deadline)
{
    uint32_t d = release + rel_deadline;
    return d == TASK_NO_DEADLINE ? d - 1 : d;
}

/* Rank a task runs with: its own, or its donor's if better (priority
 * inheritance). The donor chain is acyclic: a mutex wait that would close a
 * cycle is refused. */
static inline int task_prio(const tcb_t *t)
{
    int p = t->priority;
    for (const tcb_t *d = t->donor; d != NULL; d = d->donor) {
        if (d->priority > p) {
            p = d->priority;
        }
    }
    return p;
}

static inline uint32_t task_deadline(const tcb_t *t)
{
    uint32_t dl = t->abs_deadline;
    for (const tcb_t *d = t->donor; d != NULL; d = d->donor) {
        if (deadline_before(d->abs_deadline, dl)) {
            dl = d->abs_deadline;
        }
    }
    return dl;
}

static inline bool task_stack_ok(const tcb_t *t)
{
    for (int i = 0; i < RTOS_STACK_GUARD_WORDS; i++) {
        if (t->stack[i] != RTOS_STACK_CANARY) {
            return false;
        }
    }
    return true;
}

/* CONTROL value a task runs with: SPSEL (process stack), plus nPRIV. */
#define CONTROL_PRIVILEGED    0x2u
#define CONTROL_UNPRIVILEGED  0x3u

static inline bool task_is_unprivileged(const tcb_t *t)
{
    return (t->control & 1u) != 0;
}

void   task_table_init(void);
/* creator: the task asking, or NULL before os_start(). attr must already be
 * in kernel hands (a copy, for an unprivileged creator); its name is copied
 * here, and refused (-1) if an unprivileged creator could not read it. */
int    task_create_internal(task_entry_t entry, void *arg, const task_attr_t *attr, const tcb_t *creator);
void   task_exit_internal(tcb_t *t);
/* Task whose stack holds sp, or NULL (not on a task stack). */
tcb_t *task_from_sp(uint32_t sp);
/* task_info() and os_trace_copy() without the system call. */
int    task_info_fill(int id, task_info_t *out);
int    os_trace_fill(os_trace_t *out);

/* Sleep list (os.c), kernel lock held. */
void   os_sleep_insert(tcb_t *t, uint32_t wake_tick);
void   os_sleep_remove(tcb_t *t);

/* Wait queues (sync.c), kernel lock held. Tasks wait in arrival order;
 * sync_waitq_best() picks the best under the scheduler (ties: first in). */
typedef struct sync_waitq {
    tcb_t *head;
    tcb_t *tail;
} sync_waitq_t;

tcb_t *sync_waitq_best(const sync_waitq_t *q);
/* Block t on q (and the sleep list, unless OS_WAIT_FOREVER). frame: its SVC
 * frame, whose r0 slot gets the result; buf: kept in t->wait_buf. */
void   sync_wait_block(tcb_t *t, sync_waitq_t *q, uint32_t timeout, uint32_t *frame, void *buf);
/* End t's wait with result in r0 and make it READY. */
void   sync_wait_wake(tcb_t *t, int result);

/* Mutexes and semaphores (sync.c), kernel lock held. */
/* Runs a sync SVC for curr; true if curr blocked. */
bool   sync_svc(int svc, uint32_t *frame, tcb_t *curr);
/* Kernel stdout (io.c), kernel lock held. Runs a stdout SVC for curr; true
 * if curr blocked. */
bool   io_svc(int svc, uint32_t *frame, tcb_t *curr);

/* t's wait timed out: it has already left the sleep list. */
void   sync_timeout(tcb_t *t);
/* t exited or faulted: pass on the mutexes it owns. */
void   sync_task_gone(tcb_t *t);

#endif
