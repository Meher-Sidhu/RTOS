/* Handheld-game shell: five periodic tasks around a pluggable game (game.h).
 *
 *  task     period  prio  why
 *  audio     2 ms    5    note edges within 2 ms; late tone changes are audible
 *  input     5 ms    4    4-sample debounce = 20 ms, well under a 16 ms frame + reaction
 *  game     16 ms    3    ~60 Hz logic, fixed timestep
 *  render   33 ms    2    ~30 fps; a 1 KB SPI flush at 8 MHz takes ~1 ms
 *  monitor   1 s     1    timing stats on UART; blocking printf runs here only
 *
 * Priorities follow rate-monotonic order, so the rm/dm/edf builds pick the
 * same order on their own. Each deadline equals its period.
 *
 * Every task runs unprivileged, so with RTOS_MPU (set in CMakeLists.txt)
 * none can reach the kernel's memory or a device it was not given:
 *   audio   PWM registers (grant)
 *   input   GPIO inputs (SIO)
 *   game    nothing but memory
 *   render  SPI0 registers (grant) and GPIO outputs (SIO)
 *   monitor nothing; prints through the kernel's stdout (os_printf)
 * Hardware is set up in main(), before the scheduler starts. Time comes from
 * os_time_us(), a system call here, since the timer is no task's device.
 *
 * Data flow:
 *   input  -> game    input_take(): edges latched under input.c's mutex
 *   game   -> render  game_state_t snapshot copied in/out under state_lock
 *   game   -> audio   single-producer ring of sound effects (audio.c)
 * Unprivileged tasks cannot mask interrupts, so the shared data uses kernel
 * mutexes (priority inheritance included) rather than os_critical_enter().
 */

#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "io.h"
#include "os.h"
#include "sync.h"
#include "task_api.h"

#include "audio.h"
#include "display.h"
#include "game.h"
#include "input.h"

#ifndef RTOS_SCHED_NAME
#define RTOS_SCHED_NAME "unknown"
#endif

#define AUDIO_PERIOD_MS    2
#define INPUT_PERIOD_MS    5
#define GAME_PERIOD_MS     16
#define RENDER_PERIOD_MS   33
#define MONITOR_PERIOD_MS  1000

_Static_assert(RTOS_TICK_HZ == 1000, "periods below are in ticks and assume a 1 ms tick");

/* Run length in ms before printing a verdict, 0 = run forever. Patchable in
 * the image (tools/emu/run.mjs --set game_cfg_run_ms=N). */
#ifdef RTOS_EMU
volatile const uint32_t game_cfg_run_ms = 3000;
#else
volatile const uint32_t game_cfg_run_ms = 0;
#endif
/* Print the screen as ASCII every N monitor periods, 0 = never. */
#ifdef RTOS_EMU
volatile const uint32_t game_cfg_dump_every = 1;
#else
volatile const uint32_t game_cfg_dump_every = 0;
#endif

/* ---- Per-task timing --------------------------------------------------- */

typedef struct {
    const char *name;
    int id;
    uint32_t jobs;
    uint32_t misses;   /* finished after the absolute deadline */
    uint32_t max_us;   /* longest execution, release-independent */
    uint32_t start;
} job_stats_t;

enum { T_AUDIO, T_INPUT, T_GAME, T_RENDER, T_COUNT };
static job_stats_t stats[T_COUNT] = {
    [T_AUDIO] = { .name = "audio" },
    [T_INPUT] = { .name = "input" },
    [T_GAME] = { .name = "game" },
    [T_RENDER] = { .name = "render" },
};

static inline void job_begin(job_stats_t *s)
{
    s->start = os_time_us();
}

static inline void job_end(job_stats_t *s)
{
    uint32_t now = os_time_us();
    uint32_t took = now - s->start;
    if (took > s->max_us) {
        s->max_us = took;
    }
    if ((int32_t)(now - task_deadline_us()) > 0) {
        s->misses++;
    }
    s->jobs++;
}

/* ---- Shared game state ------------------------------------------------- */

static game_state_t shared_state;
static os_mutex_t state_lock = OS_MUTEX_INIT;

static void state_publish(const game_state_t *s)
{
    os_mutex_lock(&state_lock, OS_WAIT_FOREVER);
    shared_state = *s;
    os_mutex_unlock(&state_lock);
}

static void state_snapshot(game_state_t *out)
{
    os_mutex_lock(&state_lock, OS_WAIT_FOREVER);
    *out = shared_state;
    os_mutex_unlock(&state_lock);
}

/* ---- Tasks ------------------------------------------------------------- */

static void audio_task(void *arg)
{
    job_stats_t *st = arg;
    for (;;) {
        job_begin(st);
        audio_update(AUDIO_PERIOD_MS);
        job_end(st);
        task_wait_next_period();
    }
}

static void input_task(void *arg)
{
    job_stats_t *st = arg;
    for (;;) {
        job_begin(st);
        input_poll();
        job_end(st);
        task_wait_next_period();
    }
}

