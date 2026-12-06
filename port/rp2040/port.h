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

/* Write to the SDK's stdio (privileged code only: stdio takes locks). */
void port_stdout_write(const void *buf, size_t len);

static inline int port_core_id(void)
{
    return (int)sio_hw->cpuid;
}

/* In an exception handler (always privileged). */
static inline bool port_in_handler(void)
{
    uint32_t ipsr;
    __asm volatile ("mrs %0, ipsr" : "=r"(ipsr));
    return (ipsr & 0x3fu) != 0;
}

/* Thread mode with CONTROL.nPRIV set. */
static inline bool port_unprivileged(void)
{
    uint32_t control;
    __asm volatile ("mrs %0, control" : "=r"(control));
    return (control & 1u) != 0 && !port_in_handler();
}

static inline uint32_t port_sp(void)
{
    uint32_t sp;
    __asm volatile ("mov %0, sp" : "=r"(sp));
    return sp;
}

/* ---- MPU (mpu.c) ----------------------------------------------------- */

#define PORT_MPU_AP_PRIV_RW  1u  /* privileged read/write, unprivileged none */
#define PORT_MPU_AP_USER_RO  2u  /* privileged read/write, unprivileged read */
#define PORT_MPU_AP_FULL     3u  /* read/write for both */
#define PORT_MPU_AP_RO       6u  /* read-only for both */
#define PORT_MPU_RASR(size_log2, ap, xn, srd) \
    (((xn) ? 1u << 28 : 0u) | (uint32_t)(ap) << 24 | (uint32_t)(srd) << 8 | ((uint32_t)(size_log2) - 1u) << 1 | 1u)

#define PORT_MPU_REGION_STACK 5u
#define PORT_MPU_REGION_GRANT 7u

/* This core's fixed regions; enables the MPU. No-op without RTOS_MPU. */
void port_mpu_init(void);
/* Compute t's stack and grant region values (t->stack must be set). */
void port_mpu_task_init(tcb_t *t, uintptr_t grant_base, uint8_t grant_size_log2);

/* True if unprivileged task t could write [p, p+len) itself: its stack above
 * the canary words, its grant, or SRAM outside the kernel block. Always true for a
 * privileged task. Used before the kernel writes on a task's behalf. */
bool port_user_writable(const tcb_t *t, const void *p, uint32_t len);
/* The same for reading: also flash, the boot ROM and the public page. */
bool port_user_readable(const tcb_t *t, const void *p, uint32_t len);

/* Load next's stack and grant regions on this core. Called in PendSV, before
 * the exception return that starts next (which synchronises the change). */
static inline void port_mpu_switch(const tcb_t *next)
{
#if RTOS_MPU
    volatile uint32_t *rbar = (volatile uint32_t *)0xe000ed9cu;
    volatile uint32_t *rasr = (volatile uint32_t *)0xe000eda0u;
    *rbar = next->mpu_stack_rbar;
    *rasr = next->mpu_stack_rasr;
    *rbar = next->mpu_grant_rbar;
    *rasr = next->mpu_grant_rasr;
    __asm volatile ("dsb\n isb" ::: "memory");
#else
    (void)next;
#endif
}

/* Fault the calling unprivileged code: a load from the SCB (CPUID), which
 * only privileged code may read. Harmless when privileged. */
static inline void port_unprivileged_trap(void)
{
    (void)*(volatile uint32_t *)0xe000ed00u;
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
