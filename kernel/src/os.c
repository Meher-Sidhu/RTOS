#include "os.h"

#include <stddef.h>
#include "os_internal.h"
#include "port.h"
#include "sched.h"

tcb_t *volatile os_curr_tcb = NULL;
tcb_t *volatile os_next_tcb = NULL;
volatile bool os_started = false;

static volatile uint32_t os_tick_count = 0;

void os_init(void)
{
    os_curr_tcb = NULL;
    os_next_tcb = NULL;
    os_started = false;
    os_tick_count = 0;
    sched_init();
    task_table_init();
}

void os_start(void)
{
    port_init();
    os_started = true;
    port_start_first_task();
}

uint32_t os_ticks(void)
{
    return os_tick_count;
}

void os_request_switch(tcb_t *next)
{
    tcb_t *curr = os_curr_tcb;

    if (next == curr) {
        return;
    }
    if (curr != NULL && curr->state == TASK_RUNNING) {
        curr->state = TASK_READY;
    }
    next->state = TASK_RUNNING;
    os_next_tcb = next;
    port_pend_switch();
}

void os_tick(void)
{
    os_tick_count++;

    tcb_t *curr = os_curr_tcb;
    if (curr == NULL) {
        return;
    }
    if (curr->stack[0] != RTOS_STACK_CANARY && curr->state == TASK_RUNNING) {
        curr->state = TASK_FAULTED;
        sched_remove(curr);
    }
    os_request_switch(sched_pick_next(curr));
}

void os_svc_dispatch(uint32_t *frame)
{
    uint8_t svc_number = ((uint8_t *)frame[6])[-2];
    tcb_t *curr = os_curr_tcb;

    switch (svc_number) {
    case SVC_START:
        os_curr_tcb = NULL;
        os_request_switch(sched_pick_next(NULL));
        break;
    case SVC_YIELD:
        os_request_switch(sched_pick_next(curr));
        break;
    case SVC_EXIT:
        task_exit_internal(curr);
        os_request_switch(sched_pick_next(curr));
        break;
    case SVC_CREATE:
        frame[0] = (uint32_t)task_create_internal((task_entry_t)frame[0], (void *)frame[1],
                                                  (int)frame[2], false);
        break;
    default:
        frame[0] = (uint32_t)-1;
        break;
    }
}
