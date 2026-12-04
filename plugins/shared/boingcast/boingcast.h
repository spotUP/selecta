/* BoingCast client (row BOINGCAST-AMIGA): drives the BoingCast commodity (AHI mode that streams to AirPlay and Google
 * Cast) through its ARexx port BOINGCAST. Reply parsing is portable and host-tested; the port send exists on the Amiga
 * only, elsewhere boingcast_present() is 0 and every call fails, so non-Amiga builds compile unchanged. */
#ifndef SEL_BOINGCAST_H
#define SEL_BOINGCAST_H
#include <stddef.h>

#define BC_MAX_RECEIVERS 6u /* the receiver picker offers this many (one requester button each) */
#define BC_NAME_MAX 48u

typedef enum { BC_UNKNOWN = 0, BC_IDLE, BC_CONNECTING, BC_STREAMING, BC_ERROR } bc_state;

typedef struct {
    bc_state state;
    char receiver[BC_NAME_MAX]; /* "" when none */
} bc_status;

typedef struct {
    unsigned n;
    char name[BC_MAX_RECEIVERS][BC_NAME_MAX];
} bc_receivers;

/* Portable parsing. LIST: one receiver per line (blank lines skipped, surplus ignored). STATUS: first word is the state
 * (case ignored), the rest, minus separators and quotes, is the receiver. Both return 1 when something was read. */
int bc_parse_list(const char* reply, bc_receivers* out);
int bc_parse_status(const char* reply, bc_status* out);
const char* bc_state_name(bc_state s);
/* 1 when the open output id can carry BoingCast (only AHI; Paula, paula14 and Paula-direct players bypass it). */
int bc_output_ok(const char* output_id);

/* Port access (Amiga; stubs elsewhere). present: the BOINGCAST port exists. cmd: sends one line, copies the result
 * string to out (may be NULL), returns the ARexx rc, or -1 when the port is absent or the send failed. */
int bc_present(void);
int bc_cmd(const char* line, char* out, size_t cap);

/* Wrappers; 1 on success. Receiver names with a double quote are refused (the ARexx line could not carry them). */
int bc_list(bc_receivers* out);
int bc_connect(const char* name);
int bc_stop(void);
int bc_get_status(bc_status* out);
int bc_title(const char* text);

/* Song-change follower: send "artist - title" once per change. Call each UI refresh with streaming = 1 while
 * connected; a new text is sent once and remembered. Returns 1 when a TITLE was sent. */
typedef struct {
    char last[160];
} bc_follow;
int bc_title_follow(bc_follow* f, int streaming, const char* artist, const char* title);
#endif
