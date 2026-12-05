/* bbmp psycle replayer (row I710u): Psycle songs (.psy, PSY2SONG / PSY3SONG) played by bbmp's csrc/psycle helper
 * (third_party/bbmp_psycle: Psycle r12005 player code, GPL-2.0-or-later, bbmp glue GPL-3.0-or-later) and Psycle's own native
 * plugins. A RENDER-kind adapter that runs the helper as a child process: the helper keeps process-wide singletons and ends
 * with _exit() by design, so it cannot live inside the host. The helper and its plugin libraries sit in "bbmp_psycle/" beside
 * this module (bin/bbmp-psycle, lib/psycle-plugins; the app plugin folder carries it whole, SEL_MODULE_DATA_DIR).
 * Protocol (bbmp-psycle.cpp): `bbmp-psycle <file> 0 <rate> [start-ms]` prints one JSON line, then s16le stereo to the end of
 * the song. Playback is streamed from the pipe; a seek restarts the helper at the new position. */
#define _GNU_SOURCE
#include <selecta/plugin.h>
#include <selecta/replayer.h>

#include "probe.h"

#ifndef SEL_AMIGA
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;
#else /* Amiga (I1503A): the engine is linked into this LoadSeg module and renders in-process, the whole song at start */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int bbpsy_render(const char* path, int rate, unsigned char** pcm, size_t* bytes, char* header, size_t cap, uint32_t** pos,
                 size_t* blocks); /* bbmp-psycle.cpp */

#ifdef SEL_PSY_TRACE /* debug only: one flushed line per step in DH1:psytrace.log, trap + exit catchers */
#include <exec/execbase.h>
#include <exec/tasks.h>
#include <proto/dos.h>
#include <proto/exec.h>
extern char sel_seg_start;
static char* psyt_hex(char* o, unsigned long v) {
    int i;
    for (i = 28; i >= 0; i -= 4) {
        *o++ = "0123456789abcdef"[(v >> i) & 15u];
    }
    *o++ = ' ';
    return o;
}
static void psyt_write(const char* buf, long n) {
    struct Library* DOSBase = OpenLibrary((CONST_STRPTR) "dos.library", 36);
    if (DOSBase != NULL) {
        BPTR fh = Open((CONST_STRPTR) "DH1:psytrace.log", MODE_READWRITE);
        if (fh != 0) {
            Seek(fh, 0, OFFSET_END);
            Write(fh, (APTR)buf, n);
            Close(fh);
        }
        CloseLibrary(DOSBase);
    }
}
void sel_psy_trace(const char* tag) {
    char buf[160];
    char* o = buf;
    struct Task* t = FindTask(NULL);
    unsigned long sp = (unsigned long)&buf[0];
    while (*tag != '\0' && o < buf + 60) {
        *o++ = *tag++;
    }
    *o++ = ' ';
    o = psyt_hex(o, (unsigned long)&sel_seg_start);
    o = psyt_hex(o, sp);
    o = psyt_hex(o, (unsigned long)t->tc_SPLower);
    o = psyt_hex(o, (unsigned long)t->tc_SPUpper);
    o = psyt_hex(o, (unsigned long)t);
    o = psyt_hex(o, (unsigned long)t->tc_Node.ln_Type);
    *o++ = '\n';
    if (t->tc_Node.ln_Type == NT_PROCESS) {
        psyt_write(buf, (long)(o - buf));
    }
}
static void psyt_dump(const char* tag, unsigned long a, unsigned long b, const unsigned long* sp, int n) {
    static char buf[4096];
    char* o = buf;
    int i;
    while (*tag != '\0') {
        *o++ = *tag++;
    }
    *o++ = ' ';
    o = psyt_hex(o, (unsigned long)&sel_seg_start);
    o = psyt_hex(o, a);
    o = psyt_hex(o, b);
    o = psyt_hex(o, (unsigned long)sp);
    *o++ = '\n';
    for (i = 0; i < n; i++) {
        o = psyt_hex(o, sp[i]);
        if ((i & 7) == 7) {
            *o++ = '\n';
        }
    }
    psyt_write(buf, (long)(o - buf));
}
/* seg_crt's _exit calls this before it unwinds: who called exit/abort at play time */
void sel_seg_trace_exit(const unsigned long* sp) {
    psyt_dump("EXIT", 0, 0, sp, 96);
    for (;;) {
        Wait(0);
    }
}
unsigned long psyt_trap_no, psyt_trap_pc, psyt_trap_usp;
void psyt_trap_report(void) {
    psyt_dump("TRAP", psyt_trap_no, psyt_trap_pc, (const unsigned long*)psyt_trap_usp, 96);
    for (;;) {
        Wait(0);
    }
}
void psyt_trap(void);
__asm__("	.text\n"
        "	.globl	_psyt_trap\n"
        "_psyt_trap:\n"
        "	movel	sp@+,_psyt_trap_no\n"
        "	movel	sp@(2),_psyt_trap_pc\n"
        "	movel	a0,sp@-\n"
        "	movel	usp,a0\n"
        "	movel	a0,_psyt_trap_usp\n"
        "	moveal	sp@+,a0\n"
        "	movel	#_psyt_trap_user,sp@(2)\n"
        "	rte\n"
        "_psyt_trap_user:\n"
        "	jsr	_psyt_trap_report\n");
