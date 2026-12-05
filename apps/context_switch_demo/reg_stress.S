    .syntax unified
    .cpu cortex-m0plus
    .thumb

    .equ LOOPS, 20000

    .text
    .global reg_stress
    .type   reg_stress, %function
    .thumb_func
reg_stress:
    push    {r4-r7, lr}
    mov     r1, r8
    mov     r2, r9
    mov     r3, r10
    mov     r4, r11
    push    {r1-r4}
    push    {r0}

    adds    r0, #8
    mov     r8, r0
    adds    r0, #1
    mov     r9, r0
    adds    r0, #1
    mov     r10, r0
    adds    r0, #1
    mov     r11, r0
    adds    r0, #1
    mov     r12, r0

    ldr     r0, [sp]
    adds    r1, r0, #1
    adds    r2, r0, #2
    adds    r3, r0, #3
    adds    r4, r0, #4
    adds    r5, r0, #5
    adds    r6, r0, #6
    adds    r7, r0, #7

    ldr     r0, =LOOPS
1:  subs    r0, #1
    bne     1b

    ldr     r0, [sp]
    adds    r0, #1
    cmp     r1, r0
    bne     fail
    adds    r0, #1
    cmp     r2, r0
    bne     fail
    adds    r0, #1
    cmp     r3, r0
    bne     fail
    adds    r0, #1
    cmp     r4, r0
    bne     fail
    adds    r0, #1
    cmp     r5, r0
    bne     fail
    adds    r0, #1
    cmp     r6, r0
    bne     fail
    adds    r0, #1
    cmp     r7, r0
    bne     fail
    adds    r0, #1
    cmp     r0, r8
    bne     fail
    adds    r0, #1
    cmp     r0, r9
    bne     fail
    adds    r0, #1
    cmp     r0, r10
    bne     fail
    adds    r0, #1
    cmp     r0, r11
    bne     fail
    adds    r0, #1
    cmp     r0, r12
    bne     fail
    movs    r0, #0
    b       done
fail:
    movs    r0, #1
done:
    add     sp, #4
    pop     {r1-r4}
    mov     r8, r1
    mov     r9, r2
    mov     r10, r3
    mov     r11, r4
    pop     {r4-r7, pc}

    .size   reg_stress, . - reg_stress
    .ltorg
