#include "port.h"

#include "hardware/clocks.h"
#include "hardware/exception.h"
#include "hardware/irq.h"
#include "hardware/structs/scb.h"
#include "hardware/structs/systick.h"
#include "hardware/timer.h"
#include "pico/stdio.h"
#include "os_internal.h"
#if RTOS_NUM_CORES > 1
#include "pico/multicore.h"
#endif

#define XPSR_THUMB          0x01000000u
#define SYST_CSR_ENABLE     (1u << 0)
#define SYST_CSR_TICKINT    (1u << 1)
#define SYST_CSR_CLKSOURCE  (1u << 2)

uint32_t *port_init_stack(uint32_t *stack_top, task_entry_t entry, void *arg, void (*exit_fn)(void))
{
    uint32_t *sp = stack_top - 16;

    for (int i = 0; i < 16; i++) {
        sp[i] = 0;
    }
    sp[8]  = (uint32_t)arg;
    sp[13] = (uint32_t)exit_fn;
    sp[14] = (uint32_t)entry & ~1u;
    sp[15] = XPSR_THUMB;
    return sp;
}

void port_pend_switch(void)
{
    scb_hw->icsr = M0PLUS_ICSR_PENDSVSET_BITS;
}

uint32_t port_time_us(void)
{
    return time_us_32();
}

void port_stdout_write(const void *buf, size_t len)
{
    stdio_put_string(buf, (int)len, false, true);
}

void isr_systick(void)
{
    os_tick();
}

#if RTOS_NUM_CORES > 1
/* Inter-core reschedule requests go through the SIO FIFO: a write raises
 * SIO_IRQ_PROCn on the other core. The value is ignored. */
static void isr_ipi(void)
{
    while (multicore_fifo_rvalid()) {
        (void)sio_hw->fifo_rd;
    }
    multicore_fifo_clear_irq();
    os_ipi();
}

void port_ipi(int core)
{
    if (core != port_core_id() && multicore_fifo_wready()) {
        sio_hw->fifo_wr = 0;
        __sev();
    }
    /* A full FIFO already holds a request the other core hasn't seen yet. */
}
#else
void port_ipi(int core)
{
    (void)core;
}
#endif

/* Runs on each core: exception priorities, NVIC and SysTick are per core. */
static void __attribute__((noreturn)) core_start(void)
{
    exception_set_priority(SVCALL_EXCEPTION, PICO_LOWEST_EXCEPTION_PRIORITY);
    exception_set_priority(PENDSV_EXCEPTION, PICO_LOWEST_EXCEPTION_PRIORITY);
    exception_set_priority(SYSTICK_EXCEPTION, PICO_LOWEST_EXCEPTION_PRIORITY);

#if RTOS_NUM_CORES > 1
    uint irq = SIO_IRQ_PROC0 + port_core_id();
    multicore_fifo_drain();
    multicore_fifo_clear_irq();
    irq_set_exclusive_handler(irq, isr_ipi);
    irq_set_priority(irq, PICO_LOWEST_IRQ_PRIORITY);
    irq_set_enabled(irq, true);
#endif

    systick_hw->csr = 0;
    systick_hw->rvr = clock_get_hz(clk_sys) / RTOS_TICK_HZ - 1;
    systick_hw->cvr = 0;
    systick_hw->csr = SYST_CSR_CLKSOURCE | SYST_CSR_TICKINT | SYST_CSR_ENABLE;

    port_mpu_init();

    __asm volatile ("svc #0" ::: "memory");
    for (;;) {
    }
}

#if RTOS_NUM_CORES > 1
static void core1_entry(void)
{
    core_start();
}
#endif

void port_start(void)
{
#if RTOS_NUM_CORES > 1
    multicore_launch_core1(core1_entry);
#endif
    core_start();
}
