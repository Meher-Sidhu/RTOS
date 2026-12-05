    .syntax unified
    .cpu cortex-m0plus
    .thumb

    .text
    .global isr_svcall
    .type   isr_svcall, %function
    .thumb_func
isr_svcall:
    movs    r0, #4
    mov     r1, lr
    tst     r0, r1
    beq     1f
    mrs     r0, psp
    b       2f
1:
    mrs     r0, msp
2:
    push    {r4, lr}
    bl      os_svc_dispatch
    pop     {r4, pc}

    .size   isr_svcall, . - isr_svcall
