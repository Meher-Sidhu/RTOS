#include "task_api.h"

#include <stddef.h>
#include <string.h>
#include "os_internal.h"
#include "port.h"
#include "sched.h"

#define CONTROL_PRIVILEGED    0x2u
#define CONTROL_UNPRIVILEGED  0x3u
#define IDLE_SLOT             0

static tcb_t task_table[RTOS_MAX_TASKS];

static void idle_task(void *arg)
{
    (void)arg;
    for (;;) {
        __asm volatile ("wfi");
    }
}

static void task_exit_trampoline(void)
{
    task_exit();
}

void task_table_init(void)
{
    memset(task_table, 0, sizeof task_table);
    for (int i = 0; i < RTOS_MAX_TASKS; i++) {
        task_table[i].id = i;
        task_table[i].state = TASK_UNUSED;
    }

    task_create_internal(idle_task, NULL, 0, false);
}

tcb_t *task_table_get(int id)
{
    if (id < 0 || id >= RTOS_MAX_TASKS) {
        return NULL;
    }
    return &task_table[id];
}

tcb_t *task_idle(void)
{
    return &task_table[IDLE_SLOT];
}

int task_create_internal(task_entry_t entry, void *arg, int priority, bool privileged)
{
    if (entry == NULL) {
        return -1;
    }
    for (int i = 0; i < RTOS_MAX_TASKS; i++) {
        tcb_t *t = &task_table[i];
        if (t->state != TASK_UNUSED) {
            continue;
        }
        t->priority = priority;
        t->entry = entry;
        t->arg = arg;
        t->control = privileged ? CONTROL_PRIVILEGED : CONTROL_UNPRIVILEGED;
        t->stack[0] = RTOS_STACK_CANARY;
        t->sp = port_init_stack(&t->stack[RTOS_STACK_WORDS], entry, arg, task_exit_trampoline);
        t->state = TASK_READY;
        sched_add(t);
        return i;
    }
    return -1;
}

void task_exit_internal(tcb_t *t)
{
    if (t == NULL || t == task_idle()) {
        return;
    }
    t->state = TASK_UNUSED;
    sched_remove(t);
}

int task_create(task_entry_t entry, void *arg, int priority)
{
    if (!os_started) {
        return task_create_internal(entry, arg, priority, false);
    }
    register uint32_t r0 __asm("r0") = (uint32_t)entry;
    register uint32_t r1 __asm("r1") = (uint32_t)arg;
    register uint32_t r2 __asm("r2") = (uint32_t)priority;
    __asm volatile ("svc #3"
                    : "+r"(r0)
                    : "r"(r1), "r"(r2)
                    : "memory");
    return (int)r0;
}

void task_yield(void)
{
    __asm volatile ("svc #1" ::: "memory");
}

void task_exit(void)
{
    __asm volatile ("svc #2" ::: "memory");
    for (;;) {
    }
}

int task_self(void)
{
    tcb_t *t = os_curr_tcb;
    return t ? t->id : -1;
}

task_state_t task_state(int id)
{
    tcb_t *t = task_table_get(id);
    return t ? t->state : TASK_UNUSED;
}
