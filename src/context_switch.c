/* Preemptive round-robin context switching for Cortex-M0+ (RP2040), GCC syntax.
   Single core only. Compiled only for the Pico build. */ 
#ifdef PICO_BUILD
#include "rtos.h"
#include "context_switch.h"

#define SYST_CSR  0xE000E010u
#define SYST_RVR  0xE000E014u
#define SYST_CVR  0xE000E018u
#define SCB_ICSR  0xE000ED04u
#define SCB_SHPR3 0xE000ED20u
#define ICSR_PENDSVSET (1u << 28)
volatile uint32_t switch_count = 0;

static uint64_t task_stack[MAX_TASKS][TASK_STACK_WORDS];
static Task *os_tasks[MAX_TASKS];
static uint32_t num_tasks = 0;

volatile uint32_t curr_task = 0;
volatile uint32_t next_task = 1;
volatile uint32_t PSP_array[MAX_TASKS];
volatile uint32_t svc_exc_return;

void OS_Init(void) { __asm volatile ("svc 0" ::: "memory"); }

/* assembly wrapper for SVC handler: finds the stack used, calls the C handler */
void __attribute__((naked)) isr_svcall(void)
{
    __asm volatile (
        ".syntax unified\n"
        "movs r0, #4\n"
        "mov  r1, lr\n"
        "tst  r0, r1\n"
        "beq  1f\n"
        "mrs  r0, psp\n"
        "b    2f\n"
        "1:\n"
        "mrs  r0, msp\n"
        "2:\n"
        "ldr  r2, =svc_exc_return\n"
        "mov  r1, lr\n"
        "str  r1, [r2]\n"
        "ldr  r3, =SVC_Handler_C\n"
        "blx  r3\n"
        "ldr  r2, =svc_exc_return\n"
        "ldr  r1, [r2]\n"
        "bx   r1\n"
        ".align 2\n"
        ".ltorg\n"
    );
}

void SVC_Handler_C(unsigned int *svc_args)
{
    uint8_t svc_number = ((uint8_t *)svc_args[6])[-2];
    switch (svc_number) {
        case 0:
            puts("SVC #0: OS Initialisation");
            OS_Start();
            break;
        default:
            puts("ERROR: Unknown SVC service number");
            printf("SVC number 0x%x\n", svc_number);
            while (1);
    }
}

void OS_Start(void)
{
    for (uint32_t i = 0; i < num_tasks; i++) {
        Task_Init(i, (uint32_t)os_tasks[i]->code & ~1u,
                  ((uint32_t)task_stack[i]) + sizeof(task_stack[i]) - 16*4,
                  TASK_LEVEL_UNPRIVILEGED);
    } 

    /* PendSV lowest priority, SysTick higher */
    HW32_REG(SCB_SHPR3) = (0xC0u << 16) | (0x40u << 24);

    curr_task = 0;
    next_task = (num_tasks > 1) ? 1 : 0;
    __asm volatile ("msr psp, %0" :: "r"((PSP_array[curr_task] & ~3u) + 8*4));
    svc_exc_return = 0xFFFFFFFDUL;   /* return to thread mode, use PSP */

    HW32_REG(SYST_RVR) = SYSTICK_RELOAD;
    HW32_REG(SYST_CVR) = 0;
    HW32_REG(SYST_CSR) = 7;          /* enable | tickint | processor clock */

    if (PSP_array[curr_task] & 1) {
        __asm volatile ("msr control, %0" :: "r"(0x3u));
    } else {
        __asm volatile ("msr control, %0" :: "r"(0x2u));
    }
    __asm volatile ("isb");
}

void Task_Init(uint32_t task_ID, uint32_t PC_value, uint32_t PSP_value, uint32_t Unprivileged)
{
    PSP_array[task_ID] = PSP_value | Unprivileged;
    HW32_REG(PSP_value + (14<<2)) = PC_value;      // stacked PC
    HW32_REG(PSP_value + (15<<2)) = 0x01000000;    // xPSR with Thumb bit, avoids faulting
}

/* Context switch */
void __attribute__((naked)) isr_pendsv(void)
{
    __asm volatile (
        ".syntax unified\n"
        "mrs  r0, psp\n"
        "subs r0, #32\n"
        "stmia r0!, {r4-r7}\n"
        "mov  r4, r8\n"
        "mov  r5, r9\n"
        "mov  r6, r10\n"
        "mov  r7, r11\n"
        "stmia r0!, {r4-r7}\n"
        "subs r0, #32\n"
        "mrs  r1, control\n"
        "movs r2, #1\n"
        "ands r1, r1, r2\n"
        "orrs r0, r0, r1\n"
        "ldr  r1, =curr_task\n"
        "ldr  r2, [r1]\n"
        "lsls r2, r2, #2\n"
        "ldr  r3, =PSP_array\n"
        "str  r0, [r3, r2]\n"

        /* next context */
        "ldr  r4, =next_task\n"
        "ldr  r4, [r4]\n"
        "str  r4, [r1]\n"
        "lsls r4, r4, #2\n"
        "ldr  r0, [r3, r4]\n"
        "movs r1, #1\n"
        "ands r1, r1, r0\n"
        "msr  control, r1\n"
        "movs r1, #3\n"
        "bics r0, r0, r1\n"
        "adds r0, #16\n"
        "ldmia r0!, {r4-r7}\n"
        "mov  r8, r4\n"
        "mov  r9, r5\n"
        "mov  r10, r6\n"
        "mov  r11, r7\n"
        "msr  psp, r0\n"
        "subs r0, #32\n"
        "ldmia r0!, {r4-r7}\n"
        "ldr  r0, =0xFFFFFFFD\n"
        "bx   r0\n"
        ".align 2\n"
        ".ltorg\n"
    );
}

// void isr_systick(void)
// {
//     next_task = (curr_task + 1) % num_tasks;
//     if (curr_task != next_task) {
//         switch_count++;   // for demo
//         HW32_REG(SCB_ICSR) = ICSR_PENDSVSET;
//     }
// }

// scheduler
void non_cooperative_context_switch(Stack *mainstack)
{
    num_tasks = 0;
    for (Task *p = mainstack->top; p > mainstack->base && num_tasks < MAX_TASKS; ) {
        --p;
        if (p->state == READY) os_tasks[num_tasks++] = p;
    }
    if (num_tasks == 0) return;
    OS_Init();
    printf("non_cooperative_context_switch(): %u tasks, SysTick preemption ON\n",
           (unsigned)num_tasks);
    while (1);   /* not reached */
}



// priority based scheduler isr 


#define PERIOD_TICKS 1000   /* 1000 SysTick calls = 1 s at 1 ms per tick */

void isr_systick(void)
{
    static uint32_t tick = 0;            /* position inside the current period */

    uint32_t remaining = PERIOD_TICKS;   /* ticks not yet handed out */
    uint32_t start     = 0;              /* where the current task's window begins */
    uint32_t chosen    = num_tasks - 1;

    /* os_tasks[0] = highest priority ... os_tasks[num_tasks-1] = lowest */
    for (uint32_t i = 0; i < num_tasks; i++) {
        /* half of what is left; the last task takes all of the remainder */
        uint32_t share = (i == num_tasks - 1) ? remaining : remaining / 2;

        if (tick < start + share) { chosen = i; break; }

        start     += share;
        remaining -= share;
    }

    if (++tick >= PERIOD_TICKS) tick = 0;

    next_task = chosen;
    if (curr_task != next_task) {
        switch_count++;
        HW32_REG(SCB_ICSR) = ICSR_PENDSVSET;
    }
}


#endif /* PICO_BUILD */