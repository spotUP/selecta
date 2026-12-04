/* BoingCast ARexx send (Amiga): one RexxMsg to the public port BOINGCAST, wait for its reply. The UI task blocks for
 * the reply (BoingCast answers at once; CONNECT returns when the connect is started, not finished). */
#ifdef __amigaos__
#include "boingcast.h"
#include <exec/memory.h>
#include <exec/ports.h>
#include <proto/exec.h>
/* Own library base: arexx_amiga.c defines the global RexxSysBase, and both land in the selecta executable. The rename
 * makes proto/rexxsyslib.h and its inline calls use this file's base, so neither file can close the other's. */
#define RexxSysBase bc_RexxSysBase
#include <proto/rexxsyslib.h>
#include <rexx/storage.h>
#include <string.h>

/* Strong definition: keeps the library open here, so a missing rexxsyslib only turns this off. */
struct RxsLib* RexxSysBase = NULL;

int bc_present(void) {
    struct MsgPort* p;
    Forbid();
    p = FindPort((CONST_STRPTR) "BOINGCAST");
    Permit();
    return p != NULL;
}

int bc_cmd(const char* line, char* out, size_t cap) {
    struct MsgPort* reply;
    struct RexxMsg* m;
    int rc = -1;
    if (out != NULL && cap > 0) out[0] = '\0';
    if (!bc_present()) return -1;
    RexxSysBase = (struct RxsLib*)OpenLibrary((CONST_STRPTR) "rexxsyslib.library", 0);
    if (RexxSysBase == NULL) return -1;
    reply = CreateMsgPort();
    m = reply != NULL ? CreateRexxMsg(reply, (CONST_STRPTR) "rexx", (CONST_STRPTR) "BOINGCAST") : NULL;
    if (m != NULL) {
        m->rm_Action = RXCOMM | RXFF_RESULT;
        ARG0(m) = CreateArgstring((CONST_STRPTR)line, (ULONG)strlen(line));
        if (ARG0(m) != NULL) {
            struct MsgPort* port;
            Forbid();
            port = FindPort((CONST_STRPTR) "BOINGCAST");
            if (port != NULL) PutMsg(port, (struct Message*)m);
            Permit();
            if (port != NULL) {
                (void)WaitPort(reply);
                (void)GetMsg(reply);
                rc = (int)m->rm_Result1;
                if (rc == 0 && m->rm_Result2 != 0 && out != NULL && cap > 0) {
                    const char* s = (const char*)m->rm_Result2;
                    size_t n = LengthArgstring((CONST_STRPTR)s);
                    if (n >= cap) n = cap - 1u;
                    memcpy(out, s, n);
                    out[n] = '\0';
                }
                if (rc == 0 && m->rm_Result2 != 0) DeleteArgstring((STRPTR)m->rm_Result2);
            }
            DeleteArgstring((STRPTR)ARG0(m));
        }
        DeleteRexxMsg(m);
    }
    if (reply != NULL) DeleteMsgPort(reply);
    CloseLibrary((struct Library*)RexxSysBase);
    RexxSysBase = NULL;
    return rc;
}
#endif
