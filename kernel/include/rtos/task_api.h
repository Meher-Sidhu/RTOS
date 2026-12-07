#ifndef TASK_API_H
#define TASK_API_H

#include "task.h"

typedef struct {
    const char *name;
    int priority;
    uint32_t period;
    uint32_t deadline;
    uint32_t affinity;      // TASK_CORE(n) bits, 0 = any
    uint32_t flags;
    uintptr_t grant_base;   // MPU peripheral grant, size-aligned
    uint8_t grant_size_log2;
} task_attr_t;

#define TASK_CORE(n)    (1u << (n))
#define TASK_ANY_CORE   0u

#define TASK_PRIVILEGED   (1u << 0)
#define TASK_UNPRIVILEGED (1u << 1)

int task_create(task_entry_t entry, void *arg, int priority);
int task_create_ex(task_entry_t entry, void *arg, const task_attr_t *attr);

void task_yield(void);
void task_exit(void) __attribute__((noreturn));
void task_sleep(uint32_t ticks);
void task_wait_next_period(void);

// Copy of a task's public fields, safe for unprivileged tasks
typedef struct {
    int id;
    char name[TASK_NAME_LEN];
    task_state_t state;
    int priority;
    bool inherited;
    bool privileged;
    int8_t core;
    uint32_t affinity;
    uint32_t period;
    uint32_t rel_deadline;
    uint32_t next_release;
    uint32_t abs_deadline;
    uint32_t jobs_skipped;
    uint32_t fault_pc;
} task_info_t;

int task_self(void);
task_state_t task_state(int id);
int task_info(int id, task_info_t *out);
// Privileged only; unprivileged tasks use task_info()
const tcb_t *task_get(int id);

uint32_t task_release_us(void);
uint32_t task_deadline_us(void);

#endif
