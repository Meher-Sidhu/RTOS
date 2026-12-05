    .syntax unified
    .cpu cortex-m0plus
    .thumb

    .equ TCB_OFFSET_SP,      0
    .equ TCB_OFFSET_CONTROL, 4
    .equ SIO_CPUID,          0xd0000000

/* Saves r4-r11 of the outgoing task below its hardware frame on the PSP, lets
 * os_switch_context() record it and return the incoming TCB, then restores
 * that task. The outgoing task's on_cpu flag is cleared only after its
 * registers are in memory, so the other core cannot resume it half-saved. */
    .text
    .global isr_pendsv
    .type   isr_pendsv, %function
    .thumb_func
isr_pendsv:
    ldr     r2, =SIO_CPUID
    ldr     r2, [r2]
    lsls    r2, r2, #2
    ldr     r3, =os_curr_tcb
    ldr     r3, [r3, r2]
    movs    r0, #0
    cmp     r3, #0
    beq     switch

    mrs     r0, psp
    subs    r0, #32
    stmia   r0!, {r4-r7}
    mov     r4, r8
    mov     r5, r9
    mov     r6, r10
    mov     r7, r11
    stmia   r0!, {r4-r7}
    subs    r0, #32

switch:
    bl      os_switch_context

    ldr     r1, [r0, #TCB_OFFSET_CONTROL]
    msr     control, r1
    isb

    ldr     r1, [r0, #TCB_OFFSET_SP]
    adds    r1, #16
    ldmia   r1!, {r4-r7}
    mov     r8, r4
    mov     r9, r5
    mov     r10, r6
    mov     r11, r7
    msr     psp, r1
    subs    r1, #32
    ldmia   r1!, {r4-r7}

    ldr     r0, =0xFFFFFFFD
    bx      r0

    .size   isr_pendsv, . - isr_pendsv
    .ltorg
