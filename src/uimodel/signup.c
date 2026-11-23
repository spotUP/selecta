/* I1495: shared Create Account message (see signup.h). */
#include <selecta/uimodel/signup.h>

#include <stdio.h>

const char* sel_uim_signup_url(void) { return "https://devilbox.uprough.net/"; }

void sel_uim_signup_text(char* out, size_t cap) {
    if (out != NULL && cap > 0u) {
        snprintf(out, cap, "Accounts are created in DEViLBOX at %s then log in here.", sel_uim_signup_url());
    }
}
