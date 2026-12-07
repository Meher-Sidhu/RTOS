    .syntax unified
    .cpu cortex-m0plus
    .thumb

// os_fault() contains the fault to the task and returns, or never returns
    .text
    .global isr_hardfault
    .type   isr_hardfault, %function
    .thumb_func
isr_hardfault:
    mov     r1, lr
    movs    r0, #4
    tst     r0, r1
    beq     1f
    mrs     r0, psp
    b       2f
1:
    mrs     r0, msp
2:
    ldr     r2, =os_fault
    bx      r2
    .size   isr_hardfault, . - isr_hardfault
    .ltorg

// Fatal fault halt, r0 = frame; tools/emu/run.mjs watches this address
    .global os_fatal_halt
    .type   os_fatal_halt, %function
    .thumb_func
os_fatal_halt:
    b       os_fatal_halt
    .size   os_fatal_halt, . - os_fatal_halt
