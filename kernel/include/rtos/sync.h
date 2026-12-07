#ifndef SYNC_H
#define SYNC_H

#include <stdint.h>
#include "task.h"

#define OS_OK         0
#define OS_EINVAL    (-1)  // bad object, arguments or caller memory
#define OS_ETIMEOUT  (-2)  // not available within the timeout
#define OS_EDEADLK   (-3)  // waiting would deadlock
#define OS_EPERM     (-4)  // not the owner, before os_start(), or from an interrupt
#define OS_EOVERFLOW (-5)  // semaphore already at max
#define OS_ENOSPC    (-6)  // kernel pool exhausted

// Timeouts are in ticks
#define OS_NO_WAIT      0u
#define OS_WAIT_FOREVER UINT32_MAX

// Objects live in kernel pools and are created on first use, never freed

// Non-recursive, with priority inheritance
typedef struct os_mutex {
    uint32_t handle;
} os_mutex_t;

typedef struct os_sem {
    uint32_t handle;
    uint32_t initial;
    uint32_t max;
} os_sem_t;

// Messages are copied into kernel storage
typedef struct os_queue {
    uint32_t handle;
    uint16_t msg_size;
    uint16_t depth;
} os_queue_t;

#define OS_MUTEX_INIT                   { 0 }
#define OS_SEM_INIT(init, max)          { 0, (init), (max) }
#define OS_QUEUE_INIT(msg_size, depth)  { 0, (msg_size), (depth) }

void os_mutex_init(os_mutex_t *m);
int  os_sem_init(os_sem_t *s, uint32_t initial, uint32_t max);
int  os_queue_init(os_queue_t *q, uint32_t msg_size, uint32_t depth);

// Task context only, after os_start()
int os_mutex_lock(os_mutex_t *m, uint32_t timeout_ticks);
int os_mutex_unlock(os_mutex_t *m);
int os_sem_take(os_sem_t *s, uint32_t timeout_ticks);
int os_sem_give(os_sem_t *s);
int os_queue_send(os_queue_t *q, const void *msg, uint32_t timeout_ticks);
int os_queue_recv(os_queue_t *q, void *buf, uint32_t timeout_ticks);

#endif
