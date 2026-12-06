#include "sync.h"

#include <stddef.h>
#include <string.h>
#include "os.h"
#include "os_internal.h"
#include "port.h"
#include "sched.h"

/* Mutexes, counting semaphores and message queues.
 *
 * The objects live in pools in kernel memory. A task names one through the
 * descriptor it declared (sync.h): a handle, 0 until first use, when the
 * kernel binds a free slot and writes the handle back. A handle is the
 * object kind in its top byte and the slot index + 1 below; a forged or
 * stale one is refused with OS_EINVAL. So the owner, wait-queue and storage
 * pointers the kernel follows are never in memory a task can write.
 *
 * Every operation is a system call and runs with the kernel lock held, so the
 * same code serves one or two cores. A blocked task sits on the object's wait
 * queue and, with a finite timeout, on the sleep list as well; whichever
 * comes first (release or timeout) takes it off the other. Its result is
 * written into the r0 slot of the SVC frame it blocked in, which stays on its
 * stack until it runs again. Memory the kernel reads or writes on a task's
 * behalf (descriptors, messages) is checked against what the task could
 * access itself (port_user_readable/writable).
 *
 * Priority inheritance: an owner's donor is the best task waiting on any of
 * its mutexes. Schedulers rank tasks with task_prio()/task_deadline(), which
 * follow the donor chain, so the boost is transitive and works for every
 * policy. Whenever a donor can change, pi_update() walks up the chain of
 * owners and requeues any READY one at its new rank. Wait queues are kept in
 * arrival order and scanned for the best waiter on release, so a waiter's
 * rank changing while it waits needs no reordering. */

typedef struct sync_waitq {
    tcb_t *head;
    tcb_t *tail;
} sync_waitq_t;

typedef struct sync_mutex {
    uint32_t handle;           /* 0: slot free */
    tcb_t *owner;
    struct sync_mutex *next_held;
    sync_waitq_t waiters;
} sync_mutex_t;

typedef struct {
    uint32_t handle;
    uint32_t count;
    uint32_t max;
    sync_waitq_t waiters;
} sync_sem_t;

typedef struct {
    uint32_t handle;
    uint8_t *buf;              /* depth * msg_size bytes of the arena */
    uint16_t msg_size;
    uint16_t depth;
    uint16_t head;             /* oldest message */
    uint16_t count;
    sync_waitq_t senders;      /* blocked on a full queue */
    sync_waitq_t receivers;    /* blocked on an empty queue */
} sync_queue_t;

#define TAG_MUTEX 0x4du /* 'M' */
#define TAG_SEM   0x53u /* 'S' */
#define TAG_QUEUE 0x51u /* 'Q' */

static sync_mutex_t mutexes[RTOS_MAX_MUTEXES] KERNEL_DATA;
static sync_sem_t sems[RTOS_MAX_SEMS] KERNEL_DATA;
static sync_queue_t queues[RTOS_MAX_QUEUES] KERNEL_DATA;
static uint8_t queue_arena[RTOS_QUEUE_ARENA_BYTES] KERNEL_DATA __attribute__((aligned(4)));
static uint32_t queue_arena_used KERNEL_DATA;

static bool in_handler(void)
{
    uint32_t ipsr;
    __asm volatile ("mrs %0, ipsr" : "=r"(ipsr));
    return (ipsr & 0x3fu) != 0;
}

/* ---- Wait queues -------------------------------------------------------- */

static void waitq_append(sync_waitq_t *q, tcb_t *t)
{
    t->wait_q = q;
    t->wait_next = NULL;
    if (q->tail != NULL) {
        q->tail->wait_next = t;
    } else {
        q->head = t;
    }
    q->tail = t;
}

static void waitq_unlink(sync_waitq_t *q, tcb_t *t)
{
    tcb_t *prev = NULL;
    for (tcb_t *w = q->head; w != NULL; prev = w, w = w->wait_next) {
        if (w != t) {
            continue;
        }
        if (prev != NULL) {
            prev->wait_next = t->wait_next;
        } else {
            q->head = t->wait_next;
        }
        if (q->tail == t) {
            q->tail = prev;
        }
        break;
    }
    t->wait_next = NULL;
    t->wait_q = NULL;
}

