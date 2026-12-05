#ifndef PORT_H
#define PORT_H

#include <stdint.h>
#include "task.h"

uint32_t *port_init_stack(uint32_t *stack_top, task_entry_t entry, void *arg, void (*exit_fn)(void));

void port_init(void);

void port_pend_switch(void);

void port_start_first_task(void) __attribute__((noreturn));

#endif
