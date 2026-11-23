/* I1223f: consent gate of sel_support_get_plugin (no request without consent, cache counted offline) and the
 * sel_uim_support_* label/enabled/status text. The manifest points at an unreachable URL: a request would fail loudly. */
#include "support.h"

#include <selecta/uimodel/support.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

char* mkdtemp(char* tmpl); /* not declared under strict -std=c99; POSIX, in libc */

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

#define SHA "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"

int main(void) {
    char dir[] = "/tmp/uim_support_XXXXXX", p[256], man[256], cmd[300];
    FILE* f;
    unsigned total = 0, have;
    sel_support_result w;
    char s[96];

    CHECK(mkdtemp(dir) != NULL);
    snprintf(p, sizeof p, "%s/support", dir);
    mkdir(p, 0700);
    snprintf(p, sizeof p, "%s/support/a.bin", dir);
    f = fopen(p, "wb");
    fwrite("abc", 1, 3, f);
    fclose(f);
    snprintf(man, sizeof man, "%s/manifest.tsv", dir);
    f = fopen(man, "wb");
    fputs("t\ta.bin\thttp://127.0.0.1:9/a\t3\t" SHA "\t0\t0\t-\tzz\tl\n"
          "t\tb.bin\thttp://127.0.0.1:9/b\t3\t" SHA "\t0\t0\t-\tzz\tl\n", f);
    fclose(f);
    setenv("SELECTA_SUPPORT_MANIFEST", man, 1);

    /* no consent: the cached file counts, the missing one is NO_CONSENT, nothing is requested */
    have = sel_support_get_plugin(dir, "zz", 0, &total, &w);
    CHECK(have == 1 && total == 2 && w == SEL_SUPPORT_NO_CONSENT);
    have = sel_support_get_plugin(dir, "nope", 1, &total, &w);
    CHECK(have == 0 && total == 0 && w == SEL_SUPPORT_UNKNOWN);
    have = sel_support_get_plugin(dir, "zz", 1, &total, &w); /* consent on, server unreachable */
    CHECK(have == 1 && w == SEL_SUPPORT_FETCH);

    CHECK(strcmp(sel_uim_support_label(0, 3), "Download Support Files") == 0);
    CHECK(strcmp(sel_uim_support_label(2, 3), "Download Missing Support Files") == 0);
    CHECK(strcmp(sel_uim_support_label(3, 3), "Support Files Installed") == 0);
    CHECK(!sel_uim_support_enabled(0, 0, 3) && sel_uim_support_enabled(1, 0, 3) && !sel_uim_support_enabled(1, 3, 3));
    sel_uim_support_status(0, 0, 3, 1, s, sizeof s);
    CHECK(strstr(s, "Turn on") != NULL);
    sel_uim_support_status(1, 2, 3, 0, s, sizeof s);
    CHECK(strcmp(s, "2 of 3 files installed") == 0);
    sel_uim_support_status(1, 0, 3, 3, s, sizeof s);
    CHECK(strstr(s, "failed") != NULL);

    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    (void)system(cmd);
    if (failures == 0) {
        printf("uim_support_ok\n");
    }
    return failures != 0;
}
