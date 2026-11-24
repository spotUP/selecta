/* libco backend for m68k (I1503A, Amiga): saves d2-d7/a2-a6 and sp (the cdecl callee-saved set), then returns into the new
 * stack. Handle layout: 11 register longs, then sp. A new thread's stack holds its entrypoint as the return address.
 * Not in upstream libco; no MPROTECT concern (code is in a normal text section). */
#define LIBCO_C
#include "libco.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CO_S2(x) #x
#define CO_S(x) CO_S2(x)
#define CO_R(r) CO_S(__REGISTER_PREFIX__) #r

/* co_swap_m68k(to, from): cdecl, args at 4(sp) and 8(sp), return address at (sp). */
__asm__(
  ".text\n"
  ".even\n"
  ".globl co_swap_m68k\n"
  "co_swap_m68k:\n"
  "  move.l 4(" CO_R(sp) ")," CO_R(a0) "\n"
  "  move.l 8(" CO_R(sp) ")," CO_R(a1) "\n"
  "  movem.l " CO_R(d2) "-" CO_R(d7) "/" CO_R(a2) "-" CO_R(a6) ",(" CO_R(a1) ")\n"
  "  move.l " CO_R(sp) ",44(" CO_R(a1) ")\n"
  "  move.l 44(" CO_R(a0) ")," CO_R(sp) "\n"
  "  movem.l (" CO_R(a0) ")," CO_R(d2) "-" CO_R(d7) "/" CO_R(a2) "-" CO_R(a6) "\n"
  "  rts\n"
);
extern void co_swap_m68k(cothread_t, cothread_t) __asm__("co_swap_m68k");

static thread_local unsigned long co_active_buffer[12];
static thread_local cothread_t co_active_handle = 0;

cothread_t co_active() {
  if(!co_active_handle) co_active_handle = &co_active_buffer;
  return co_active_handle;
}

cothread_t co_derive(void* memory, unsigned int size, void (*entrypoint)(void)) {
  unsigned long* handle;
  if(!co_active_handle) co_active_handle = &co_active_buffer;
  if((handle = (unsigned long*)memory)) {
    unsigned long* p = (unsigned long*)((unsigned char*)handle + (size & ~3u));
    *--p = (unsigned long)entrypoint; /* popped by rts in co_swap_m68k */
    handle[11] = (unsigned long)p;
  }
  return handle;
}

cothread_t co_create(unsigned int size, void (*entrypoint)(void)) {
  void* memory = LIBCO_MALLOC(size);
  if(!memory) return (cothread_t)0;
  return co_derive(memory, size, entrypoint);
}

void co_delete(cothread_t handle) {
  LIBCO_FREE(handle);
}

void co_switch(cothread_t handle) {
  cothread_t co_previous_handle = co_active_handle;
  co_swap_m68k(co_active_handle = handle, co_previous_handle);
}

int co_serializable() {
  return 1;
}

#ifdef __cplusplus
}
#endif
