#ifndef PORT_H
#define PORT_H

#include <stdint.h>
#include "hardware/structs/systick.h"
#include "task.h"

uint32_t *port_init_stack(uint32_t *stack_top, task_entry_t entry, void *arg, void (*exit_fn)(void));

void port_init(void);

void port_pend_switch(void);

void port_start_first_task(void) __attribute__((noreturn));

uint32_t port_time_us(void);

static inline uint32_t port_cycle_mark(void)
{
    return systick_hw->cvr;
}

static inline uint32_t port_cycle_delta(uint32_t start, uint32_t end)
{
    return start >= end ? start - end : start + systick_hw->rvr + 1 - end;
}

#endif
