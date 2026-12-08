#include "rtos.h"
#ifdef PICO_BUILD
#include "pico/stdlib.h"
#define RUN_FOREVER 1   /* preemptive tasks must never return */
#else
#define RUN_FOREVER 0
#endif

static void delay(void) { for (volatile int i = 0; i < 2000000; i++); }

// code functions
void code1 (void) { do { printf ("This is code for task 1, priority 1\n"); if (RUN_FOREVER) delay(); } while (RUN_FOREVER); }
void code2 (void) { do { printf ("This is code for task 2, priority 2\n"); if (RUN_FOREVER) delay(); } while (RUN_FOREVER); }
void code3 (void) { do { printf ("This is code for task 3, priority 3\n"); if (RUN_FOREVER) delay(); } while (RUN_FOREVER); }

int main (void) {
#ifdef PICO_BUILD
    stdio_init_all();
    sleep_ms(2000); /* let USB serial enumerate */
#endif
    Stack task_list;
    int max_task = 10;
    Task arr[max_task];
    initialise(&task_list,arr,max_task);

    // creation of tasks
    Create( 1 ,code1 , &task_list );
    Create( 3 ,code3 , &task_list );
    Create( 2 ,code2 , &task_list );

    print(&task_list);
    printf(" second last to top id %d\n",(task_list.top - 1)->id);
    printf("base id %d\n",(task_list.base)->id);

    Destroy(3,&task_list);
    print(&task_list);

    suspend(1,&task_list);
    Task task = pop(&task_list);
    printf("state %d\n",task.state);
    push(&task_list,task);

    unsuspend(1,&task_list);
    Task task2 = pop(&task_list);
    printf("state %d\n",task2.state);
    push(&task_list,task2);

    print(&task_list);

#ifdef PICO_BUILD
    non_cooperative_context_switch(&task_list);   /* never returns */
#else
    Stack fault_stack;
    Task fault_arr[max_task];
    initialise(&fault_stack, fault_arr, max_task);
    cooperative_context_switch(&task_list, &fault_stack);
    printf("faulted tasks: %d\n", count(&fault_stack));
#endif
    return 0;
}
