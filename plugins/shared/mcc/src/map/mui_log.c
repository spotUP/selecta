/* UP- MUI class package: aa_log, the only stderr writer of the package (design section 4, decision D5). */
#include "mui_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__amigaos__) || defined(AMIGA)
#include <clib/utility_protos.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <utility/hooks.h>
#else
#include <mcc/up.h> /* the host's three-field struct Hook */
#endif

/* -1 not read yet, 0 off, 1 on. Read once on the first call; the answer is cached for the life of the process. */
static int g_debug = -1;

static int debug_enabled(void) {
    if (g_debug < 0) {
#if defined(__amigaos__) || defined(AMIGA)
        /* dos.library GetVar reads ENV:UP-MCC/Debug. A missing variable just returns -1; no requester opens. */
        char buf[8];
        g_debug = GetVar((STRPTR) "UP-MCC/Debug", buf, (LONG)sizeof buf, 0) >= 0 ? 1 : 0;
#else
        /* A slash is not legal in a POSIX variable name, so the host spells the same switch UP_MCC_DEBUG. */
        const char* v = getenv("UP_MCC_DEBUG");
        g_debug = v != NULL && v[0] != '\0' ? 1 : 0;
#endif
    }
    return g_debug;
}

/* I1490b S-b (up-mcc U3): the host-set log hook (struct Hook*, message = the formatted line). Amiga: CallHookPkt runs the register entry; host: h_Entry is a plain C function (hook, obj, msg). */
static void* g_hook;
void UP_SetLogHook(void* hook) {
    g_hook = hook;
}

static void hook_emit(const char* line) {
    if (g_hook == NULL) return;
#if defined(__amigaos__) || defined(AMIGA)
    CallHookPkt((struct Hook*)g_hook, NULL, (APTR)line);
#else
    /* memcpy, not a cast: ISO C has no object-to-function pointer conversion (GCC -Wpedantic rejects the cast). */
    unsigned long (*entry)(void*, void*, const void*);
    void* raw = ((struct Hook*)g_hook)->h_Entry;
    memcpy(&entry, &raw, sizeof entry);
    entry(g_hook, NULL, line);
#endif
}

void aa_log(const char* fmt, ...) {
    va_list ap;
    if (g_hook != NULL) {
        char line[256];
        va_start(ap, fmt);
        vsnprintf(line, sizeof line, fmt, ap);
        va_end(ap);
        hook_emit(line);
    }
    if (!debug_enabled()) return;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

/* I625a6: method-level trace lines go to the same hook. */
void aa_trace(const char* phase) {
    hook_emit(phase);
}
