#ifndef CONTEXT_SWITCH_H
#define CONTEXT_SWITCH_H

#include <stdint.h>

/* Preemptive round-robin port for Cortex-M0+ (RP2040), single core. */
#define MAX_TASKS                 4
#define TASK_STACK_WORDS          256            /* uint64_t => 8-byte aligned */
#define TASK_LEVEL_PRIVILEGED     0u
#define TASK_LEVEL_UNPRIVILEGED   1u
#define SYSTICK_RELOAD            (125000u - 1u) /* 1 ms @ 125 MHz */
extern volatile uint32_t switch_count; // for demo

#define HW32_REG(addr) (*((volatile uint32_t *)(addr)))

void Task_Init(uint32_t task_ID, uint32_t PC_value, uint32_t PSP_value, uint32_t Unprivileged);
void OS_Init(void);                 /* issues SVC #0 */
void OS_Start(void);
void SVC_Handler_C(unsigned int *svc_args);

#endif
