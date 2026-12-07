#ifndef IO_H
#define IO_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include "sync.h"

// Writes up to this size never interleave with other tasks
#define OS_WRITE_ATOMIC 128

int os_write(const void *buf, size_t len, uint32_t timeout_ticks);

int os_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int os_vprintf(const char *fmt, va_list ap);

// Privileged tasks only
int os_stdout_read(void *buf, size_t max, uint32_t timeout_ticks);

int os_stdout_server_start(int priority);

#endif