/* Best waiter under the scheduler's ranking; the earliest arrival on ties. */
static tcb_t *waitq_best(const sync_waitq_t *q)
{
    tcb_t *best = q->head;
    if (best == NULL) {
        return NULL;
    }
    for (tcb_t *w = best->wait_next; w != NULL; w = w->wait_next) {
        if (sched_better(w, best)) {
            best = w;
        }
    }
    return best;
}

static void wait_block(tcb_t *t, sync_waitq_t *q, uint32_t timeout, uint32_t *frame, void *buf)
{
    t->state = TASK_BLOCKED;
    sched_remove(t);
    waitq_append(q, t);
    t->wait_frame = frame;
    t->wait_buf = buf;
    if (timeout != OS_WAIT_FOREVER) {
        /* Wake times are compared as signed tick differences. */
        uint32_t ticks = timeout > (uint32_t)INT32_MAX ? (uint32_t)INT32_MAX : timeout;
        os_sleep_insert(t, os_ticks() + ticks);
    }
}

/* End t's wait with `result` and make it READY. */
static void wait_wake(tcb_t *t, int result)
{
    waitq_unlink(t->wait_q, t);
    t->wait_mutex = NULL;
    t->wait_buf = NULL;
    os_sleep_remove(t);
    t->wait_frame[0] = (uint32_t)result;
    t->wait_frame = NULL;
    task_make_ready(t);
}

/* ---- Handles ------------------------------------------------------------ */

static uint32_t make_handle(uint32_t tag, int index)
{
    return tag << 24 | (uint32_t)(index + 1);
}

/* Slot index for handle h of kind tag, or -1. The slot must hold it. */
static int handle_index(uint32_t h, uint32_t tag, int slots)
{
    if (h >> 24 != tag) {
        return -1;
    }
    uint32_t i = (h & 0xffffffu) - 1u;
    return i < (uint32_t)slots ? (int)i : -1;
}

/* A descriptor the caller could write itself (the kernel may write the
 * handle back): its current handle, read once. */
static bool read_handle(const tcb_t *curr, void *desc, uint32_t size, uint32_t *handle)
{
    if (desc == NULL || !port_user_writable(curr, desc, size)) {
        return false;
    }
    *handle = *(volatile uint32_t *)desc;
    return true;
}

static sync_mutex_t *mutex_get(const tcb_t *curr, os_mutex_t *d, int *err)
{
    uint32_t h;
    *err = OS_EINVAL;
    if (!read_handle(curr, d, sizeof *d, &h)) {
        return NULL;
    }
    if (h == 0) {
        for (int i = 0; i < RTOS_MAX_MUTEXES; i++) {
            if (mutexes[i].handle == 0) {
                mutexes[i] = (sync_mutex_t){ .handle = make_handle(TAG_MUTEX, i) };
                d->handle = mutexes[i].handle;
                return &mutexes[i];
            }
        }
        *err = OS_ENOSPC;
        return NULL;
    }
    int i = handle_index(h, TAG_MUTEX, RTOS_MAX_MUTEXES);
    return i >= 0 && mutexes[i].handle == h ? &mutexes[i] : NULL;
}

static sync_sem_t *sem_get(const tcb_t *curr, os_sem_t *d, int *err)
{
    uint32_t h;
    *err = OS_EINVAL;
    if (!read_handle(curr, d, sizeof *d, &h)) {
        return NULL;
    }
    if (h == 0) {
        os_sem_t params = *d;
        if (params.max == 0 || params.initial > params.max) {
            return NULL;
        }
        for (int i = 0; i < RTOS_MAX_SEMS; i++) {
            if (sems[i].handle == 0) {
                sems[i] = (sync_sem_t){ .handle = make_handle(TAG_SEM, i),
                                        .count = params.initial, .max = params.max };
                d->handle = sems[i].handle;
                return &sems[i];
            }
        }
        *err = OS_ENOSPC;
        return NULL;
    }
    int i = handle_index(h, TAG_SEM, RTOS_MAX_SEMS);
    return i >= 0 && sems[i].handle == h ? &sems[i] : NULL;
}

