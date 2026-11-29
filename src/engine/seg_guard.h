/* Exit guard for calls into Amiga LoadSeg player modules (8c4f, agent-reports/8c4f-seg-exit.md). A module's
 * exit()/abort() outside its init/fini lands in seg_crt.c `_exit`, which jumps to the host's sel_seg_exit through
 * the SELP v3 header slot the loader fills (loader_seg.c). sel_seg_exit longjmps to the innermost guard the calling
 * task armed, so the guarded hook call fails like a hook returning an error; with no guard armed the task sleeps
 * (Wait(0)) instead of jumping to a stale stack pointer and resetting the machine.
 *
 *   SEL_SEG_GUARDED(state = open(&src, host, &info), state = NULL);
 *
 * The module is not unloaded: its fini runs at the normal unload. C++ destructors between the abort and the guard
 * do not run (their memory leaks into the module's pool). Desktop and web builds: the call runs as is. */
#ifndef SELECTA_ENGINE_SEG_GUARD_H
#define SELECTA_ENGINE_SEG_GUARD_H

#if defined(__amigaos__) || defined(AMIGA)
#include <setjmp.h>

typedef struct sel_seg_guard {
    jmp_buf jb;
    struct sel_seg_guard* prev; /* the next guard of any task (one list, Forbid-protected) */
    void* task;                 /* FindTask(NULL) at the push */
} sel_seg_guard;

void sel_seg_guard_push(sel_seg_guard* g);
void sel_seg_guard_pop(sel_seg_guard* g);
void sel_seg_exit(void); /* never returns; seg_crt.c `_exit` jumps here at play time */

#define SEL_SEG_GUARDED(call, fail)          \
    do {                                     \
        sel_seg_guard sel_g_;                \
        sel_seg_guard_push(&sel_g_);         \
        if (setjmp(sel_g_.jb) == 0) {        \
            call;                            \
            sel_seg_guard_pop(&sel_g_);      \
        } else { /* sel_seg_exit popped it */ \
            fail;                            \
        }                                    \
    } while (0)
#else
#define SEL_SEG_GUARDED(call, fail) \
    do {                            \
        call;                       \
    } while (0)
#endif

#endif
