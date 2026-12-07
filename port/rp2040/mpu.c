#include "port.h"

#include "hardware/structs/mpu.h"
#include "os_internal.h"

/* MPU layout (RTOS_MPU). A higher-numbered region wins where regions
 * overlap. Privileged code gets the default memory map wherever no region
 * applies (PRIVDEFENA); unprivileged code only what is listed.
 *
 *  #  area                       privileged  unprivileged
 *  0  XIP flash, 16 MB           read/exec   read/exec
 *  1  boot ROM, 16 KB            read/write* read/exec
 *  2  SRAM incl. scratch, 512 KB read/write  read/write (exec unless RTOS_MPU_SRAM_XN)
 *  3  kernel block               read/write  none; subregions past its end off
 *  4  kernel public page, 256 B  read/write  read only
 *  5  running task's stack       read/write  read/write
 *  6  SIO, 512 B                 read/write  read/write; spinlocks off
 *  7  running task's grant       read/write  read/write (if it has one)
 *
 * Regions 5 and 7 change on every context switch (port_mpu_switch).
 *
 * (*) The ROM ignores writes, but TinyUSB's USB interrupt stores through a
 * NULL endpoint-control pointer for endpoint 0 (rp2040_usb.c). Making the
 * ROM read-only to privileged code turned that into a HardFault in an
 * interrupt, which halts the core and drops USB.
 *
 * There is no MPU guard at the bottom of a stack. On the M0+, a fault while
 * stacking the HardFault frame locks the core up, and a push into a guard
 * would put that frame in the guard too. Instead the canary words at the
 * bottom of the stack catch a slow overflow at the next tick or system call,
 * which the kernel contains to the task. A push past the bottom still
 * faults (the next stack down is in region 3), but locks up: the core stops
 * rather than corrupting another task. */

#define XIP_BASE_ADDR   0x10000000u
#define ROM_BASE_ADDR   0x00000000u
#define SRAM_BASE_ADDR  0x20000000u
#define SIO_BASE_ADDR   0xd0000000u
#define SRAM_END_ADDR   0x20042000u /* SRAM0-5 */

extern char __rtos_kernel_region_size[]; /* an absolute symbol: its address is the size */

static uint32_t log2_u32(uint32_t v)
{
    return 31u - (uint32_t)__builtin_clz(v);
}

#if RTOS_MPU
static void set_region(uint32_t n, uint32_t base, uint32_t rasr)
{
    mpu_hw->rbar = base | M0PLUS_MPU_RBAR_VALID_BITS | n;
    mpu_hw->rasr = rasr;
}
#endif

void port_mpu_init(void)
{
#if RTOS_MPU
    uint32_t kbase = (uint32_t)(uintptr_t)__rtos_kernel_start;
    uint32_t ksize = (uint32_t)(uintptr_t)__rtos_kernel_region_size;
    uint32_t kused = (uint32_t)(__rtos_kernel_end - __rtos_kernel_start);
    uint32_t used_subregions = kused / (ksize / 8u); /* the linker pads to whole subregions */
    uint32_t kernel_srd = (0xffu << used_subregions) & 0xffu;

    mpu_hw->ctrl = 0;
    set_region(0, XIP_BASE_ADDR, PORT_MPU_RASR(24, PORT_MPU_AP_RO, false, 0));
    set_region(1, ROM_BASE_ADDR, PORT_MPU_RASR(14, PORT_MPU_AP_USER_RO, false, 0));
    set_region(2, SRAM_BASE_ADDR, PORT_MPU_RASR(19, PORT_MPU_AP_FULL, RTOS_MPU_SRAM_XN, 0));
    set_region(3, kbase, PORT_MPU_RASR(log2_u32(ksize), PORT_MPU_AP_PRIV_RW, true, kernel_srd));
    set_region(4, (uint32_t)(uintptr_t)__rtos_kernel_public_start,
               PORT_MPU_RASR(8, PORT_MPU_AP_USER_RO, true, 0));
    set_region(5, 0, 0);
    /* SIO: CPUID, GPIO, FIFO, divider and interpolators in 0x000-0x0ff;
     * spinlocks (0x100-0x17f) hidden in 64-byte subregions 4-7. */
    set_region(6, SIO_BASE_ADDR, PORT_MPU_RASR(9, PORT_MPU_AP_FULL, true, 0xf0u));
    set_region(7, 0, 0);
    mpu_hw->ctrl = M0PLUS_MPU_CTRL_PRIVDEFENA_BITS | M0PLUS_MPU_CTRL_ENABLE_BITS;
    __asm volatile ("dsb\n isb" ::: "memory");
#endif
}

/* Memory an unprivileged task can reach itself, per the table above. */
static bool user_access(const tcb_t *t, const void *p, uint32_t len, bool write)
{
    if (!task_is_unprivileged(t)) {
        return true;
    }
    if (p == NULL || len == 0) {
        return false;
    }
    uint64_t a = (uintptr_t)p;
    uint64_t end = a + len;
#define WITHIN(lo, hi) (a >= (uint64_t)(lo) && end <= (uint64_t)(hi))
    /* Its own stack above the canary words. */
    uint64_t stack = (uintptr_t)t->stack;
    if (WITHIN(stack + RTOS_STACK_GUARD_WORDS * 4u, stack + RTOS_STACK_BYTES)) {
        return true;
    }
    /* Its grant. */
    if (t->mpu_grant_rasr != 0) {
        uint64_t gbase = t->mpu_grant_rbar & ~0xffu;
        if (WITHIN(gbase, gbase + (2ull << ((t->mpu_grant_rasr >> 1) & 0x1fu)))) {
            return true;
        }
    }
    /* SRAM outside the kernel block. */
    uint64_t kstart = (uintptr_t)__rtos_kernel_start;
    uint64_t kend = (uintptr_t)__rtos_kernel_end;
    if (WITHIN(SRAM_BASE_ADDR, SRAM_END_ADDR) && (end <= kstart || a >= kend)) {
        return true;
    }
    if (write) {
        return false;
    }
    /* Read-only: flash, boot ROM, the public page. */
    return WITHIN(XIP_BASE_ADDR, XIP_BASE_ADDR + (1u << 24)) || end <= ROM_BASE_ADDR + (1u << 14) /* starts at 0 */ ||
           WITHIN((uintptr_t)__rtos_kernel_public_start, (uintptr_t)__rtos_kernel_public_end);
#undef WITHIN
}

bool port_user_writable(const tcb_t *t, const void *p, uint32_t len)
{
    return user_access(t, p, len, true);
}

bool port_user_readable(const tcb_t *t, const void *p, uint32_t len)
{
    return user_access(t, p, len, false);
}

void port_mpu_task_init(tcb_t *t, uintptr_t grant_base, uint8_t grant_size_log2)
{
    t->mpu_stack_rbar = (uint32_t)(uintptr_t)t->stack | M0PLUS_MPU_RBAR_VALID_BITS | PORT_MPU_REGION_STACK;
    t->mpu_stack_rasr = PORT_MPU_RASR(log2_u32(RTOS_STACK_BYTES), PORT_MPU_AP_FULL, true, 0);
    t->mpu_grant_rbar = (uint32_t)grant_base | M0PLUS_MPU_RBAR_VALID_BITS | PORT_MPU_REGION_GRANT;
    t->mpu_grant_rasr = grant_size_log2 ? PORT_MPU_RASR(grant_size_log2, PORT_MPU_AP_FULL, true, 0) : 0;
}
