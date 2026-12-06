#ifndef IO_H
#define IO_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include "sync.h"

/* Kernel stdout: RTOS_STDOUT_BUF bytes in kernel memory. Any task writes to
 * it with a system call, unprivileged ones included; a privileged stdout
 * server (os_stdout_server_start) drains it into the SDK's stdio. So
 * unprivileged tasks print without touching stdio's locks, and output from
 * different tasks never interleaves within one write of up to
 * OS_WRITE_ATOMIC bytes (one os_printf). */
#define OS_WRITE_ATOMIC 128

/* Write len bytes, waiting up to timeout ticks for room. Returns the bytes
 * written (all of them unless an error or timeout cuts a long write short),
 * or a negative OS_E* code: OS_ETIMEOUT, OS_EINVAL (memory the caller could
 * not read), OS_EPERM (from an interrupt). Before os_start() it writes
 * straight to stdio. */
int os_write(const void *buf, size_t len, uint32_t timeout_ticks);

/* Format into a buffer on the caller's stack (output beyond
 * OS_WRITE_ATOMIC - 1 characters is cut) and os_write() it, waiting as long
 * as it takes. Uses the SDK's vsnprintf, which takes no locks. */
int os_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int os_vprintf(const char *fmt, va_list ap);

/* Privileged tasks only: take up to max bytes, waiting up to timeout ticks
 * for any to arrive. Returns the bytes read, or OS_ETIMEOUT, or OS_EPERM. */
int os_stdout_read(void *buf, size_t max, uint32_t timeout_ticks);

/* Start the stdout server: a privileged task at `priority` that drains the
 * buffer into stdio. Returns its task id, or -1. */
int os_stdout_server_start(int priority);

#endif
