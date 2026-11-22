/* I1495: the shared Create Account message. */
#include <selecta/uimodel/signup.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    char out[160], tiny[8];
    int fail = 0;
    sel_uim_signup_text(out, sizeof out);
    if (strstr(out, "DEViLBOX") == NULL || strstr(out, sel_uim_signup_url()) == NULL || strncmp(sel_uim_signup_url(), "https://", 8) != 0) {
        printf("FAIL text \"%s\"\n", out);
        fail++;
    }
    sel_uim_signup_text(tiny, sizeof tiny);
    if (strlen(tiny) != sizeof tiny - 1u) {
        printf("FAIL truncation \"%s\"\n", tiny);
        fail++;
    }
    sel_uim_signup_text(NULL, 0u);
    if (fail == 0) printf("uim_signup_ok\n");
    return fail != 0;
}
