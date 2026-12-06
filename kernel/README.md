# Kernel

Preemptive RTOS for the RP2040 that runs tasks on both Cortex-M0+ cores.

## Configuration (`include/rtos/rtos_config.h`)

| macro | default | meaning |
|---|---|---|
| `RTOS_NUM_CORES` | 2 | 1 = core 0 only, 2 = both cores |
| `RTOS_MAX_TASKS` | 8 | task slots, **including one idle task per core** |
| `RTOS_STACK_WORDS` | 256 | stack per task |
| `RTOS_TICK_HZ` | 1000 | SysTick rate on each core |

The scheduler is chosen at build time with `-DRTOS_SCHED=<name>` (see `bench/README.md`).

## How the two cores are used

- **One global ready set.** Either core can run any task unless the task is pinned. All
  kernel state is protected by one hardware spinlock (`PICO_SPINLOCK_ID_OS1`), taken with
  interrupts off.
- **Per core:** a SysTick, an idle task (slot 0 = core 0, slot 1 = core 1), and a current
  task (`os_curr_tcb[core]`). Core 0's tick also advances time and wakes sleeping tasks.
  Each core time-slices its own task.
- **Any core can choose a task for any core.** Choosing a task marks it `TASK_RUNNING`,
  which reserves it. The other core is told through the SIO FIFO (`SIO_IRQ_PROCn`) and
  switches to it in PendSV.
- **Placement.** When a task becomes ready (created, woken, released), the core running
  the weaker task is preempted first. New work goes to an idle core rather than
  displacing a running task.
- **Fair sharing among equals.** Equal-priority tasks run oldest-ready first. A running
  task leaves the ready queue and goes to the back of it when switched out. This keeps
  time-slicing even across both cores.
- **No half-saved contexts.** A task is `on_cpu` from the moment PendSV loads it until
  PendSV has saved it again. The other core never resumes a task that is still being
  switched out. If it wanted that task, the saving core interrupts it once the task is
  free.
- **Start-up.** `os_start()` launches core 1 with `multicore_launch_core1()`. Both cores
  then enter the scheduler. Code that uses the inter-core FIFO itself (for example
  `multicore_lockout`) conflicts with the kernel's inter-core interrupts.

## API additions for SMP

```c
task_attr_t attr = { .name = "audio", .priority = 5, .affinity = TASK_CORE(1) };
task_create_ex(audio_task, NULL, &attr);   /* pinned to core 1; 0 = any core */

int c = os_core();                         /* core the caller is on right now */

uint32_t s = os_critical_enter();          /* excludes both cores */
shared = update(shared);
os_critical_exit(s);
```

- `save_and_disable_interrupts()` is **not** mutual exclusion any more: the other core
  keeps running. Use `os_critical_enter()`/`os_critical_exit()` for data shared between
  tasks. It is not nestable, and you must not block or make kernel calls inside it.
- A single-producer/single-consumer ring of `volatile` words is still safe without a lock:
  the M0+ has no caches and does not reorder stores.
- `task_self()`, `task_release_us()` and `task_deadline_us()` are safe to call while a
  task migrates. The value of `os_core()` can change as soon as it returns unless the task
  is pinned.

## Unprivileged tasks

```c
task_attr_t attr = { .name = "app", .priority = 3, .flags = TASK_UNPRIVILEGED };
task_create_ex(app_task, NULL, &attr);

task_info_t info;
task_info(task_self(), &info);              /* copy, instead of task_get() */
```

- Tasks run privileged unless created with `TASK_UNPRIVILEGED`.
  `RTOS_TASKS_PRIVILEGED=0` flips the default, and `TASK_PRIVILEGED` then opts back in.
- A task created by an unprivileged task is unprivileged. Asking for `TASK_PRIVILEGED`
  from one fails.
- Unprivileged tasks enter the kernel only through system calls. All of `task_*` and
  `os_mutex_*`/`os_sem_*` work. They cannot mask interrupts or touch the NVIC, SysTick or
  SCB, so they must not use SDK stdio, SDK locks or IRQ setup.
- `os_critical_enter()` faults an unprivileged task, rather than returning without
  protection. Use a mutex instead.
- `task_self()` finds the task from its stack pointer, so it needs neither the core
  number nor masked interrupts.
- `task_get()` and `os_trace_get()` return pointers into kernel memory and are for
  privileged code. `task_info()` and `os_trace_copy()` return copies: from an unprivileged
  task they are system calls, and the kernel refuses to write the copy anywhere the task
  could not write itself.
- Without `RTOS_MPU=1` there is no memory protection, and an unprivileged task can still
  write any RAM.

## Memory protection (`RTOS_MPU=1`)

[port/rp2040/mpu.c](../port/rp2040/mpu.c) programs the MPU on each core. Privileged code
is unaffected. An unprivileged task can reach:

- flash and the boot ROM (read and execute);
- SRAM outside the kernel block, and its own stack;
- the kernel's public page, read-only;
- SIO, except the spinlocks;
- one optional grant (`task_attr_t.grant_base` and `grant_size_log2`), typically one
  peripheral block.

