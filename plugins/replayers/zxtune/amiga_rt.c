/* SPDX-License-Identifier: GPL-3.0-or-later
 * Amiga only (I1503): GCC 16's libstdc++ (system_error.o, pulled in by exceptions) calls the glibc symbol
 * __xpg_strerror_r, which libnix lacks. XSI semantics: copy the message, return 0 or ERANGE. */
#include <errno.h>
#include <string.h>

int __xpg_strerror_r(int err, char *buf, size_t len) {
  const char *msg = strerror(err);
  size_t n = strlen(msg);
  if (!buf || len == 0) return ERANGE;
  if (n >= len) {
    memcpy(buf, msg, len - 1);
    buf[len - 1] = 0;
    return ERANGE;
  }
  memcpy(buf, msg, n + 1);
  return 0;
}
