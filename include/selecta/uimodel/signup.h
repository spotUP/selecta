/* I1495: the words for Create Account. The live server refuses every signup (403 "Signup is only available through
 * DEViLBOX"), so all three UIs show this text and the DEViLBOX link instead of a form. Pure C99. */
#ifndef SELECTA_UIMODEL_SIGNUP_H
#define SELECTA_UIMODEL_SIGNUP_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Where an account is created. */
const char* sel_uim_signup_url(void);
/* Writes "Accounts are created in DEViLBOX at <url>. Then log in here." into out (cap bytes, truncated). */
void sel_uim_signup_text(char* out, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
