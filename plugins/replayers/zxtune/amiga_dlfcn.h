/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Amiga cross build of ZXTune (I1503): libnix gaps, force-included by build_zxtune.sh for the cross build only.
 * - dlfcn.h has dlopen/dlsym but no dladdr. platform/src/linux/tools.cpp only uses it to name the shared library it
 *   lives in; a LoadSeg module has none, so "not found" is the right answer.
 * - unistd.h declares readlink but libnix has no body (nm: absent from every libnix .a), so the shim keeps the
 *   unistd.h prototype exactly. tools.cpp reads /proc/self/exe with it, which AmigaOS lacks too: fail, it logs and returns no name.
 * - libnix.a has vasprintf but stdio.h does not declare it (3rdparty/lhasa/lib/lha_arch_unix.c calls it). */
#ifndef SEL_ZXTUNE_AMIGA_DLFCN_H
#define SEL_ZXTUNE_AMIGA_DLFCN_H
#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <sys/types.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
  const char *dli_fname;
  void *dli_fbase;
  const char *dli_sname;
  void *dli_saddr;
} Dl_info;
static inline int dladdr(const void *addr, Dl_info *info) { (void)addr; (void)info; return 0; }
static inline ssize_t readlink(const char *__restrict path, char *__restrict buf, size_t len) {
  (void)path; (void)buf; (void)len;
  errno = ENOENT;
  return -1;
}
int vasprintf(char **strp, const char *fmt, va_list ap);
#ifdef __cplusplus
}
#endif
#endif
