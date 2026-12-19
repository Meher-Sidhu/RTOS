#include "rtos.h"
#ifdef PICO_BUILD
#include "pico/stdlib.h"
#endif

static void delay(void) { for (volatile int i = 0; i < 20000; i++); }

// code functions for cooperative 
void code1 (void)  { printf ("This is code for task 1, priority 1\n"); }
void code2 (void) { printf ("This Sis code for task 2, priority 2\n"); }
void code3 (void)  { printf ("This is code for task 3, priority 3\n"); }

// for non cooperative context switching demo 
#ifdef PICO_BUILD
#include "context_switch.h"
#include "hardware/sync.h"

static void demo_task(int n, int delay_amt)
{
    unsigned step = 0;
    for (;;) {
        printf("[task %d] step %u START | core %u | switches %lu\n",
               n, step, (unsigned)get_core_num(), (unsigned long)switch_count);
        sleep_ms(delay_amt);   /* long busy loop: never yields, never sleeps */
        printf("[task %d] step %u END   | core %u | switches %lu\n",
               n, step, (unsigned)get_core_num(), (unsigned long)switch_count);
        step++;
    }
}
static void d1(void) { demo_task(1,30); }
static void d2(void) { demo_task(2,30); }
static void d3(void) { demo_task(3,30); }

static void run_preemptive_demo(void)
{
    static Task arr[MAX_TASKS];
    static Stack list;
    initialise(&list, arr, MAX_TASKS);
    Create(1, d1, &list);
    Create(2, d2, &list);
    Create(3, d3, &list);
    printf("\n=== PREEMPTIVE DEMO: 3 tasks, 1 core ===\n");
    non_cooperative_context_switch(&list);   /* never returns */
}
#endif
/////


int main (void) {

    printf("RUN_FOREVER = %d\n");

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

    //Destroy(3,&task_list);
    //print(&task_list);

    suspend(1,&task_list);
    Task task = pop(&task_list);
    printf("state %d\n",task.state);
    push(&task_list,task);

    unsuspend(1,&task_list);
    Task task2 = pop(&task_list);
    printf("state %d\n",task2.state);
    push(&task_list,task2);

    print(&task_list);

    Stack fault_stack;
    Task fault_arr[max_task];
    initialise(&fault_stack, fault_arr, max_task);
    printf("\n=== COOPERATIVE DEMO ===\n");
    cooperative_context_switch(&task_list, &fault_stack);
    printf("faulted tasks: %d\n", count(&fault_stack));


#ifdef PICO_BUILD
    run_preemptive_demo();
    printf("ERROR: preemptive scheduler did NOT start (run_preemptive_demo returned)\n");
    while (1) { sleep_ms(1000); printf("preemptive demo failed to run\n"); }
#endif
    return 0;

}


// int main(void) {
//     stdio_init_all();
//     while (1) {
//         printf("hello\n");
//         sleep_ms(500);
//     }
// }