static sync_queue_t *queue_get(const tcb_t *curr, os_queue_t *d, int *err)
{
    uint32_t h;
    *err = OS_EINVAL;
    if (!read_handle(curr, d, sizeof *d, &h)) {
        return NULL;
    }
    if (h == 0) {
        os_queue_t params = *d;
        if (params.msg_size == 0 || params.msg_size > RTOS_QUEUE_MAX_MSG || params.depth == 0) {
            return NULL;
        }
        uint32_t bytes = ((uint32_t)params.msg_size * params.depth + 3u) & ~3u;
        if (bytes > RTOS_QUEUE_ARENA_BYTES - queue_arena_used) {
            *err = OS_ENOSPC;
            return NULL;
        }
        for (int i = 0; i < RTOS_MAX_QUEUES; i++) {
            if (queues[i].handle == 0) {
                queues[i] = (sync_queue_t){ .handle = make_handle(TAG_QUEUE, i),
                                            .buf = &queue_arena[queue_arena_used],
                                            .msg_size = params.msg_size, .depth = params.depth };
                queue_arena_used += bytes;
                d->handle = queues[i].handle;
                return &queues[i];
            }
        }
        *err = OS_ENOSPC;
        return NULL;
    }
    int i = handle_index(h, TAG_QUEUE, RTOS_MAX_QUEUES);
    return i >= 0 && queues[i].handle == h ? &queues[i] : NULL;
}

/* ---- Priority inheritance ----------------------------------------------- */

static tcb_t *best_donor(const tcb_t *t)
{
    tcb_t *best = NULL;
    for (const sync_mutex_t *m = t->held; m != NULL; m = m->next_held) {
        tcb_t *w = waitq_best(&m->waiters);
        if (w != NULL && (best == NULL || sched_better(w, best))) {
            best = w;
        }
    }
    return best;
}

/* t's set of waiters (or a waiter's own rank) changed: recompute donors up
 * the chain of owners and requeue the READY ones at their new rank. */
static void pi_update(tcb_t *t)
{
    for (int n = 0; t != NULL && n < RTOS_MAX_TASKS; n++) {
        t->donor = best_donor(t);
        if (t->state == TASK_READY) {
            sched_remove(t);
            sched_add(t);
        }
        t = t->wait_mutex != NULL ? t->wait_mutex->owner : NULL;
    }
}

/* True if t waiting on m would close a cycle of owners. */
static bool would_deadlock(const sync_mutex_t *m, const tcb_t *t)
{
    const tcb_t *o = m->owner;
    for (int n = 0; o != NULL && n < RTOS_MAX_TASKS; n++) {
        if (o == t) {
            return true;
        }
        o = o->wait_mutex != NULL ? o->wait_mutex->owner : NULL;
    }
    return false;
}

/* ---- Mutex -------------------------------------------------------------- */

static void held_push(tcb_t *t, sync_mutex_t *m)
{
    m->owner = t;
    m->next_held = t->held;
    t->held = m;
}

static void held_remove(tcb_t *t, sync_mutex_t *m)
{
    for (sync_mutex_t **link = &t->held; *link != NULL; link = &(*link)->next_held) {
        if (*link == m) {
            *link = m->next_held;
            break;
        }
    }
    m->next_held = NULL;
    m->owner = NULL;
}

/* m has no owner: give it to its best waiter, if any. */
static void mutex_hand_off(sync_mutex_t *m)
{
    tcb_t *w = waitq_best(&m->waiters);
    if (w == NULL) {
        return;
    }
    held_push(w, m);
    wait_wake(w, OS_OK);
    /* The remaining waiters now donate to w. */
    pi_update(w);
}

static bool mutex_lock(tcb_t *curr, sync_mutex_t *m, uint32_t timeout, uint32_t *frame)
{
    if (m->owner == NULL) {
        held_push(curr, m);
        frame[0] = OS_OK;
        return false;
    }
    if (m->owner == curr || would_deadlock(m, curr)) {
        frame[0] = (uint32_t)OS_EDEADLK;
        return false;
    }
    if (timeout == OS_NO_WAIT) {
        frame[0] = (uint32_t)OS_ETIMEOUT;
        return false;
    }
    curr->wait_mutex = m;
    wait_block(curr, &m->waiters, timeout, frame, NULL);
    pi_update(m->owner);
    return true;
}

