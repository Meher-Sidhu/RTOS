#ifndef TASK_API_H
#define TASK_API_H

#include "task.h"

int task_create(task_entry_t entry, void *arg, int priority);

void task_yield(void);

void task_exit(void) __attribute__((noreturn));

int task_self(void);

task_state_t task_state(int id);

#endif
