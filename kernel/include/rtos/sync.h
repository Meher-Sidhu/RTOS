#ifndef SYNC_H
#define SYNC_H

#include <stdint.h>
#include "task.h"

/* Results of the blocking calls. */
#define OS_OK         0
#define OS_EINVAL    (-1)  /* NULL object or bad arguments */
#define OS_ETIMEOUT  (-2)  /* not available within the timeout (or at once for OS_NO_WAIT) */
#define OS_EDEADLK   (-3)  /* waiting would deadlock: caller owns it, or a cycle of owners */
#define OS_EPERM     (-4)  /* not the owner, or called before os_start() / from an interrupt */
#define OS_EOVERFLOW (-5)  /* semaphore already at its maximum count */

/* Timeouts are in ticks. */
#define OS_NO_WAIT      0u
#define OS_WAIT_FOREVER UINT32_MAX

/* Tasks blocked on an object, in arrival order. The best one under the
 * current scheduler is chosen when the object is released (ties: first in). */
typedef struct os_waitq {
    struct tcb *head;
    struct tcb *tail;
} os_waitq_t;

/* Non-recursive mutex with priority inheritance: while tasks wait on it, its
 * owner runs with the best of their ranks (priority, or deadline under EDF),
 * passed on through chains of owners blocked on other mutexes. Ownership is
 * handed directly to the best waiter on unlock. If the owner exits or faults,
 * the mutex passes to the next waiter (or becomes free). */
typedef struct os_mutex {
    struct tcb *owner;
    struct os_mutex *next_held;
    os_waitq_t waiters;
} os_mutex_t;

/* Counting semaphore; max 1 makes it binary. A give with tasks waiting wakes
 * the best of them instead of raising the count. */
typedef struct os_sem {
    uint32_t count;
    uint32_t max;
    os_waitq_t waiters;
} os_sem_t;

#define OS_MUTEX_INIT           { 0, 0, { 0, 0 } }
#define OS_SEM_INIT(init, max)  { (init), (max), { 0, 0 } }

/* Initialise before any task uses the object. */
void os_mutex_init(os_mutex_t *m);
int  os_sem_init(os_sem_t *s, uint32_t initial, uint32_t max);

/* Task context only, after os_start(). */
int os_mutex_lock(os_mutex_t *m, uint32_t timeout_ticks);
int os_mutex_unlock(os_mutex_t *m);
int os_sem_take(os_sem_t *s, uint32_t timeout_ticks);
int os_sem_give(os_sem_t *s);

#endif
