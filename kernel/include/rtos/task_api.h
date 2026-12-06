#ifndef TASK_API_H
#define TASK_API_H

#include "task.h"

typedef struct {
    const char *name;
    int priority;
    uint32_t period;
    uint32_t deadline;
    /* Cores the task may run on, TASK_CORE(n) bits; 0 = any core. */
    uint32_t affinity;
    /* TASK_PRIVILEGED or TASK_UNPRIVILEGED; neither = RTOS_TASKS_PRIVILEGED. */
    uint32_t flags;
    /* With RTOS_MPU: one block an unprivileged task may read and write
     * directly, typically one peripheral (e.g. PWM at 0x40050000, 2^12).
     * 2^grant_size_log2 bytes (8..31) at grant_base, aligned to its size;
     * 0 = none. It must not overlap the kernel block, and an unprivileged
     * task cannot hand one out. */
    uintptr_t grant_base;
    uint8_t grant_size_log2;
} task_attr_t;

#define TASK_CORE(n)    (1u << (n))
#define TASK_ANY_CORE   0u

/* Unprivileged tasks cannot mask interrupts or touch the NVIC, SysTick or
 * SCB, so they must not call SDK code that does (stdio, SDK locks, IRQ
 * setup) or os_critical_enter(), which faults the task. A task created by
 * an unprivileged task is unprivileged; asking for TASK_PRIVILEGED fails. */
#define TASK_PRIVILEGED   (1u << 0)
#define TASK_UNPRIVILEGED (1u << 1)

int task_create(task_entry_t entry, void *arg, int priority);
int task_create_ex(task_entry_t entry, void *arg, const task_attr_t *attr);

void task_yield(void);
void task_exit(void) __attribute__((noreturn));
void task_sleep(uint32_t ticks);
void task_wait_next_period(void);

/* A copy of a task's public fields, safe for unprivileged tasks. */
typedef struct {
    int id;
    char name[TASK_NAME_LEN]; /* "" if created without a name */
    task_state_t state;
    int priority;
    bool inherited;        /* running with a mutex waiter's rank */
    bool privileged;
    int8_t core;           /* last core it ran on, -1 before it first ran */
    uint32_t affinity;
    uint32_t period;
    uint32_t rel_deadline;
    uint32_t next_release;
    uint32_t abs_deadline;
    uint32_t jobs_skipped;
    uint32_t fault_pc;     /* TASK_FAULTED: see tcb_t.fault_pc */
} task_info_t;

int task_self(void);
task_state_t task_state(int id);
/* OS_OK (0), or -1 for an unknown id or NULL out. */
int task_info(int id, task_info_t *out);
/* The kernel's own TCB: privileged code only, kernel memory will be
 * unreadable from unprivileged tasks once the MPU is on. Use task_info(). */
const tcb_t *task_get(int id);

uint32_t task_release_us(void);
uint32_t task_deadline_us(void);

#endif
