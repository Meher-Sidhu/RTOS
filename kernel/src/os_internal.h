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

// Kernel sections are NOLOAD: globals here must be zero-initialised
#define KERNEL_DATA    __attribute__((section(".rtos_kernel.data")))
#define KERNEL_PUBLIC  __attribute__((section(".rtos_kernel.public")))   // readable by unprivileged tasks
#define KERNEL_STACKS  __attribute__((section(".rtos_kernel.stacks")))

extern char __rtos_kernel_start[], __rtos_kernel_end[];
extern char __rtos_kernel_public_start[], __rtos_kernel_public_end[];

// Each stack is its own MPU region
#define RTOS_STACK_BYTES (RTOS_STACK_WORDS * 4u)
_Static_assert(RTOS_STACK_BYTES >= 256 && (RTOS_STACK_BYTES & (RTOS_STACK_BYTES - 1)) == 0,
               "RTOS_STACK_WORDS * 4 must be a power of two of at least 256 bytes");

#define CORE_MASK_ALL ((1u << RTOS_NUM_CORES) - 1u)

// Differ only while a PendSV switch is pending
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
void   os_fatal_halt(uint32_t *frame) __attribute__((noreturn));

extern tcb_t task_table[RTOS_MAX_TASKS];

static inline tcb_t *task_table_get(int id)
{
    return (id < 0 || id >= RTOS_MAX_TASKS) ? NULL : &task_table[id];
}

// Slots 0..RTOS_NUM_CORES-1 are the per-core idle tasks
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

// Every transition into READY goes through here
static inline void task_make_ready(tcb_t *t)
{
    t->state = TASK_READY;
    t->ready_seq = os_ready_seq++;
    sched_add(t);
}

static inline bool ready_before(const tcb_t *a, const tcb_t *b)
{
    return (int32_t)(a->ready_seq - b->ready_seq) < 0;
}

// With one core a READY task is never still on_cpu here
static inline bool sched_can_take(const tcb_t *t, int core)
{
#if RTOS_NUM_CORES > 1
    return t->state == TASK_READY && !t->on_cpu && task_allowed_on(t, core);
#else
    (void)core;
    return t->state == TASK_READY;
#endif
}

// May still be switching out on another core
static inline bool sched_wants(const tcb_t *t, int core)
{
    return t->state == TASK_READY && task_allowed_on(t, core);
}

// Wrap-safe; TASK_NO_DEADLINE sorts last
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

// Never returns TASK_NO_DEADLINE
static inline uint32_t deadline_at(uint32_t release, uint32_t rel_deadline)
{
    uint32_t d = release + rel_deadline;
    return d == TASK_NO_DEADLINE ? d - 1 : d;
}

// Effective rank including inherited donors (chain is acyclic)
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

// CONTROL: SPSEL, plus nPRIV when unprivileged
#define CONTROL_PRIVILEGED    0x2u
#define CONTROL_UNPRIVILEGED  0x3u

static inline bool task_is_unprivileged(const tcb_t *t)
{
    return (t->control & 1u) != 0;
}

void   task_table_init(void);
// creator is NULL before os_start(); attr must already be a kernel copy
int    task_create_internal(task_entry_t entry, void *arg, const task_attr_t *attr, const tcb_t *creator);
void   task_exit_internal(tcb_t *t);
tcb_t *task_from_sp(uint32_t sp);
int    task_info_fill(int id, task_info_t *out);
int    os_trace_fill(os_trace_t *out);

// The functions below require the kernel lock
void   os_sleep_insert(tcb_t *t, uint32_t wake_tick);
void   os_sleep_remove(tcb_t *t);

typedef struct sync_waitq {
    tcb_t *head;
    tcb_t *tail;
} sync_waitq_t;

tcb_t *sync_waitq_best(const sync_waitq_t *q);
// Result is written to frame r0 on wake
void   sync_wait_block(tcb_t *t, sync_waitq_t *q, uint32_t timeout, uint32_t *frame, void *buf);
void   sync_wait_wake(tcb_t *t, int result);

// Return true if curr blocked
bool   sync_svc(int svc, uint32_t *frame, tcb_t *curr);
bool   io_svc(int svc, uint32_t *frame, tcb_t *curr);

void   sync_timeout(tcb_t *t);
// Hands off mutexes held by an exited or faulted task
void   sync_task_gone(tcb_t *t);

#endif
