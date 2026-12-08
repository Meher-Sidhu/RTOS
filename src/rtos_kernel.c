#include "rtos.h"

#ifdef PICO_BUILD
#include "pico/stdlib.h"
#include "hardware/exception.h"
#include "hardware/structs/watchdog.h"
#include "hardware/watchdog.h"
#endif

int ID = 0;

int count(Stack *stack) {
    return (int)(stack->top - stack->base);
}

void initialise(Stack *stack, Task* start, int tasks){
    stack->base = start;
    stack->top = stack->base;
    stack->max = tasks*sizeof(Task); // Number of bytes in the stack
    return;
}

bool push( Stack *stack, Task value ){
    if ( (size_t)((stack->top - stack->base) + 1)*sizeof(Task) > (size_t)stack->max ) {
        printf("Stack is full\n");
        return false;
    }
    *((stack->top)++) = value;
    return true;
}

Task pop( Stack *stack){
    if ( stack->top == stack-> base){
        printf("stack is empty\n");
        Task dummy = {0};
        dummy.id = -1;
        return dummy;
    }
    Task value = *(stack->top - 1);
    --(stack->top);
    return value;
}

void pushinorder(Stack *stack, Task task) {
    if (stack->top == stack-> base) {
        push(stack, task);
        return;
    }

    Stack stack2;
    Task arr[(stack->max)/sizeof(Task)];
    initialise(&stack2, arr, (stack->max)/sizeof(Task));
    bool inserted = false;
    while(count(stack)>0) {
        Task task2 = pop(stack);
        if (task2.priority < task.priority) {
            push(stack,task);
            push(stack, task2);
            inserted = true;
            break;
        }
        else {
            push(&stack2,task2);
        }
    }
    if (!inserted) {            // new task has the lowest priority number: goes on top
        push(stack, task);
    }
    while(count(&stack2)>0) {
        push(stack,pop(&stack2));
    }
}

void Create(int priority, void (*code)(void), Stack *stack) {
    Task task;
    task.priority = priority;
    task.code = code;
    task.state = READY;
    task.id = ++ID;
    pushinorder(stack,task);
}

void Destroy(int ID, Stack *stack) {
    Task arr[(stack->max)/sizeof(Task)];
    Stack stack2;
    initialise(&stack2, arr, (stack->max)/sizeof(Task));
    while(count(stack)>0) {
        Task task = pop(stack);
        printf("task id is %d\n", task.id);
        if (task.id == ID) {
            break;
        }
        push(&stack2,task);
    }
    while(count(&stack2)>0) {
        push(stack,pop(&stack2));
    }
}

void suspend (int ID, Stack *stack) {
    Stack stack2;
    Task arr[(stack->max)/sizeof(Task)];
    initialise(&stack2, arr, (stack->max)/sizeof(Task));
    while(count(stack)>0) {
        Task task = pop(stack);
        if (task.id == ID) {
            task.state = BLOCKED;
            push(stack,task);
            break;
        }
        else {
            push(&stack2,task);
        }
    }
    while(count(&stack2)>0) {
        push(stack,pop(&stack2));
    }
}

void unsuspend (int ID, Stack *stack) {
    Stack stack2;
    Task arr[(stack->max)/sizeof(Task)];
    initialise(&stack2, arr, (stack->max)/sizeof(Task));
    while(count(stack)>0) {
        Task task = pop(stack);
        if (task.id == ID) {
            task.state = READY;
            push(stack,task);
            break;
        }
        else {
            push(&stack2,task);
        }
    }
    while(count(&stack2)>0) {
        push(stack,pop(&stack2));
    }
}

void print (Stack *stack) {
    if (stack->top == stack-> base) {
        printf("Stack is empty\n");
    }
    else {
        Task* ptr = (stack->base);
        for (int i = 1; i <= (count(stack)); i++) {
            Task t = *ptr;
            printf ("Task ID: %d Task State: %d,Task priority: %d\n", t.id,t.state,t.priority);
            ptr++;
        }
    }
}

void fault_handler(void) {
#ifdef PICO_BUILD
    watchdog_hw->scratch[0] = CRASH_SIGNATURE;
    watchdog_reboot(0,0,0);
#endif
}

/* Runs every READY task once, highest priority (top of stack) first.
   Faulted tasks are pushed onto the caller-supplied fault_stack. */
void cooperative_context_switch(Stack *stack, Stack *fault_stack) {
    int num = count(stack);
    Task *ptr = stack->top;
#ifdef PICO_BUILD
    exception_set_exclusive_handler(HARDFAULT_EXCEPTION, fault_handler);
#endif
    for (int index = 1; index <= num; index++) {
        --ptr; // it now points to top most task
        if (ptr->state != READY) {
            continue; // BLOCKED / FAULTED tasks are skipped
        }
        ptr->state = RUNNING;

        int hardfault_check = 0;
#ifdef PICO_BUILD
        if (watchdog_hw->scratch[0] == CRASH_SIGNATURE) {
            hardfault_check = -1;
            watchdog_hw->scratch[0] = 0;
        }
#endif
        if (hardfault_check == -1) {
            ptr->state = FAULTED;
            push(fault_stack, *ptr);
            continue;
        }

        ptr->code();
        ptr->state = READY;
    }
}

bool yield(Task* task, Stack *stack) {
    suspend(task->id, stack);
    return true;
}

#ifndef PICO_BUILD
/* On the host there is no timer-interrupt port; the preemptive scheduler is Pico-only. */
void non_cooperative_context_switch(Stack *mainstack) {
    (void)mainstack;
    printf("Preemptive switching is only available in the Pico build (-DRTOS_PICO=ON)\n");
}
#endif