static void mutex_unlock(tcb_t *curr, sync_mutex_t *m, uint32_t *frame)
{
    if (m->owner != curr) {
        frame[0] = (uint32_t)OS_EPERM;
        return;
    }
    held_remove(curr, m);
    mutex_hand_off(m);
    /* Drop whatever curr inherited through m. */
    pi_update(curr);
    frame[0] = OS_OK;
}

/* ---- Semaphore ---------------------------------------------------------- */

static bool sem_take(tcb_t *curr, sync_sem_t *s, uint32_t timeout, uint32_t *frame)
{
    if (s->count > 0) {
        s->count--;
        frame[0] = OS_OK;
        return false;
    }
    if (timeout == OS_NO_WAIT) {
        frame[0] = (uint32_t)OS_ETIMEOUT;
        return false;
    }
    wait_block(curr, &s->waiters, timeout, frame, NULL);
    return true;
}

static void sem_give(sync_sem_t *s, uint32_t *frame)
{
    tcb_t *w = waitq_best(&s->waiters);
    if (w != NULL) {
        wait_wake(w, OS_OK);
    } else if (s->count < s->max) {
        s->count++;
    } else {
        frame[0] = (uint32_t)OS_EOVERFLOW;
        return;
    }
    frame[0] = OS_OK;
}

/* ---- Queue -------------------------------------------------------------- */

static uint8_t *queue_slot(const sync_queue_t *q, uint32_t n)
{
    return q->buf + (uint32_t)((q->head + n) % q->depth) * q->msg_size;
}

static bool queue_send(tcb_t *curr, sync_queue_t *q, const void *msg, uint32_t timeout, uint32_t *frame)
{
    if (!port_user_readable(curr, msg, q->msg_size)) {
        frame[0] = (uint32_t)OS_EINVAL;
        return false;
    }
    tcb_t *r = waitq_best(&q->receivers);
    if (r != NULL) {
        /* Straight into the waiting receiver's buffer, checked when it
         * started waiting. */
        memcpy(r->wait_buf, msg, q->msg_size);
        wait_wake(r, OS_OK);
    } else if (q->count < q->depth) {
        memcpy(queue_slot(q, q->count), msg, q->msg_size);
        q->count++;
    } else if (timeout == OS_NO_WAIT) {
        frame[0] = (uint32_t)OS_ETIMEOUT;
        return false;
    } else {
        wait_block(curr, &q->senders, timeout, frame, (void *)(uintptr_t)msg);
        return true;
    }
    frame[0] = OS_OK;
    return false;
}

static bool queue_recv(tcb_t *curr, sync_queue_t *q, void *buf, uint32_t timeout, uint32_t *frame)
{
    if (!port_user_writable(curr, buf, q->msg_size)) {
        frame[0] = (uint32_t)OS_EINVAL;
        return false;
    }
    if (q->count == 0) {
        if (timeout == OS_NO_WAIT) {
            frame[0] = (uint32_t)OS_ETIMEOUT;
            return false;
        }
        wait_block(curr, &q->receivers, timeout, frame, buf);
        return true;
    }
    memcpy(buf, queue_slot(q, 0), q->msg_size);
    q->head = (uint16_t)((q->head + 1u) % q->depth);
    q->count--;
    /* The freed slot takes the best blocked sender's message. */
    tcb_t *s = waitq_best(&q->senders);
    if (s != NULL) {
        memcpy(queue_slot(q, q->count), s->wait_buf, q->msg_size);
        q->count++;
        wait_wake(s, OS_OK);
    }
    frame[0] = OS_OK;
    return false;
}

/* ---- Kernel side -------------------------------------------------------- */