PendSV swaps the stack and grant regions on every switch.

- **Grants** must be aligned to their size and must stay clear of the kernel block. Only
  privileged code can give one.
- **`RTOS_MPU_SRAM_XN=1`** also stops unprivileged tasks executing from SRAM. It is off by
  default, because SDK functions placed in RAM would fault.
`mpu_probe` checks the layout. It runs each access in its own task, in one emulator run:

```sh
node tools/emu/run.mjs build-emu/mpu_probe.bin --mpu
```

## Faults

[port/rp2040/hardfault.S](../port/rp2040/hardfault.S) sends every HardFault to
`os_fault()`.

- **A fault in an unprivileged task is contained.** The task becomes `TASK_FAULTED`, and
  `task_info()` reports `fault_pc`. Mutexes it owned pass to their next waiters, the core
  switches to another task, and `os_trace_t.task_faults` counts it. Such a task cannot
  mask interrupts or hold a spinlock, so it leaves nothing half done.
- **Any other fault is fatal.** That covers faults in a handler, the kernel, a privileged
  task or an idle task, because these may leave kernel state, `PRIMASK` or a spinlock
  behind. The core calls the weak `os_fatal_hook(frame, exc_return)` with interrupts off,
  then stops at `os_fatal_halt`. `run.mjs` reports this as `FATAL FAULT`, with the
  faulting PC.
- **Stack overflow.** There is no MPU guard below a stack: on the M0+, a fault while
  pushing the HardFault frame locks the core up, and a guard would put that frame in the
  guard too.
  - A slow overflow overwrites the canary words. The kernel finds them at the next tick or
    system call, and contains the fault like any other.
  - A push past the bottom of the stack still faults, because the next stack down belongs
    to the kernel. The core then locks up: it stops rather than corrupting another task.
    Use the watchdog if that must recover.
- **Faulted tasks keep their slots,** so their state stays readable.

## Output and devices (`include/rtos/io.h`)

```c
os_stdout_server_start(1);                  /* once, from main() or a privileged task */
os_printf("tick %lu\n", os_ticks());        /* from any task, unprivileged too */
```

- **The stdout buffer.** `os_write()` and `os_printf()` copy into a kernel buffer of
  `RTOS_STDOUT_BUF` bytes, using a system call.
  - A write of up to `OS_WRITE_ATOMIC` (128) bytes goes in whole or waits, so one
    `os_printf` never interleaves with another task's.
  - `os_printf` formats on the caller's stack with the SDK's `vsnprintf`, which takes no
    locks, and cuts output at 127 characters.
  - Before `os_start()`, `os_write` writes straight to stdio.
- **The stdout server** is a privileged task that drains the buffer with
  `os_stdout_read()` into the SDK's `stdio_put_string()`. Unprivileged tasks never touch
  stdio's locks, and only privileged tasks may read the buffer. Privileged code can still
  call `printf` directly, but its output then mixes with the server's.
- **Other hardware.** Set up interrupts and peripherals in `main()`, before
  `os_start()`. Then either:
  - **Grant** an unprivileged task the one peripheral block it drives
    (`task_attr_t.grant_base`), when it needs direct register access with tight timing; or
  - **Run a device server:** a privileged task that owns the device and takes requests
    from an `os_queue_t`. Unprivileged tasks send it messages and never touch the device:

    ```c
    static os_queue_t leds = OS_QUEUE_INIT(sizeof(uint32_t), 4);

    static void led_server(void *arg) {            /* TASK_PRIVILEGED */
        uint32_t mask;
        for (;;) {
            os_queue_recv(&leds, &mask, OS_WAIT_FOREVER);
            gpio_put_masked(LED_MASK, mask);
        }
    }
    /* any task: */  os_queue_send(&leds, &mask, OS_WAIT_FOREVER);
    ```

## Kernel memory block

Kernel state lives in one block at the start of RAM, so the MPU can protect it as one
region. [port/rp2040/ld/section_ram_vector_table.incl](../port/rp2040/ld/section_ram_vector_table.incl)
places it; it overrides one SDK linker include and is added by `rtos_use_scheduler()`.
In order:

1. **Task stacks.** Each is aligned to its size, which must be a power of two of at least
   256 bytes (`RTOS_STACK_WORDS * 4`).
2. **Public page.** At most 256 bytes that unprivileged tasks may read: `os_started`, the
   tick count and the start time.
3. **Everything else the kernel owns.**

The block is padded to a whole MPU subregion and is zeroed before `main()`. Kernel globals
must use `KERNEL_DATA`, `KERNEL_PUBLIC` or `KERNEL_STACKS` (see `os_internal.h`), and must
not have initialisers.

## Mutexes, semaphores and queues (`include/rtos/sync.h`)

