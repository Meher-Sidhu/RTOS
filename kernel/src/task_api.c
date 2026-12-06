#include "task_api.h"

#include <stddef.h>
#include <string.h>
#include "os.h"
#include "os_internal.h"
#include "port.h"
#include "sched.h"

tcb_t task_table[RTOS_MAX_TASKS] KERNEL_DATA;
_Static_assert(RTOS_STACK_GUARD_WORDS > 0 && RTOS_STACK_GUARD_WORDS < RTOS_STACK_WORDS / 4,
               "stack guard must be a small part of the stack");

static uint32_t task_stacks[RTOS_MAX_TASKS][RTOS_STACK_WORDS] KERNEL_STACKS
    __attribute__((aligned(RTOS_STACK_BYTES)));
volatile uint32_t task_set_generation KERNEL_DATA;

static void idle_task(void *arg)
{
    (void)arg;
    for (;;) {
        __asm volatile ("wfi");
    }
}

static void task_exit_trampoline(void)
{
    task_exit();
}

void task_table_init(void)
{
    static const char *const idle_names[] = { "idle0", "idle1" };

    memset(task_table, 0, sizeof task_table);
    for (int i = 0; i < RTOS_MAX_TASKS; i++) {
        task_table[i].id = i;
        task_table[i].state = TASK_UNUSED;
    }
    task_set_generation = 0;
    /* Free slots are taken lowest first, so idle task c lands in slot c. */
    for (int c = 0; c < RTOS_NUM_CORES; c++) {
        task_attr_t idle_attr = { .name = idle_names[c], .priority = 0, .affinity = TASK_CORE(c),
                                  .flags = TASK_PRIVILEGED };
        task_create_internal(idle_task, NULL, &idle_attr, NULL);
    }
}

tcb_t *task_from_sp(uint32_t sp)
{
    /* sp - 1: an empty stack's sp is one past its top. */
    uintptr_t base = (uintptr_t)task_stacks;
    uintptr_t off = (uintptr_t)sp - 1u - base;
    if ((uintptr_t)sp <= base || off >= sizeof task_stacks) {
        return NULL;
    }
    return &task_table[off / sizeof task_stacks[0]];
}

/* A grant is an MPU region: a power of two of at least 256 bytes, aligned to
 * its size. It outranks the kernel's own regions, so it must stay clear of
 * the kernel block, and only privileged code may hand one out. */
static bool grant_ok(const task_attr_t *attr, bool by_unprivileged)
{
    if (attr->grant_size_log2 == 0) {
        return attr->grant_base == 0;
    }
    if (by_unprivileged || attr->grant_size_log2 < 8 || attr->grant_size_log2 > 31) {
        return false;
    }
    uint64_t size = 1ull << attr->grant_size_log2;
    uint64_t base = attr->grant_base;
    uint64_t kstart = (uintptr_t)__rtos_kernel_start;
    uint64_t kend = (uintptr_t)__rtos_kernel_end;
    return (base & (size - 1)) == 0 && (base + size <= kstart || base >= kend);
}

/* Copy a task name, checking each byte an unprivileged creator passed. */
static bool copy_name(char *dst, const char *src, const tcb_t *creator)
{
    int i = 0;
    for (; i < TASK_NAME_LEN - 1; i++) {
        if (creator != NULL && !port_user_readable(creator, &src[i], 1)) {
            return false;
        }
        if ((dst[i] = src[i]) == '\0') {
            return true;
        }
    }
    dst[i] = '\0';
    return true;
}

int task_create_internal(task_entry_t entry, void *arg, const task_attr_t *attr, const tcb_t *creator)
{
    bool by_unprivileged = creator != NULL && task_is_unprivileged(creator);
    if (entry == NULL || attr == NULL || attr->priority < 0 || attr->priority > RTOS_MAX_PRIORITY) {
        return -1;
    }
    if ((attr->flags & ~(TASK_PRIVILEGED | TASK_UNPRIVILEGED)) != 0 ||
        (attr->flags & TASK_PRIVILEGED && attr->flags & TASK_UNPRIVILEGED) ||
        (by_unprivileged && attr->flags & TASK_PRIVILEGED)) {
        return -1;
    }
    if (!grant_ok(attr, by_unprivileged)) {
        return -1;
    }
    bool unprivileged = by_unprivileged || (attr->flags & TASK_UNPRIVILEGED) ||
                        (!RTOS_TASKS_PRIVILEGED && !(attr->flags & TASK_PRIVILEGED));
    uint32_t affinity = attr->affinity == TASK_ANY_CORE ? CORE_MASK_ALL : attr->affinity;
    if ((affinity & ~CORE_MASK_ALL) != 0) {
        return -1;
    }
    for (int i = 0; i < RTOS_MAX_TASKS; i++) {
        tcb_t *t = &task_table[i];
        /* An exited task's slot is reused only once its core has saved it
         * and left its stack. */
        if (t->state != TASK_UNUSED || t->on_cpu) {
            continue;
        }
        if (attr->name == NULL) {
            t->name = NULL;
        } else if (copy_name(t->name_buf, attr->name, by_unprivileged ? creator : NULL)) {
            t->name = t->name_buf;
        } else {
            return -1;
        }
        t->priority = attr->priority;
        t->eff_priority = attr->priority;
        t->entry = entry;
        t->arg = arg;
        t->period = attr->period;
        t->rel_deadline = attr->deadline ? attr->deadline : attr->period;
        t->next_release = os_started ? os_ticks() : 0;
        t->abs_deadline = t->rel_deadline ? deadline_at(t->next_release, t->rel_deadline)
                                          : TASK_NO_DEADLINE;
        t->wake_tick = 0;
        t->jobs_skipped = 0;
        t->sched_next = NULL;
        t->sched_prev = NULL;
        t->sleep_next = NULL;
        t->sched_key = 0;
        t->wait_q = NULL;
        t->wait_next = NULL;
        t->wait_frame = NULL;
        t->wait_mutex = NULL;
        t->held = NULL;
        t->donor = NULL;
        t->fault_pc = 0;
        t->affinity = affinity;
        t->core = -1;
        t->control = unprivileged ? CONTROL_UNPRIVILEGED : CONTROL_PRIVILEGED;
        t->stack = task_stacks[i];
        for (int g = 0; g < RTOS_STACK_GUARD_WORDS; g++) {
            t->stack[g] = RTOS_STACK_CANARY;
        }
        port_mpu_task_init(t, attr->grant_base, attr->grant_size_log2);
        t->sp = port_init_stack(&t->stack[RTOS_STACK_WORDS], entry, arg, task_exit_trampoline);
        task_set_generation++;
        task_make_ready(t);
        return i;
    }
    return -1;
}