#define PSYT(tag) sel_psy_trace(tag)
#else
#define PSYT(tag) ((void)0)
#endif
#endif

typedef struct bbpsy_state {
    const sel_host* host;
    char home[1024];  /* <module folder>/bbmp_psycle */
    char file[1100];  /* the song, written to a temp file the helper can read */
#ifdef SEL_AMIGA
    unsigned char* pcm;
    size_t pcm_bytes, pos;
    uint32_t* blocks; /* 4 per block of BBPSY_BLOCK frames: frame, order, row, pattern (bbmp-psycle.cpp g_pos) */
    size_t block_count;
#else
    pid_t pid;
    int fd;
    int posfd;        /* the helper's position records (BBMP_PSYCLE_POSFD), non-blocking */
    uint32_t frame;   /* song frame of the next PCM frame read from fd */
    uint32_t next[4]; /* a record read ahead of the PCM: frame, order, row, pattern */
    int have_next;
#endif
    uint32_t at[3]; /* order, row, pattern of the frames last rendered */
    uint32_t rate;
    uint32_t duration_ms;
    char title[256], author[256], type[96];
    sel_tag meta[5];
} bbpsy_state;

#define BBPSY_BLOCK 1024u /* frames per position record: bbmp-psycle.cpp kBlock */

#ifndef SEL_AMIGA
/* <module folder>/bbmp_psycle, or 0 when the module's folder is unknown. */
static const char g_home_anchor = 0; /* any object in this module; a function address cast to void* is not ISO C */
static int find_home(char* home, size_t cap) {
    Dl_info di;
    char* slash;
    if (dladdr(&g_home_anchor, &di) == 0 || di.dli_fname == NULL || strlen(di.dli_fname) + 16u >= cap) {
        return 0;
    }
    strcpy(home, di.dli_fname);
    slash = strrchr(home, '/');
    if (slash == NULL) {
        return 0;
    }
    strcpy(slash + 1, "bbmp_psycle");
    return 1;
}

static void stop_child(bbpsy_state* s) {
    if (s->fd >= 0) {
        close(s->fd);
        s->fd = -1;
    }
    if (s->posfd >= 0) {
        close(s->posfd);
        s->posfd = -1;
    }
    if (s->pid > 0) {
        kill(s->pid, SIGKILL);
        while (waitpid(s->pid, NULL, 0) < 0 && errno == EINTR) {
        }
        s->pid = 0;
    }
}

#endif