bool sync_svc(int svc, uint32_t *frame, tcb_t *curr)
{
    void *obj = (void *)frame[0];
    int err = OS_EINVAL;

    if (curr == NULL || task_is_idle(curr)) {
        frame[0] = (uint32_t)OS_EINVAL;
        return false;
    }
    switch (svc) {
    case SVC_MUTEX_LOCK:
    case SVC_MUTEX_UNLOCK: {
        sync_mutex_t *m = mutex_get(curr, obj, &err);
        if (m == NULL) {
            break;
        }
        if (svc == SVC_MUTEX_LOCK) {
            return mutex_lock(curr, m, frame[1], frame);
        }
        mutex_unlock(curr, m, frame);
        return false;
    }
    case SVC_SEM_TAKE:
    case SVC_SEM_GIVE: {
        sync_sem_t *s = sem_get(curr, obj, &err);
        if (s == NULL) {
            break;
        }
        if (svc == SVC_SEM_TAKE) {
            return sem_take(curr, s, frame[1], frame);
        }
        sem_give(s, frame);
        return false;
    }
    case SVC_QUEUE_SEND:
    case SVC_QUEUE_RECV: {
        sync_queue_t *q = queue_get(curr, obj, &err);
        if (q == NULL) {
            break;
        }
        if (svc == SVC_QUEUE_SEND) {
            return queue_send(curr, q, (const void *)frame[1], frame[2], frame);
        }
        return queue_recv(curr, q, (void *)frame[1], frame[2], frame);
    }
    default:
        break;
    }
    frame[0] = (uint32_t)err;
    return false;
}

void sync_timeout(tcb_t *t)
{
    sync_mutex_t *m = t->wait_mutex;
    wait_wake(t, OS_ETIMEOUT);
    if (m != NULL && m->owner != NULL) {
        /* The owner loses whatever t was donating. */
        pi_update(m->owner);
    }
}

void sync_task_gone(tcb_t *t)
{
    while (t->held != NULL) {
        sync_mutex_t *m = t->held;
        held_remove(t, m);
        mutex_hand_off(m);
    }
    t->donor = NULL;
}

/* ---- Task side ---------------------------------------------------------- */

/* Each wrapper traps into os_svc_dispatch with its arguments in r0-r2; the
 * result comes back in r0. The number must match the SVC_* enum. */
#define SYNC_CALL(num, obj, a1, a2)                                          \
    do {                                                                     \
        _Static_assert(num >= SVC_MUTEX_LOCK && num <= SVC_QUEUE_RECV &&     \
                       num != SVC_TASK_INFO && num != SVC_TRACE_COPY, "svc"); \
        if (!os_started || in_handler()) {                                   \
            return OS_EPERM;                                                 \
        }                                                                    \
        register uint32_t r0_ __asm("r0") = (uint32_t)(obj);                 \
        register uint32_t r1_ __asm("r1") = (uint32_t)(a1);                  \
        register uint32_t r2_ __asm("r2") = (uint32_t)(a2);                  \
        __asm volatile ("svc #" #num : "+r"(r0_) : "r"(r1_), "r"(r2_) : "memory"); \
        return (int)r0_;                                                     \
    } while (0)

void os_mutex_init(os_mutex_t *m)
{
    m->handle = 0;
}

int os_sem_init(os_sem_t *s, uint32_t initial, uint32_t max)
{
    if (s == NULL || max == 0 || initial > max) {
        return OS_EINVAL;
    }
    *s = (os_sem_t){ .handle = 0, .initial = initial, .max = max };
    return OS_OK;
}

int os_queue_init(os_queue_t *q, uint32_t msg_size, uint32_t depth)
{
    if (q == NULL || msg_size == 0 || msg_size > RTOS_QUEUE_MAX_MSG || depth == 0 || depth > UINT16_MAX) {
        return OS_EINVAL;
    }
    *q = (os_queue_t){ .handle = 0, .msg_size = (uint16_t)msg_size, .depth = (uint16_t)depth };
    return OS_OK;
}

int os_mutex_lock(os_mutex_t *m, uint32_t timeout_ticks)
{
    SYNC_CALL(6, m, timeout_ticks, 0u);
}

int os_mutex_unlock(os_mutex_t *m)
{
    SYNC_CALL(7, m, 0u, 0u);
}

int os_sem_take(os_sem_t *s, uint32_t timeout_ticks)
{
    SYNC_CALL(8, s, timeout_ticks, 0u);
}

int os_sem_give(os_sem_t *s)
{
    SYNC_CALL(9, s, 0u, 0u);
}

int os_queue_send(os_queue_t *q, const void *msg, uint32_t timeout_ticks)
{
    SYNC_CALL(12, q, (uintptr_t)msg, timeout_ticks);
}

int os_queue_recv(os_queue_t *q, void *buf, uint32_t timeout_ticks)
{
    SYNC_CALL(13, q, (uintptr_t)buf, timeout_ticks);
}
