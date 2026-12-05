#ifndef OS_H
#define OS_H

#include <stdint.h>

void os_init(void);

void os_start(void) __attribute__((noreturn));

uint32_t os_ticks(void);

#endif