static void game_task(void *arg)
{
    job_stats_t *st = arg;
    static game_state_t state; /* off the 1 KB task stack */
    state = shared_state;
    for (;;) {
        job_begin(st);
        input_t in = input_take();
        game_update(&state, &in);
        state_publish(&state);
        job_end(st);
        task_wait_next_period();
    }
}

static fb_t screen;

static void render_task(void *arg)
{
    job_stats_t *st = arg;
    static game_state_t view;
    for (;;) {
        job_begin(st);
        state_snapshot(&view);
        game_render(&view, &screen);
        display_flush(&screen);
        job_end(st);
        task_wait_next_period();
    }
}

static uint32_t jobs_skipped(int id)
{
    task_info_t info;
    return task_info(id, &info) == 0 ? info.jobs_skipped : 0;
}

static void print_stats(uint32_t elapsed_ms)
{
    os_printf("[%lu ms, sched %s]\n", (unsigned long)elapsed_ms, RTOS_SCHED_NAME);
    for (int i = 0; i < T_COUNT; i++) {
        const job_stats_t *s = &stats[i];
        os_printf("  %-6s jobs %6lu  max %5lu us  miss %lu  skip %lu\n", s->name,
                  (unsigned long)s->jobs, (unsigned long)s->max_us, (unsigned long)s->misses,
                  (unsigned long)jobs_skipped(s->id));
    }
}

static const char *check(uint32_t elapsed_ms)
{
    static const uint32_t period[T_COUNT] = {
        AUDIO_PERIOD_MS, INPUT_PERIOD_MS, GAME_PERIOD_MS, RENDER_PERIOD_MS,
    };
    for (int i = 0; i < T_COUNT; i++) {
        const job_stats_t *s = &stats[i];
        if (task_state(s->id) == TASK_FAULTED) return "a task faulted (MPU violation or stack overflow)";
        if (s->misses) return "deadline missed";
        if (jobs_skipped(s->id)) return "periodic jobs skipped";
        /* Allow one job of slack at each end of the window. */
        uint32_t expect = elapsed_ms / period[i];
        if (s->jobs + 1 < expect) return "a task ran fewer jobs than its period implies";
    }
    return NULL;
}

static void monitor_task(void *arg)
{
    (void)arg;
    static fb_t copy;
    static game_state_t view;
    uint32_t t0 = os_ticks();
    uint32_t n = 0;

    for (;;) {
        task_wait_next_period();
        n++;
        uint32_t elapsed = os_ticks() - t0;
        print_stats(elapsed);

        if (game_cfg_dump_every && n % game_cfg_dump_every == 0) {
            /* Redraw from a snapshot rather than reading the render task's
             * framebuffer mid-draw. */
            state_snapshot(&view);
            game_render(&view, &copy);
            fb_dump(&copy);
        }

        if (game_cfg_run_ms && elapsed + MONITOR_PERIOD_MS / 2 >= game_cfg_run_ms) {
            const char *fail = check(elapsed);
            if (fail) {
                os_printf("RTOS_TEST FAIL %s\n", fail);
            } else {
                os_printf("RTOS_TEST PASS\n");
            }
            for (;;) {
                task_sleep(UINT32_MAX);
            }
        }
    }
}

/* ---- Boot -------------------------------------------------------------- */

/* grant_base/grant_log2: the one peripheral block the task drives, or 0. */
static int spawn(task_entry_t fn, void *arg, const char *name, int prio, uint32_t period,
                 uintptr_t grant_base, uint8_t grant_log2)
{
    task_attr_t attr = { .name = name, .priority = prio, .period = period, .deadline = period,
                         .flags = TASK_UNPRIVILEGED, .grant_base = grant_base, .grant_size_log2 = grant_log2 };
    int id = task_create_ex(fn, arg, &attr);
    if (id < 0) {
        printf("RTOS_TEST FAIL could not create task %s\n", name);
        for (;;) {
        }
    }
    return id;
}

int main(void)
{
    stdio_init_all();
    printf("\ngame demo, sched %s\n", RTOS_SCHED_NAME);

    input_init();
    audio_init();
    display_init();
    game_init(&shared_state);

    os_init();
    /* PWM and SPI0 are each one 16 KB block (atomic aliases included). */
    stats[T_AUDIO].id  = spawn(audio_task,  &stats[T_AUDIO],  "audio",  5, AUDIO_PERIOD_MS, PWM_BASE, 14);
    stats[T_INPUT].id  = spawn(input_task,  &stats[T_INPUT],  "input",  4, INPUT_PERIOD_MS, 0, 0);
    stats[T_GAME].id   = spawn(game_task,   &stats[T_GAME],   "game",   3, GAME_PERIOD_MS, 0, 0);
    stats[T_RENDER].id = spawn(render_task, &stats[T_RENDER], "render", 2, RENDER_PERIOD_MS, SPI0_BASE, 14);
    spawn(monitor_task, NULL, "monitor", 1, MONITOR_PERIOD_MS, 0, 0);
    if (os_stdout_server_start(1) < 0) {
        printf("RTOS_TEST FAIL could not start the stdout server\n");
    }
    os_start();
}