/* Value of a JSON string field of the helper's one-line header; decodes \" \\ \n \uXXXX (BMP) into UTF-8. */
static void json_str(const char* line, const char* key, char* out, size_t cap) {
    char pat[32];
    const char* p;
    size_t n = 0;
    out[0] = '\0';
    snprintf(pat, sizeof pat, "\"%s\":\"", key);
    p = strstr(line, pat);
    if (p == NULL) {
        return;
    }
    p += strlen(pat);
    while (*p != '\0' && *p != '"' && n + 4u < cap) {
        if (*p == '\\' && p[1] != '\0') {
            p++;
            if (*p == 'u' && p[1] && p[2] && p[3] && p[4]) {
                char hex[5] = {p[1], p[2], p[3], p[4], 0};
                unsigned cp = (unsigned)strtoul(hex, NULL, 16);
                if (cp < 0x80u) {
                    out[n++] = (char)cp;
                } else if (cp < 0x800u) {
                    out[n++] = (char)(0xC0u | (cp >> 6));
                    out[n++] = (char)(0x80u | (cp & 0x3Fu));
                } else {
                    out[n++] = (char)(0xE0u | (cp >> 12));
                    out[n++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
                    out[n++] = (char)(0x80u | (cp & 0x3Fu));
                }
                p += 5;
                continue;
            }
            out[n++] = *p == 'n' ? '\n' : *p;
            p++;
            continue;
        }
        out[n++] = *p++;
    }
    out[n] = '\0';
}

#ifndef SEL_AMIGA
/* Runs the helper at start_ms; reads its header line. 1 on success (a song of at least one track), else 0. */
static int run_helper(bbpsy_state* s, uint32_t start_ms) {
    char bin[1200], plugins[1200], rate[16], start[16], line[8192];
    static char posenv[] = "BBMP_PSYCLE_POSFD=3";
    char* argv[6];
    char** envp;
    size_t ne = 0, i, used = 0;
    int pfd[2], ppfd[2];
    posix_spawn_file_actions_t fa;
    stop_child(s);
    snprintf(bin, sizeof bin, "%s/bin/bbmp-psycle", s->home);
    snprintf(plugins, sizeof plugins, "BBMP_PSYCLE_PLUGINS=%s/lib/psycle-plugins", s->home);
    if (access(bin, X_OK) != 0 || pipe(pfd) != 0) {
        return 0;
    }
    if (pipe(ppfd) != 0) {
        close(pfd[0]); close(pfd[1]);
        return 0;
    }
    snprintf(rate, sizeof rate, "%u", (unsigned)s->rate);
    snprintf(start, sizeof start, "%u", (unsigned)start_ms);
    argv[0] = bin; argv[1] = s->file; argv[2] = (char*)"0"; argv[3] = rate; argv[4] = start; argv[5] = NULL;
    while (environ[ne] != NULL) {
        ne++;
    }
    envp = (char**)malloc((ne + 3u) * sizeof *envp);
    if (envp == NULL) {
        close(pfd[0]); close(pfd[1]); close(ppfd[0]); close(ppfd[1]);
        return 0;
    }
    for (i = 0; i < ne; i++) {
        envp[i] = environ[i];
    }
    envp[ne] = plugins;
    envp[ne + 1u] = posenv;
    envp[ne + 2u] = NULL;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, pfd[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addclose(&fa, pfd[0]);
    posix_spawn_file_actions_addclose(&fa, pfd[1]);
    posix_spawn_file_actions_addclose(&fa, ppfd[0]); /* before the dup2: ppfd[0] may itself be fd 3 */
    posix_spawn_file_actions_adddup2(&fa, ppfd[1], 3);
    if (ppfd[1] != 3) {
        posix_spawn_file_actions_addclose(&fa, ppfd[1]);
    }
    if (posix_spawn(&s->pid, bin, &fa, NULL, argv, envp) != 0) {
        s->pid = 0;
    }
    posix_spawn_file_actions_destroy(&fa);
    free(envp);
    close(pfd[1]);
    close(ppfd[1]);
    if (s->pid <= 0) {
        close(pfd[0]);
        close(ppfd[0]);
        return 0;
    }
    s->fd = pfd[0];
    s->posfd = ppfd[0];
    fcntl(s->posfd, F_SETFL, fcntl(s->posfd, F_GETFL) | O_NONBLOCK); /* records run ahead of the PCM; take only what is there */
    s->frame = (uint32_t)((uint64_t)start_ms * s->rate / 1000u);   /* the helper skips to the same frame */
    s->have_next = 0;
    while (used + 1u < sizeof line) { /* the header line, byte by byte: the PCM that follows stays in the pipe */
        char c;
        ssize_t n = read(s->fd, &c, 1);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0 || c == '\n') {
            break;
        }
        line[used++] = c;
    }
    line[used] = '\0';
    if (strstr(line, "\"tracks\":1") == NULL) {
        stop_child(s);
        return 0;
    }
    if (start_ms == 0u) {
        const char* d = strstr(line, "\"duration_ms\":");
        s->duration_ms = d != NULL ? (uint32_t)strtoul(d + 14, NULL, 10) : 0u;
        json_str(line, "title", s->title, sizeof s->title);
        json_str(line, "author", s->author, sizeof s->author);
        json_str(line, "type", s->type, sizeof s->type);
    }
    return 1;
}

#else
/* Amiga: renders the whole song in-process; reads the header line the engine wrote. 1 on success. */
static void stop_child(bbpsy_state* s) {
    free(s->pcm);
    free(s->blocks);
    s->pcm = NULL;
    s->blocks = NULL;
    s->pcm_bytes = s->pos = s->block_count = 0;
}

static int run_helper(bbpsy_state* s, uint32_t start_ms) {
    char line[8192];
    stop_child(s);
    PSYT("run_helper");
#ifdef SEL_PSY_TRACE
    FindTask(NULL)->tc_TrapCode = (APTR)(unsigned long)psyt_trap;
#endif
    if (!bbpsy_render(s->file, (int)s->rate, &s->pcm, &s->pcm_bytes, line, sizeof line, &s->blocks, &s->block_count)) {
        PSYT("render-fail");
        return 0;
    }
    PSYT("render-ok");
    s->pos = (size_t)((uint64_t)start_ms * s->rate / 1000u) * 4u;
    if (s->pos > s->pcm_bytes) {
        s->pos = s->pcm_bytes;
    }
    {
        const char* d = strstr(line, "\"duration_ms\":");
        s->duration_ms = d != NULL ? (uint32_t)strtoul(d + 14, NULL, 10) : 0u;
        json_str(line, "title", s->title, sizeof s->title);
        json_str(line, "author", s->author, sizeof s->author);
        json_str(line, "type", s->type, sizeof s->type);
    }
    return 1;
}
#endif

static void rp_close(void* state) {
    bbpsy_state* s = (bbpsy_state*)state;
    if (s != NULL) {
        const sel_host* host = s->host;
        stop_child(s);
        if (s->file[0] != '\0') {
#ifdef SEL_AMIGA
            remove(s->file);
#else
            unlink(s->file);
#endif
        }
        host->mem_free(host, s);
    }
}

static void* rp_open(const sel_song_source* src, const sel_host* host, sel_rp_info* info) {
    bbpsy_state* s;
#ifndef SEL_AMIGA
    const char* tmp;
    int fd;
#endif
    size_t off = 0;
    if (src->stream != NULL || src->data == NULL || !bbpsy_is_psy(src->data, src->size)) {
        return NULL;
    }
    s = (bbpsy_state*)host->mem_alloc(host, sizeof *s, SEL_MEM_FAST);
    if (s == NULL) {
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->host = host;
#ifndef SEL_AMIGA
    s->fd = -1;
    s->posfd = -1;
#endif
#ifdef SEL_AMIGA
    { /* the engine reads the song by path: T: is the Amiga temp volume */
        static unsigned counter;
        FILE* f;
        snprintf(s->file, sizeof s->file, "T:selecta_psy_%u", ++counter);
        f = fopen(s->file, "wb");
        if (f == NULL) {
            s->file[0] = '\0';
            rp_close(s);
            return NULL;
        }
        off = fwrite(src->data, 1, src->size, f);
        fclose(f);
    }
#else
    tmp = getenv("TMPDIR");
    snprintf(s->file, sizeof s->file, "%s/selecta_psy_XXXXXX", tmp != NULL && tmp[0] != '\0' ? tmp : "/tmp");
    fd = mkstemp(s->file);
    if (fd < 0) {
        s->file[0] = '\0';
        rp_close(s);
        return NULL;
    }
    while (off < src->size) {
        ssize_t n = write(fd, src->data + off, src->size - off);
        if (n <= 0) {
            break;
        }
        off += (size_t)n;
    }
    close(fd);
#endif
#ifdef SEL_AMIGA
    if (off != src->size) {
        rp_close(s);
        return NULL;
    }
#else
    if (off != src->size || !find_home(s->home, sizeof s->home)) {
        rp_close(s);
        return NULL;
    }
    {
        char bin[1200];
        snprintf(bin, sizeof bin, "%s/bin/bbmp-psycle", s->home);
        if (access(bin, X_OK) != 0) { /* no helper beside the module: not a player */
            rp_close(s);
            return NULL;
        }
    }
#endif
    info->voice_count = 0;
    info->subsong_count = 1;
    info->default_subsong = 0;
    info->timebase_hz = 0;
    return s;
}

static int rp_start(void* state, uint32_t subsong, uint32_t rate, const sel_voices* voices) {
    bbpsy_state* s = (bbpsy_state*)state;
    (void)voices;
    if (rate < 8000u || rate > 192000u || subsong != 0u) {
        return 0;
    }
    s->rate = rate;
    return run_helper(s, 0u);
}

static uint32_t rp_render(void* state, int16_t* out, uint32_t frames) {
    bbpsy_state* s = (bbpsy_state*)state;
#ifdef SEL_AMIGA
    size_t n = s->pcm_bytes - s->pos;
    if (n > (size_t)frames * 4u) {
        n = (size_t)frames * 4u;
    }
    if (n > 0u) {
        memcpy(out, s->pcm + s->pos, n);
        s->pos += n;
    }
    if (s->block_count != 0u && s->pos >= 4u) { /* the block of the last frame rendered */
        size_t b = (s->pos / 4u - 1u) / BBPSY_BLOCK;
        if (b >= s->block_count) {
            b = s->block_count - 1u;
        }
        memcpy(s->at, s->blocks + b * 4u + 1u, sizeof s->at);
    }
    return (uint32_t)(n / 4u);
#else
    size_t want = (size_t)frames * 4u, got = 0;
    while (s->fd >= 0 && got < want) {
        ssize_t n = read(s->fd, (char*)out + got, want - got);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            break;
        }
        got += (size_t)n;
    }
    s->frame += (uint32_t)(got / 4u);
    for (;;) { /* apply every record whose block has started playing; the helper writes it before that block's PCM */
        if (!s->have_next) {
            if (s->posfd < 0 || read(s->posfd, s->next, sizeof s->next) != (ssize_t)sizeof s->next) {
                break;
            }
            s->have_next = 1;
        }
        if (s->next[0] >= s->frame) {
            break;
        }
        memcpy(s->at, s->next + 1, sizeof s->at);
        s->have_next = 0;
    }
    return (uint32_t)(got / 4u);
#endif
}

static int rp_seek(void* state, uint32_t ms) {
#ifdef SEL_AMIGA
    bbpsy_state* s = (bbpsy_state*)state;
    if (s->pcm == NULL) {
        return 0;
    }
    s->pos = (size_t)((uint64_t)ms * s->rate / 1000u) * 4u;
    if (s->pos > s->pcm_bytes) {
        s->pos = s->pcm_bytes;
    }
    return 1;
#else
    return run_helper((bbpsy_state*)state, ms);
#endif
}

static int rp_position(void* state, sel_rp_position* out) {
    const bbpsy_state* s = (const bbpsy_state*)state;
    out->order = s->at[0];
    out->row = s->at[1];
    out->pattern = s->at[2];
    return 1;
}

static const sel_tag* rp_metadata(void* state) {
    bbpsy_state* s = (bbpsy_state*)state;
    uint32_t n = 0;
    if (s->title[0] != '\0') {
        s->meta[n].tag = SEL_META_TITLE;
        s->meta[n++].value = (uintptr_t)s->title;
    }
    if (s->author[0] != '\0') {
        s->meta[n].tag = SEL_META_AUTHOR;
        s->meta[n++].value = (uintptr_t)s->author;
    }
    s->meta[n].tag = SEL_META_FORMAT;
    s->meta[n++].value = (uintptr_t)(s->type[0] != '\0' ? s->type : "Psycle");
    if (s->duration_ms != 0u) {
        s->meta[n].tag = SEL_META_DURATION_MS;
        s->meta[n++].value = (uintptr_t)s->duration_ms;
    }
    s->meta[n].tag = SEL_TAG_END;
    s->meta[n].value = 0;
    return s->meta;
}

static sel_tag g_hooks[15];
static sel_tag g_desc[5];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    size_t n;
    if (host_api < 1u) {
        return NULL;
    }
    n = bbpsy_static_hooks(g_hooks); /* probe.c: shared with the Amiga manifest (I427e) */
    bbpsy_set_tag(&g_hooks[n++], SEL_RP_OPEN, SEL_TAG_FN(rp_open));
    bbpsy_set_tag(&g_hooks[n++], SEL_RP_CLOSE, SEL_TAG_FN(rp_close));
    bbpsy_set_tag(&g_hooks[n++], SEL_RP_START, SEL_TAG_FN(rp_start));
    bbpsy_set_tag(&g_hooks[n++], SEL_RP_RENDER, SEL_TAG_FN(rp_render));
    bbpsy_set_tag(&g_hooks[n++], SEL_RP_SEEK, SEL_TAG_FN(rp_seek));
    bbpsy_set_tag(&g_hooks[n++], SEL_RP_POSITION, SEL_TAG_FN(rp_position));
    bbpsy_set_tag(&g_hooks[n++], SEL_RP_METADATA, SEL_TAG_FN(rp_metadata));
    bbpsy_set_tag(&g_hooks[n], SEL_TAG_END, 0);

    bbpsy_set_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    bbpsy_set_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "bbmp_psycle");
    bbpsy_set_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    bbpsy_set_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    bbpsy_set_tag(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
