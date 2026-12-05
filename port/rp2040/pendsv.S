    .syntax unified
    .cpu cortex-m0plus
    .thumb

    .equ TCB_OFFSET_SP,      0
    .equ TCB_OFFSET_CONTROL, 4

    .text
    .global isr_pendsv
    .type   isr_pendsv, %function
    .thumb_func
isr_pendsv:
    ldr     r3, =os_curr_tcb
    ldr     r2, [r3]
    cmp     r2, #0
    beq     restore

    mrs     r0, psp
    subs    r0, #32
    str     r0, [r2, #TCB_OFFSET_SP]
    stmia   r0!, {r4-r7}
    mov     r4, r8
    mov     r5, r9
    mov     r6, r10
    mov     r7, r11
    stmia   r0!, {r4-r7}

restore:
    ldr     r1, =os_next_tcb
    ldr     r2, [r1]
    str     r2, [r3]

    ldr     r0, [r2, #TCB_OFFSET_CONTROL]
    msr     control, r0
    isb

    ldr     r0, [r2, #TCB_OFFSET_SP]
    adds    r0, #16
    ldmia   r0!, {r4-r7}
    mov     r8, r4
    mov     r9, r5
    mov     r10, r6
    mov     r11, r7
    msr     psp, r0
    subs    r0, #32
    ldmia   r0!, {r4-r7}

    ldr     r0, =0xFFFFFFFD
    bx      r0

    .size   isr_pendsv, . - isr_pendsv
    .ltorg
