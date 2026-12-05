#ifndef OS_H
#define OS_H

#include <stdint.h>

typedef struct {
    uint32_t n;
    uint32_t min;
    uint32_t max;
    uint64_t sum;
} os_stat_t;

typedef struct {
    os_stat_t pick;
    os_stat_t tick;
    os_stat_t sleep_insert;
    uint32_t ticks;
    uint32_t switches;
    uint32_t prio_inversions;
    uint32_t deadline_inversions;
} os_trace_t;

void os_init(void);
void os_start(void) __attribute__((noreturn));

uint32_t os_ticks(void);
uint32_t os_tick_to_us(uint32_t tick);

void os_tick_hook(uint32_t tick);

const os_trace_t *os_trace_get(void);
void os_trace_reset(void);

#endif
