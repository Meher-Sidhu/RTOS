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
    uint32_t migrations;
    uint32_t ipis;
    uint32_t prio_inversions;
    uint32_t deadline_inversions;
    uint32_t task_faults;
} os_trace_t;

void os_init(void);
void os_start(void) __attribute__((noreturn));

uint32_t os_ticks(void);
uint32_t os_tick_to_us(uint32_t tick);
uint32_t os_time_us(void);

void os_tick_hook(uint32_t tick);

// Weak; runs with interrupts off before halting, must not block or call the kernel
void os_fatal_hook(const uint32_t *frame, uint32_t exc_return);

int os_core(void);

// Privileged only; not nestable, never block inside
uint32_t os_critical_enter(void);
void os_critical_exit(uint32_t saved);

// Privileged only; unprivileged tasks use os_trace_copy()
const os_trace_t *os_trace_get(void);
int os_trace_copy(os_trace_t *out);
void os_trace_reset(void);

#endif