void task_exit_internal(tcb_t *t)
{
    if (t == NULL || task_is_idle(t)) {
        return;
    }
    t->state = TASK_UNUSED;
    sched_remove(t);
    sync_task_gone(t);
    task_set_generation++;
}

int task_create_ex(task_entry_t entry, void *arg, const task_attr_t *attr)
{
    if (!os_started) {
        return task_create_internal(entry, arg, attr, NULL);
    }
    register uint32_t r0 __asm("r0") = (uint32_t)entry;
    register uint32_t r1 __asm("r1") = (uint32_t)arg;
    register uint32_t r2 __asm("r2") = (uint32_t)attr;
    __asm volatile ("svc #3"
                    : "+r"(r0)
                    : "r"(r1), "r"(r2)
                    : "memory");
    return (int)r0;
}

int task_create(task_entry_t entry, void *arg, int priority)
{
    task_attr_t attr = { .name = NULL, .priority = priority };
    return task_create_ex(entry, arg, &attr);
}

void task_yield(void)
{
    __asm volatile ("svc #1" ::: "memory");
}

void task_exit(void)
{
    __asm volatile ("svc #2" ::: "memory");
    for (;;) {
    }
}

void task_sleep(uint32_t ticks)
{
    register uint32_t r0 __asm("r0") = ticks;
    __asm volatile ("svc #4" : "+r"(r0) : : "memory");
}

void task_wait_next_period(void)
{
    __asm volatile ("svc #5" ::: "memory");
}

/* The id comes from the TCB's position, not its fields: unprivileged tasks
 * will not be able to read kernel memory. */
int task_self(void)
{
    tcb_t *t = os_current();
    return t ? (int)(t - task_table) : -1;
}

task_state_t task_state(int id)
{
    if (port_unprivileged()) {
        task_info_t info;
        return task_info(id, &info) == 0 ? info.state : TASK_UNUSED;
    }
    tcb_t *t = task_table_get(id);
    return t ? t->state : TASK_UNUSED;
}

const tcb_t *task_get(int id)
{
    return task_table_get(id);
}

int task_info(int id, task_info_t *out)
{
    if (!port_unprivileged()) {
        return task_info_fill(id, out);
    }
    register uint32_t r0 __asm("r0") = (uint32_t)id;
    register uint32_t r1 __asm("r1") = (uint32_t)out;
    __asm volatile ("svc #10" : "+r"(r0) : "r"(r1) : "memory");
    return (int)r0;
}

int task_info_fill(int id, task_info_t *out)
{
    const tcb_t *t = task_table_get(id);
    if (t == NULL || out == NULL) {
        return -1;
    }
    *out = (task_info_t){
        .id = t->id,
        .state = t->state,
        .priority = t->priority,
        .inherited = t->donor != NULL,
        .privileged = !task_is_unprivileged(t),
        .core = t->core,
        .affinity = t->affinity,
        .period = t->period,
        .rel_deadline = t->rel_deadline,
        .next_release = t->next_release,
        .abs_deadline = t->abs_deadline,
        .jobs_skipped = t->jobs_skipped,
        .fault_pc = t->fault_pc,
    };
    if (t->name != NULL) {
        memcpy(out->name, t->name_buf, TASK_NAME_LEN);
    }
    return 0;
}

uint32_t task_release_us(void)
{
    if (port_unprivileged()) {
        task_info_t info;
        task_info(task_self(), &info);
        return os_tick_to_us(info.next_release);
    }
    return os_tick_to_us(os_current()->next_release);
}

uint32_t task_deadline_us(void)
{
    uint32_t dl;
    if (port_unprivileged()) {
        task_info_t info;
        task_info(task_self(), &info);
        dl = info.abs_deadline;
    } else {
        dl = os_current()->abs_deadline;
    }
    return dl == TASK_NO_DEADLINE ? UINT32_MAX : os_tick_to_us(dl);
}
