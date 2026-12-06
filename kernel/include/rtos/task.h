#ifndef TASK_H
#define TASK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "rtos_config.h"

typedef enum {
    TASK_UNUSED = 0,
    TASK_READY,
    TASK_RUNNING,
    TASK_BLOCKED,
    TASK_FAULTED,
} task_state_t;

typedef void (*task_entry_t)(void *arg);

#define TASK_NO_DEADLINE UINT32_MAX

/* Longest task name kept, including the terminating NUL. */
#define TASK_NAME_LEN 16

typedef struct tcb {
    uint32_t *sp;
    uint32_t control;

    int id;
    int priority;
    int eff_priority;
    volatile task_state_t state;
    task_entry_t entry;
    void *arg;
    const char *name;       /* name_buf, or NULL if created without a name */
    char name_buf[TASK_NAME_LEN];

    uint32_t period;
    uint32_t rel_deadline;
    uint32_t next_release;
    uint32_t abs_deadline;
    uint32_t wake_tick;
    uint32_t jobs_skipped;
    /* Order in which tasks last became READY; equal tasks run oldest first. */
    uint32_t ready_seq;

    /* Bit n set: may run on core n. */
    uint32_t affinity;
    /* Core this task last ran on, -1 before it first runs. */
    volatile int8_t core;
    /* Its context is live on a core: set when PendSV switches it in, cleared
     * once PendSV has saved it again. A READY task with on_cpu set is still
     * being switched out and must not be started on another core yet. */
    volatile bool on_cpu;

    struct tcb *sched_next;
    struct tcb *sched_prev;
    struct tcb *sleep_next;
    /* Policy-private: fp_bitmap's ready level this task is linked at. */
    int sched_key;

    /* Blocked on a mutex, semaphore or queue: its wait queue, the next
     * waiter, and the SVC frame that receives the result. wait_mutex is set
     * for a mutex; wait_buf is the message a queue sender or receiver is
     * waiting to hand over or fill. All point into kernel memory except
     * wait_buf, which the kernel checked when the task started waiting. */
    struct sync_waitq *wait_q;
    struct tcb *wait_next;
    uint32_t *wait_frame;
    struct sync_mutex *wait_mutex;
    void *wait_buf;
    /* Mutexes this task owns, and the best task waiting on any of them.
     * The task runs with its donor's rank if that is better than its own
     * (priority inheritance, followed transitively). */
    struct sync_mutex *held;
    struct tcb *donor;

    /* TASK_FAULTED: the faulting instruction, or where overwritten stack
     * canaries were found (0 if at a tick). */
    uint32_t fault_pc;

    /* Lowest word of this task's stack. Stacks live in a separate array so an
     * overflow hits the guard words, not the kernel's links in this TCB. */
    uint32_t *stack;

    /* MPU RBAR/RASR values PendSV loads for this task (RTOS_MPU): its stack
     * and its peripheral grant (RASR 0 = none). */
    uint32_t mpu_stack_rbar;
    uint32_t mpu_stack_rasr;
    uint32_t mpu_grant_rbar;
    uint32_t mpu_grant_rasr;
} tcb_t;

#define TCB_OFFSET_SP       0
#define TCB_OFFSET_CONTROL  4

_Static_assert(offsetof(tcb_t, sp) == TCB_OFFSET_SP, "pendsv.S expects sp at offset 0");
_Static_assert(offsetof(tcb_t, control) == TCB_OFFSET_CONTROL, "pendsv.S expects control at offset 4");

#endif
