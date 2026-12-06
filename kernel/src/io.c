#include "io.h"

#include <stdio.h>
#include <string.h>
#include "os.h"
#include "os_internal.h"
#include "port.h"
#include "task_api.h"

/* Kernel stdout.
 *
 * One ring of RTOS_STDOUT_BUF bytes in kernel memory, written by any task and
 * read by privileged ones (the stdout server). Both calls are system calls
 * run under the kernel lock. A write goes in whole or waits: it never
 * splits, so one write is never interleaved with another. Writers wait in
 * arrival order (a new write queues behind waiting ones even if it would
 * fit); readers take whatever is there. A blocked task's length (r1) and
 * buffer stay in its SVC frame and wait_buf until pump() serves it. */

_Static_assert(RTOS_STDOUT_BUF >= OS_WRITE_ATOMIC, "RTOS_STDOUT_BUF must hold one atomic write");

static uint8_t out_buf[RTOS_STDOUT_BUF] KERNEL_DATA;
static uint32_t out_head KERNEL_DATA;   /* oldest byte */
static uint32_t out_count KERNEL_DATA;
static sync_waitq_t writers KERNEL_DATA;
static sync_waitq_t readers KERNEL_DATA;

static void put(const uint8_t *src, uint32_t len)
{
    uint32_t tail = (out_head + out_count) % RTOS_STDOUT_BUF;
    uint32_t first = len < RTOS_STDOUT_BUF - tail ? len : RTOS_STDOUT_BUF - tail;
    memcpy(&out_buf[tail], src, first);
    memcpy(out_buf, src + first, len - first);
    out_count += len;
}

static uint32_t take(uint8_t *dst, uint32_t max)
{
    uint32_t n = max < out_count ? max : out_count;
    uint32_t first = n < RTOS_STDOUT_BUF - out_head ? n : RTOS_STDOUT_BUF - out_head;
    memcpy(dst, &out_buf[out_head], first);
    memcpy(dst + first, out_buf, n - first);
    out_head = (out_head + n) % RTOS_STDOUT_BUF;
    out_count -= n;
    return n;
}

/* Serve blocked readers and writers until neither can move. */
static void pump(void)
{
    for (;;) {
        bool moved = false;
        tcb_t *r = sync_waitq_best(&readers);
        if (r != NULL && out_count > 0) {
            sync_wait_wake(r, (int)take(r->wait_buf, r->wait_frame[1]));
            moved = true;
        }
        tcb_t *w = sync_waitq_best(&writers);
        if (w != NULL && RTOS_STDOUT_BUF - out_count >= w->wait_frame[1]) {
            uint32_t len = w->wait_frame[1];
            put(w->wait_buf, len);
            sync_wait_wake(w, (int)len);
            moved = true;
        }
        if (!moved) {
            return;
        }
    }
}

bool io_svc(int svc, uint32_t *frame, tcb_t *curr)
{
    void *buf = (void *)frame[0];
    uint32_t len = frame[1];
    uint32_t timeout = frame[2];

    if (curr == NULL || task_is_idle(curr)) {
        frame[0] = (uint32_t)OS_EINVAL;
        return false;
    }
    if (svc == SVC_STDOUT_WRITE) {
        if (len == 0) {
            frame[0] = 0;
            return false;
        }
        if (len > OS_WRITE_ATOMIC || !port_user_readable(curr, buf, len)) {
            frame[0] = (uint32_t)OS_EINVAL;
            return false;
        }
        if (writers.head == NULL && RTOS_STDOUT_BUF - out_count >= len) {
            put(buf, len);
            pump();
            frame[0] = len;
            return false;
        }
        if (timeout == OS_NO_WAIT) {
            frame[0] = (uint32_t)OS_ETIMEOUT;
            return false;
        }
        sync_wait_block(curr, &writers, timeout, frame, buf);
        return true;
    }
    /* SVC_STDOUT_READ */
    if (task_is_unprivileged(curr)) {
        frame[0] = (uint32_t)OS_EPERM;
        return false;
    }
    if (len == 0) {
        frame[0] = 0;
        return false;
    }
    if (out_count > 0) {
        frame[0] = take(buf, len);
        pump();
        return false;
    }
    if (timeout == OS_NO_WAIT) {
        frame[0] = (uint32_t)OS_ETIMEOUT;
        return false;
    }
    sync_wait_block(curr, &readers, timeout, frame, buf);
    return true;
}

/* ---- Task side ---------------------------------------------------------- */

static int io_call(uint32_t svc_write, const void *buf, size_t len, uint32_t timeout)
{
    register uint32_t r0 __asm("r0") = (uint32_t)(uintptr_t)buf;
    register uint32_t r1 __asm("r1") = (uint32_t)len;
    register uint32_t r2 __asm("r2") = timeout;
    if (svc_write) {
        __asm volatile ("svc #14" : "+r"(r0) : "r"(r1), "r"(r2) : "memory");
    } else {
        __asm volatile ("svc #15" : "+r"(r0) : "r"(r1), "r"(r2) : "memory");
    }
    return (int)r0;
}

int os_write(const void *buf, size_t len, uint32_t timeout_ticks)
{
    if (port_in_handler()) {
        return OS_EPERM;
    }
    if (!os_started) {
        port_stdout_write(buf, len);
        return (int)len;
    }
    const uint8_t *p = buf;
    size_t done = 0;
    while (done < len) {
        size_t n = len - done < OS_WRITE_ATOMIC ? len - done : OS_WRITE_ATOMIC;
        int r = io_call(1, p + done, n, timeout_ticks);
        if (r < 0) {
            return done > 0 ? (int)done : r;
        }
        done += (size_t)r;
    }
    return (int)done;
}

int os_vprintf(const char *fmt, va_list ap)
{
    char line[OS_WRITE_ATOMIC];
    int n = vsnprintf(line, sizeof line, fmt, ap);
    if (n < 0) {
        return OS_EINVAL;
    }
    if ((size_t)n >= sizeof line) {
        n = sizeof line - 1;
    }
    return os_write(line, (size_t)n, OS_WAIT_FOREVER);
}

int os_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = os_vprintf(fmt, ap);
    va_end(ap);
    return n;
}

int os_stdout_read(void *buf, size_t max, uint32_t timeout_ticks)
{
    if (port_in_handler() || !os_started) {
        return OS_EPERM;
    }
    return io_call(0, buf, max, timeout_ticks);
}

static void stdout_server(void *arg)
{
    (void)arg;
    char buf[64];
    for (;;) {
        int n = os_stdout_read(buf, sizeof buf, OS_WAIT_FOREVER);
        if (n > 0) {
            port_stdout_write(buf, (size_t)n);
        }
    }
}

int os_stdout_server_start(int priority)
{
    task_attr_t attr = { .name = "stdout", .priority = priority, .flags = TASK_PRIVILEGED };
    return task_create_ex(stdout_server, NULL, &attr);
}
