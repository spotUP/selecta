# I1495 signup -> DEViLBOX message
Branch i1495-signup (worktree ../MusicPlayer-i1495). Server refuses all signups (403), so Create Account no longer posts.
- Shared text: include/selecta/uimodel/signup.h, src/uimodel/signup.c (sel_uim_signup_text, sel_uim_signup_url = https://devilbox.uprough.net/, SEL_SHARE_DEVILBOX_BASE value).
- Desktop: toggle "Create Account Instead" shows the message in the error line; submit button reads "Open DEViLBOX" and opens the URL (desk_open_url). Never posts signup.
- MUI: same, via mui_open_url.
- Text UI: pressing c at the account prompt shows the message in the status line; no form, no link opener in text UI (URL printed).
- Login unchanged. sel_engine_account_post signup=1 path is now unreachable from the UIs (engine/devilbox.c left alone).
- Test: tests/uimodel/signup_test.c, ctest uim-signup.
Unverified: Amiga cross build, Mac visual, MUI on real Amiga.
