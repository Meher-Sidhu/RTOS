#ifndef SYNC_H
#define SYNC_H

#include <stdint.h>
#include "task.h"

/* Results of the blocking calls. */
#define OS_OK         0
#define OS_EINVAL    (-1)  /* NULL or unusable object (forged or stale handle, bad parameters, memory
                              the caller could not access itself), or bad arguments */
#define OS_ETIMEOUT  (-2)  /* not available within the timeout (or at once for OS_NO_WAIT) */
#define OS_EDEADLK   (-3)  /* waiting would deadlock: caller owns it, or a cycle of owners */
#define OS_EPERM     (-4)  /* not the owner, or called before os_start() / from an interrupt */
#define OS_EOVERFLOW (-5)  /* semaphore already at its maximum count */
#define OS_ENOSPC    (-6)  /* no kernel slot (or queue storage) left for a new object */

/* Timeouts are in ticks. */
#define OS_NO_WAIT      0u
#define OS_WAIT_FOREVER UINT32_MAX

/* Mutexes, semaphores and queues live in kernel memory, out of tasks' reach.
 * What a task declares is a small descriptor: a handle, 0 until the
 * object's first use, plus the parameters to create it with. On first use
 * the kernel takes a slot from its pool (RTOS_MAX_MUTEXES, RTOS_MAX_SEMS,
 * RTOS_MAX_QUEUES) and writes the handle back. Objects are never freed, so
 * declare them once (statically, typically), not in a function that runs
 * again and again. Copying a descriptor after first use makes a second
 * name for the same object.
 *
 * Tasks blocked on an object are woken best first under the current
 * scheduler (ties: first in). */

/* Non-recursive mutex with priority inheritance: while tasks wait on it, its
 * owner runs with the best of their ranks (priority, or deadline under EDF),
 * passed on through chains of owners blocked on other mutexes. Ownership is
 * handed directly to the best waiter on unlock. If the owner exits or
 * faults, the mutex passes to the next waiter (or becomes free). */
typedef struct os_mutex {
    uint32_t handle;
} os_mutex_t;

/* Counting semaphore; max 1 makes it binary. A give with tasks waiting wakes
 * the best of them instead of raising the count. */
typedef struct os_sem {
    uint32_t handle;
    uint32_t initial;
    uint32_t max;
} os_sem_t;

/* Queue of depth fixed-size messages (at most RTOS_QUEUE_MAX_MSG bytes),
 * stored in the kernel (RTOS_QUEUE_ARENA_BYTES in all). Messages are copied
 * in on send and out on receive, so tasks need no shared memory. A send
 * with a receiver waiting hands the message straight to it. */
typedef struct os_queue {
    uint32_t handle;
    uint16_t msg_size;
    uint16_t depth;
} os_queue_t;

#define OS_MUTEX_INIT                   { 0 }
#define OS_SEM_INIT(init, max)          { 0, (init), (max) }
#define OS_QUEUE_INIT(msg_size, depth)  { 0, (msg_size), (depth) }

/* Set a descriptor up before first use. These do not call the kernel. */
void os_mutex_init(os_mutex_t *m);
int  os_sem_init(os_sem_t *s, uint32_t initial, uint32_t max);
int  os_queue_init(os_queue_t *q, uint32_t msg_size, uint32_t depth);

/* Task context only, after os_start(). */
int os_mutex_lock(os_mutex_t *m, uint32_t timeout_ticks);
int os_mutex_unlock(os_mutex_t *m);
int os_sem_take(os_sem_t *s, uint32_t timeout_ticks);
int os_sem_give(os_sem_t *s);
/* msg: msg_size bytes, copied in. */
int os_queue_send(os_queue_t *q, const void *msg, uint32_t timeout_ticks);
/* buf: room for msg_size bytes. */
int os_queue_recv(os_queue_t *q, void *buf, uint32_t timeout_ticks);

#endif
