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
 * Data flow, all without locks held across a context switch:
 *   input  -> game    input_take(): edges latched under a short critical section
 *   game   -> render  game_state_t snapshot copied in/out in os_critical_enter()
 *   game   -> audio   single-producer ring of sound effects (audio.c)
 *
 * Tasks run on either core, so the critical sections use os_critical_enter()
 * (spinlock + interrupts off) rather than just disabling interrupts.
 */

#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "os.h"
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
    s->start = time_us_32();
}

static inline void job_end(job_stats_t *s)
{
    uint32_t now = time_us_32();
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

static void state_publish(const game_state_t *s)
{
    uint32_t irq = os_critical_enter();
    shared_state = *s;
    os_critical_exit(irq);
}

static void state_snapshot(game_state_t *out)
{
    uint32_t irq = os_critical_enter();
    *out = shared_state;
    os_critical_exit(irq);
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

static void print_stats(uint32_t elapsed_ms)
{
    printf("[%lu ms, sched %s]\n", (unsigned long)elapsed_ms, RTOS_SCHED_NAME);
    for (int i = 0; i < T_COUNT; i++) {
        const job_stats_t *s = &stats[i];
        const tcb_t *t = task_get(s->id);
        printf("  %-6s jobs %6lu  max %5lu us  miss %lu  skip %lu\n", s->name,
               (unsigned long)s->jobs, (unsigned long)s->max_us, (unsigned long)s->misses,
               (unsigned long)(t ? t->jobs_skipped : 0));
    }
}

static const char *check(uint32_t elapsed_ms)
{
    static const uint32_t period[T_COUNT] = {
        AUDIO_PERIOD_MS, INPUT_PERIOD_MS, GAME_PERIOD_MS, RENDER_PERIOD_MS,
    };
    for (int i = 0; i < T_COUNT; i++) {
        const job_stats_t *s = &stats[i];
        if (task_state(s->id) == TASK_FAULTED) return "a task faulted (stack overflow?)";
        if (s->misses) return "deadline missed";
        if (task_get(s->id)->jobs_skipped) return "periodic jobs skipped";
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
                printf("RTOS_TEST FAIL %s\n", fail);
            } else {
                printf("RTOS_TEST PASS\n");
            }
            for (;;) {
                task_sleep(UINT32_MAX);
            }
        }
    }
}

/* ---- Boot -------------------------------------------------------------- */

static int spawn(task_entry_t fn, void *arg, const char *name, int prio, uint32_t period)
{
    task_attr_t attr = { .name = name, .priority = prio, .period = period, .deadline = period };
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
    stats[T_AUDIO].id  = spawn(audio_task,  &stats[T_AUDIO],  "audio",  5, AUDIO_PERIOD_MS);
    stats[T_INPUT].id  = spawn(input_task,  &stats[T_INPUT],  "input",  4, INPUT_PERIOD_MS);
    stats[T_GAME].id   = spawn(game_task,   &stats[T_GAME],   "game",   3, GAME_PERIOD_MS);
    stats[T_RENDER].id = spawn(render_task, &stats[T_RENDER], "render", 2, RENDER_PERIOD_MS);
    spawn(monitor_task, NULL, "monitor", 1, MONITOR_PERIOD_MS);
    os_start();
}
