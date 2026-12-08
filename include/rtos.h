#ifndef RTOS_H
#define RTOS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define CRASH_SIGNATURE 0xDEADEEEE
#define NUM_CORES 2

typedef enum state {
    RUNNING, READY, BLOCKED, FAULTED
} state;

typedef struct {
    int id;
    int priority;
    state state;
    void (*code)(void);
} Task;

typedef struct {
    Task* base;
    Task* top;
    int max;
} Stack;

/* ---- kernel (src/rtos_kernel.c) ---- */
int   count(Stack *stack);
void  initialise(Stack *stack, Task* start, int tasks);
bool  push(Stack *stack, Task value);
Task  pop(Stack *stack);
void  pushinorder(Stack *stack, Task task);
void  Create(int priority, void (*code)(void), Stack *stack);
void  Destroy(int ID, Stack *stack);
void  suspend(int ID, Stack *stack);
void  unsuspend(int ID, Stack *stack);
void  print(Stack *stack);
void  cooperative_context_switch(Stack *stack, Stack *fault_stack);
void  fault_handler(void);
bool  yield(Task* task, Stack *stack);
void  non_cooperative_context_switch(Stack *mainstack);

#endif
