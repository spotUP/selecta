/* I1223f: see include/selecta/uimodel/support.h. */
#include <selecta/uimodel/support.h>

#include <stdio.h>

const char* sel_uim_support_label(unsigned have, unsigned total) {
    if (total != 0u && have >= total) {
        return "Support Files Installed";
    }
    return have == 0u ? "Download Support Files" : "Download Missing Support Files";
}

int sel_uim_support_enabled(int consent, unsigned have, unsigned total) {
    return consent != 0 && have < total;
}

void sel_uim_support_status(int consent, unsigned have, unsigned total, int result, char* out, size_t n) {
    if (n == 0u) {
        return;
    }
    if (result == 3) {
        snprintf(out, n, "Download failed: offline or server error");
    } else if (result == 4) {
        snprintf(out, n, "Download refused: checksum mismatch");
    } else if (result == 5) {
        snprintf(out, n, "Download failed: cache folder not writable");
    } else if (have < total && !consent) {
        snprintf(out, n, "Turn on Support Downloads in Settings first");
    } else {
        snprintf(out, n, "%u of %u files installed", have, total);
    }
}

const char* sel_uim_pi_status(const char* last, const char* address) {
    if (last != NULL && last[0] != '\0') {
        return last;
    }
    return address == NULL || address[0] == '\0' ? "Not set: Selecta plays without it" : "Set by hand";
}
