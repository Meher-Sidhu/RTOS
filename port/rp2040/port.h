#ifndef PORT_H
#define PORT_H

#include <stdbool.h>
#include <stdint.h>
#include "hardware/structs/sio.h"
#include "hardware/structs/systick.h"
#include "hardware/sync.h"
#include "task.h"

uint32_t *port_init_stack(uint32_t *stack_top, task_entry_t entry, void *arg, void (*exit_fn)(void));

/* Starts the tick and the scheduler on every core; core 0 never returns. */
void port_start(void) __attribute__((noreturn));

void port_pend_switch(void);

/* Ask `core` to re-run its scheduler (it calls os_ipi()). */
void port_ipi(int core);

uint32_t port_time_us(void);

static inline int port_core_id(void)
{
    return (int)sio_hw->cpuid;
}

/* Kernel lock: interrupts off on this core and, with two cores, a hardware
 * spinlock against the other. */
#if RTOS_NUM_CORES > 1
#define PORT_KERNEL_SPINLOCK 14 /* PICO_SPINLOCK_ID_OS1 */
#define PORT_CRITICAL_SPINLOCK 15 /* PICO_SPINLOCK_ID_OS2 */

static inline uint32_t port_spin_lock(int id)
{
    uint32_t saved = save_and_disable_interrupts();
    while (sio_hw->spinlock[id] == 0) {
    }
    __mem_fence_acquire();
    return saved;
}

static inline void port_spin_unlock(int id, uint32_t saved)
{
    __mem_fence_release();
    sio_hw->spinlock[id] = 0;
    restore_interrupts(saved);
}

static inline uint32_t port_lock(void)
{
    return port_spin_lock(PORT_KERNEL_SPINLOCK);
}

static inline void port_unlock(uint32_t saved)
{
    port_spin_unlock(PORT_KERNEL_SPINLOCK, saved);
}
#else
/* One core: the kernel only runs in SVC, SysTick and PendSV, which share the
 * lowest priority and cannot preempt each other, so no lock is needed. */
static inline uint32_t port_lock(void)
{
    return 0;
}

static inline void port_unlock(uint32_t saved)
{
    (void)saved;
}
#endif

static inline uint32_t port_cycle_mark(void)
{
    return systick_hw->cvr;
}

/* True once more than half of this core's current tick period has elapsed. */
static inline bool port_tick_past_half(void)
{
    return systick_hw->cvr < (systick_hw->rvr + 1) / 2;
}

static inline uint32_t port_cycle_delta(uint32_t start, uint32_t end)
{
    return start >= end ? start - end : start + systick_hw->rvr + 1 - end;
}

#endif
