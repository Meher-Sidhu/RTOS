#include <stdio.h>
#include "pico/stdlib.h"
#include "os.h"
#include "task_api.h"

#define TEST_TICKS     300
#define PRINT_EVERY    20

extern uint32_t reg_stress(uint32_t seed);

static volatile uint32_t worker_count[3];
static volatile uint32_t worker_errors;
static volatile uint32_t yield_count;
static volatile int short_lived_done;
static volatile int created_from_task_ran;
static int worker_ids[3];

static void worker(void *arg)
{
    uint32_t n = (uint32_t)arg;
    uint32_t seed = 0x11110000u * (n + 1);

    for (;;) {
        if (reg_stress(seed) != 0) {
            worker_errors++;
        }
        worker_count[n]++;
        if (worker_count[n] % PRINT_EVERY == 0) {
            printf("W%lu %lu (tick %lu)\n", (unsigned long)n, (unsigned long)worker_count[n],
                   (unsigned long)os_ticks());
        }
    }
}

static void yielder(void *arg)
{
    (void)arg;
    for (;;) {
        yield_count++;
        task_yield();
    }
}

static void short_lived(void *arg)
{
    (void)arg;
    printf("short-lived task %d exiting\n", task_self());
    short_lived_done = 1;
}

static void created_from_task(void *arg)
{
    (void)arg;
    created_from_task_ran = 1;
}

static void monitor(void *arg)
{
    (void)arg;
    printf("monitor: running as task %d\n", task_self());

    while (!short_lived_done) {
        task_yield();
    }

    int id = task_create(created_from_task, NULL, 1);
    printf("monitor: created task %d from a task\n", id);

    while (os_ticks() < TEST_TICKS) {
        task_yield();
    }

    const char *fail = NULL;
    if (id < 0)                        fail = "task_create from task failed";
    else if (!created_from_task_ran)   fail = "task created from task never ran";
    else if (worker_errors != 0)       fail = "register corruption detected";
    else if (yield_count == 0)         fail = "yielder never ran";
    uint32_t lo = UINT32_MAX, hi = 0;
    for (int i = 0; i < 3 && !fail; i++) {
        if (worker_count[i] == 0)                    fail = "a worker never ran";
        if (task_state(worker_ids[i]) == TASK_FAULTED) fail = "a worker overflowed its stack";
        lo = worker_count[i] < lo ? worker_count[i] : lo;
        hi = worker_count[i] > hi ? worker_count[i] : hi;
    }
    /* Equal-priority workers share the CPUs evenly, on one core or two. */
    if (!fail && hi > lo + lo / 5)     fail = "equal-priority workers got unequal CPU time";

    printf("counts: W0=%lu W1=%lu W2=%lu yields=%lu errors=%lu\n",
           (unsigned long)worker_count[0], (unsigned long)worker_count[1],
           (unsigned long)worker_count[2], (unsigned long)yield_count,
           (unsigned long)worker_errors);
    if (fail) {
        printf("RTOS_TEST FAIL %s\n", fail);
    } else {
        printf("RTOS_TEST PASS\n");
    }
    for (;;) {
        task_yield();
    }
}

int main(void)
{
    stdio_init_all();
    printf("\ncontext switch demo\n");

    os_init();
    for (int i = 0; i < 3; i++) {
        worker_ids[i] = task_create(worker, (void *)(uintptr_t)i, 1);
    }
    task_create(yielder, NULL, 1);
    task_create(short_lived, NULL, 1);
    task_create(monitor, NULL, 1);
    os_start();
}