```c
static os_mutex_t lock = OS_MUTEX_INIT;
static os_sem_t   items = OS_SEM_INIT(0, 16);      /* count 0, max 16 */
static os_queue_t events = OS_QUEUE_INIT(sizeof(event_t), 8);

if (os_mutex_lock(&lock, 10) == OS_OK) {           /* wait up to 10 ticks */
    ...
    os_mutex_unlock(&lock);
}
os_sem_give(&items);
os_sem_take(&items, OS_WAIT_FOREVER);
os_queue_send(&events, &ev, 10);                   /* copies sizeof(event_t) bytes in */
os_queue_recv(&events, &ev, OS_WAIT_FOREVER);      /* ...and out */
```

- **The objects live in kernel memory.** What a task declares is a descriptor: a handle,
  0 until first use, plus the parameters to create the object with.
- **First use binds a slot.** The kernel takes a slot from a pool (`RTOS_MAX_MUTEXES`,
  `RTOS_MAX_SEMS`, `RTOS_MAX_QUEUES`) and writes the handle back. Owner, wait-queue and
  storage pointers therefore never sit in memory a task can write.
- **Bad handles and full pools.** A forged or stale handle, or one of the wrong kind,
  returns `OS_EINVAL`. A full pool returns `OS_ENOSPC`.
- **Objects are never freed,** so declare them once, not in a function that runs again
  and again. A copy of a descriptor names the same object.
- **Queues** copy fixed-size messages, at most `RTOS_QUEUE_MAX_MSG` bytes, into storage from
  a `RTOS_QUEUE_ARENA_BYTES` arena. A send to a waiting receiver goes straight into its
  buffer, and a receive from a full queue lets the best blocked sender in.
- **Memory the kernel reads or writes for a task must be memory that task could reach
  itself.** That covers descriptors, messages, `task_create` attributes and names, and
  `task_info` output. Otherwise the call returns an error and touches nothing. Task names
  are copied into the TCB, truncated to 15 characters.

- Timeouts are in ticks: `OS_NO_WAIT` tries once, `OS_WAIT_FOREVER` never times out.
  The calls return `OS_OK`, `OS_ETIMEOUT`, `OS_EDEADLK`, `OS_EPERM`, `OS_EOVERFLOW`,
  `OS_ENOSPC` or `OS_EINVAL`.
- **Priority inheritance.** While tasks wait on a mutex, its owner runs with the best of
  their ranks: their priority, or their deadline under EDF. This passes along a chain of
  owners that are themselves blocked. Schedulers rank tasks with `task_prio()` and
  `task_deadline()`, which follow `tcb->donor`, so every policy gets it.
- On unlock, the mutex goes straight to the best waiter, with ties going to the task that
  arrived first. Mutexes are not recursive. Locking one you already own, or waiting in a
  way that would create a cycle of owners, returns `OS_EDEADLK`. If the owner exits or
  faults, the mutex passes to the next waiter.
- These calls work only from tasks after `os_start()`. From an interrupt they return
  `OS_EPERM`.

## Scheduler interface (`include/rtos/sched.h`)

Policies implement `sched_add`, `sched_remove`, `sched_pick_next(curr, core)`,
`sched_preempt_needed(curr, core)` and `sched_better(a, b)`. They are called with the
kernel lock held. A candidate must satisfy `sched_can_take(t, core)`: it is READY,
allowed on that core, and not still being switched out.

## Testing in the emulator

rp2040js emulates only core 0. `tools/emu/dualcore.mjs` adds core 1 for `run.mjs`:
- core 1's own NVIC, SysTick, SCB, hardware divider and interpolators;
- the SIO CPUID register, the inter-core FIFOs and their interrupts;
- SEV/WFE events between the cores;
- the bootrom's core 1 launch handshake.

The cores advance one instruction each per step.

- `kernel_tests_<sched>`: two-core tests (parallel progress, affinity, cross-core
  critical section, `task_self` across migrations).
- `kernel_tests_1core_<sched>`: the same kernel built with `RTOS_NUM_CORES=1`.
- `context_switch_demo_<sched>`: register integrity while tasks migrate, and equal CPU
  time for equal-priority workers.

`run.mjs --mpu` adds `tools/emu/mpu.mjs`. Stock rp2040js treats Thread mode as always
privileged and has no MPU. With `--mpu`, each core gets:
- unprivileged `CPSID`/`CPSIE` and `MSR` to `PRIMASK`, `CONTROL`, `MSP` or `PSP`
  ignored, as on hardware;
- a HardFault for any unprivileged access to the PPB (`0xE0000000`–`0xE00FFFFF`);
- the M0+ MPU: 8 regions, subregions, AP and XN, `PRIVDEFENA` and `HFNMIENA`;
- a HardFault when an `SVC` runs at or above the SVCall priority (for example with
  `PRIMASK` set), where stock rp2040js would leave it pending forever.

A faulting instruction is undone and HardFault is taken with its address stacked. A
fault while stacking, or inside the HardFault handler, stops the run as a lockup.
`EMU_MPU_TRACE=1` logs each fault. `mpu_test` is a bare-metal image that checks every
rule (`node run.mjs ../../build-emu/mpu_test.bin --mpu`). Without `--mpu` it fails
on purpose.
