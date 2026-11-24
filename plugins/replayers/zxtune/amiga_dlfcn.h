/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Amiga cross build of ZXTune (I1503): libnix's dlfcn.h has dlopen/dlsym but no dladdr. ZXTune's
 * platform/src/linux/tools.cpp only uses it to name the shared library it lives in; a LoadSeg module has none,
 * so "not found" is the right answer. Force-included by build_zxtune.sh for the cross build only. */
#ifndef SEL_ZXTUNE_AMIGA_DLFCN_H
#define SEL_ZXTUNE_AMIGA_DLFCN_H
typedef struct {
  const char *dli_fname;
  void *dli_fbase;
  const char *dli_sname;
  void *dli_saddr;
} Dl_info;
static inline int dladdr(const void *addr, Dl_info *info) { (void)addr; (void)info; return 0; }
#endif
