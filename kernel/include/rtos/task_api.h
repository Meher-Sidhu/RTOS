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
} task_attr_t;

#define TASK_CORE(n)    (1u << (n))
#define TASK_ANY_CORE   0u

int task_create(task_entry_t entry, void *arg, int priority);
int task_create_ex(task_entry_t entry, void *arg, const task_attr_t *attr);

void task_yield(void);
void task_exit(void) __attribute__((noreturn));
void task_sleep(uint32_t ticks);
void task_wait_next_period(void);

int task_self(void);
task_state_t task_state(int id);
const tcb_t *task_get(int id);

uint32_t task_release_us(void);
uint32_t task_deadline_us(void);

#endif
