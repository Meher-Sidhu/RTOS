#include "port.h"

#include "hardware/clocks.h"
#include "hardware/exception.h"
#include "hardware/structs/scb.h"
#include "hardware/structs/systick.h"
#include "hardware/timer.h"
#include "os_internal.h"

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

void port_init(void)
{
    exception_set_priority(SVCALL_EXCEPTION, PICO_LOWEST_EXCEPTION_PRIORITY);
    exception_set_priority(PENDSV_EXCEPTION, PICO_LOWEST_EXCEPTION_PRIORITY);
    exception_set_priority(SYSTICK_EXCEPTION, PICO_LOWEST_EXCEPTION_PRIORITY);

    systick_hw->csr = 0;
    systick_hw->rvr = clock_get_hz(clk_sys) / RTOS_TICK_HZ - 1;
    systick_hw->cvr = 0;
    systick_hw->csr = SYST_CSR_CLKSOURCE | SYST_CSR_TICKINT | SYST_CSR_ENABLE;
}

void port_pend_switch(void)
{
    scb_hw->icsr = M0PLUS_ICSR_PENDSVSET_BITS;
}

void port_start_first_task(void)
{
    __asm volatile ("svc #0" ::: "memory");
    for (;;) {
    }
}

uint32_t port_time_us(void)
{
    return time_us_32();
}

void isr_systick(void)
{
    os_tick();
}
