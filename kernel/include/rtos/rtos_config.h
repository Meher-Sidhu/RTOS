#ifndef RTOS_CONFIG_H
#define RTOS_CONFIG_H

#ifndef RTOS_MAX_TASKS
#define RTOS_MAX_TASKS     8
#endif

#ifndef RTOS_STACK_WORDS
#define RTOS_STACK_WORDS   256
#endif

#ifndef RTOS_TICK_HZ
#define RTOS_TICK_HZ       1000
#endif

#define RTOS_MAX_PRIORITY  31

#define RTOS_STACK_CANARY  0xDEADBEEFu

#endif
