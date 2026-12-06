#include "sync.h"

#include <stddef.h>
#include "os.h"
#include "os_internal.h"
#include "sched.h"

/* Mutexes and counting semaphores.
 *
 * Every operation is a system call and runs with the kernel lock held, so the
 * same code serves one or two cores. A blocked task sits on the object's wait
 * queue and, with a finite timeout, on the sleep list as well; whichever
 * comes first (release or timeout) takes it off the other. Its result is
 * written into the r0 slot of the SVC frame it blocked in, which stays on its
 * stack until it runs again.
 *
 * Priority inheritance: an owner's donor is the best task waiting on any of
 * its mutexes. Schedulers rank tasks with task_prio()/task_deadline(), which
 * follow the donor chain, so the boost is transitive and works for every
 * policy. Whenever a donor can change, pi_update() walks up the chain of
 * owners and requeues any READY one at its new rank. Wait queues are kept in
 * arrival order and scanned for the best waiter on release, so a waiter's
 * rank changing while it waits needs no reordering. */

static bool in_handler(void)
{
    uint32_t ipsr;
    __asm volatile ("mrs %0, ipsr" : "=r"(ipsr));
    return (ipsr & 0x3fu) != 0;
}

/* ---- Wait queues -------------------------------------------------------- */

static void waitq_append(os_waitq_t *q, tcb_t *t)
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

static void waitq_unlink(os_waitq_t *q, tcb_t *t)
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
static tcb_t *waitq_best(const os_waitq_t *q)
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

static void wait_block(tcb_t *t, os_waitq_t *q, uint32_t timeout, uint32_t *frame)
{
    t->state = TASK_BLOCKED;
    sched_remove(t);
    waitq_append(q, t);
    t->wait_frame = frame;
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
    os_sleep_remove(t);
    t->wait_frame[0] = (uint32_t)result;
    t->wait_frame = NULL;
    task_make_ready(t);
}

/* ---- Priority inheritance ----------------------------------------------- */

static tcb_t *best_donor(const tcb_t *t)
{
    tcb_t *best = NULL;
    for (const os_mutex_t *m = t->held; m != NULL; m = m->next_held) {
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
static bool would_deadlock(const os_mutex_t *m, const tcb_t *t)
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

static void held_push(tcb_t *t, os_mutex_t *m)
{
    m->owner = t;
    m->next_held = t->held;
    t->held = m;
}

static void held_remove(tcb_t *t, os_mutex_t *m)
{
    for (os_mutex_t **link = &t->held; *link != NULL; link = &(*link)->next_held) {
        if (*link == m) {
            *link = m->next_held;
            break;
        }
    }
    m->next_held = NULL;
    m->owner = NULL;
}

/* m has no owner: give it to its best waiter, if any. */
static void mutex_hand_off(os_mutex_t *m)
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

static bool mutex_lock(tcb_t *curr, os_mutex_t *m, uint32_t timeout, uint32_t *frame)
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
    wait_block(curr, &m->waiters, timeout, frame);
    pi_update(m->owner);
    return true;
}

static void mutex_unlock(tcb_t *curr, os_mutex_t *m, uint32_t *frame)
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

static bool sem_take(tcb_t *curr, os_sem_t *s, uint32_t timeout, uint32_t *frame)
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
    wait_block(curr, &s->waiters, timeout, frame);
    return true;
}

static void sem_give(os_sem_t *s, uint32_t *frame)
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

/* ---- Kernel side -------------------------------------------------------- */

bool sync_svc(int svc, uint32_t *frame, tcb_t *curr)
{
    void *obj = (void *)frame[0];

    if (obj == NULL || curr == NULL || task_is_idle(curr)) {
        frame[0] = (uint32_t)OS_EINVAL;
        return false;
    }
    switch (svc) {
    case SVC_MUTEX_LOCK:
        return mutex_lock(curr, obj, frame[1], frame);
    case SVC_MUTEX_UNLOCK:
        mutex_unlock(curr, obj, frame);
        return false;
    case SVC_SEM_TAKE:
        return sem_take(curr, obj, frame[1], frame);
    case SVC_SEM_GIVE:
        sem_give(obj, frame);
        return false;
    default:
        frame[0] = (uint32_t)OS_EINVAL;
        return false;
    }
}

void sync_timeout(tcb_t *t)
{
    os_mutex_t *m = t->wait_mutex;
    wait_wake(t, OS_ETIMEOUT);
    if (m != NULL && m->owner != NULL) {
        /* The owner loses whatever t was donating. */
        pi_update(m->owner);
    }
}

void sync_task_gone(tcb_t *t)
{
    while (t->held != NULL) {
        os_mutex_t *m = t->held;
        held_remove(t, m);
        mutex_hand_off(m);
    }
    t->donor = NULL;
}

/* ---- Task side ---------------------------------------------------------- */

/* Each wrapper traps into os_svc_dispatch with (object, timeout) in r0/r1;
 * the result comes back in r0. The number must match the SVC_* enum. */
#define SYNC_CALL(num, obj, arg)                                             \
    do {                                                                     \
        _Static_assert(num == SVC_MUTEX_LOCK || num == SVC_MUTEX_UNLOCK ||   \
                       num == SVC_SEM_TAKE || num == SVC_SEM_GIVE, "svc");   \
        if (!os_started || in_handler()) {                                   \
            return OS_EPERM;                                                 \
        }                                                                    \
        register uint32_t r0_ __asm("r0") = (uint32_t)(obj);                 \
        register uint32_t r1_ __asm("r1") = (arg);                           \
        __asm volatile ("svc #" #num : "+r"(r0_) : "r"(r1_) : "memory");     \
        return (int)r0_;                                                     \
    } while (0)

void os_mutex_init(os_mutex_t *m)
{
    m->owner = NULL;
    m->next_held = NULL;
    m->waiters.head = NULL;
    m->waiters.tail = NULL;
}

int os_sem_init(os_sem_t *s, uint32_t initial, uint32_t max)
{
    if (s == NULL || max == 0 || initial > max) {
        return OS_EINVAL;
    }
    s->count = initial;
    s->max = max;
    s->waiters.head = NULL;
    s->waiters.tail = NULL;
    return OS_OK;
}

int os_mutex_lock(os_mutex_t *m, uint32_t timeout_ticks)
{
    SYNC_CALL(6, m, timeout_ticks);
}

int os_mutex_unlock(os_mutex_t *m)
{
    SYNC_CALL(7, m, 0u);
}

int os_sem_take(os_sem_t *s, uint32_t timeout_ticks)
{
    SYNC_CALL(8, s, timeout_ticks);
}

int os_sem_give(os_sem_t *s)
{
    SYNC_CALL(9, s, 0u);
}
