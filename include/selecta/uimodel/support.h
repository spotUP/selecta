/* I1223f: the one button label and status text of the "Download support files" action (Beepola ROM and tables, Organya
 * bank), shared by the desktop, text and MUI UIs. `result` is a sel_support_result value (0 ok, 1 no consent, 2 unknown,
 * 3 fetch failed, 4 hash mismatch, 5 io error); the uimodel does not link the library, so it takes the number. */
#ifndef SELECTA_UIMODEL_SUPPORT_H
#define SELECTA_UIMODEL_SUPPORT_H

#include <stddef.h>

/* Button caption: "Download Support Files", "Download Missing Support Files" (some present), "Support Files Installed". */
const char* sel_uim_support_label(unsigned have, unsigned total);
/* 1 when the button may be pressed: consent on and something is missing. Consent off keeps it disabled. */
int sel_uim_support_enabled(int consent, unsigned have, unsigned total);
/* Status line under the button, e.g. "2 of 3 files installed", "Turn on Support Downloads in Settings first",
 * "Download failed: offline or server error", "Download refused: checksum mismatch". */
void sel_uim_support_status(int consent, unsigned have, unsigned total, int result, char* out, size_t n);

/* I1530c: the Raspberry Pi helper row under the pref rows (plan 2026-11-25-pi-offload.md B1). The button sends PI_FIND;
 * the status is the engine's last answer (sel_state.pi_status), else what the address pref says. */
#define SEL_UIM_PI_ROW_LABEL "Raspberry Pi Helper"
#define SEL_UIM_PI_FIND_LABEL "Find Raspberry Pi Helper"
const char* sel_uim_pi_status(const char* last, const char* address);

#endif
