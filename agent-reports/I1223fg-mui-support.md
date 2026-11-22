# I1223f(g) MUI Support Files row
Design doc: none covers Settings (2026-11-18-mui-twins doc has no Settings section).
Built: plugins/ui/mui/mui_ui.c. Settings window gets a "Support Files" row (grid label + status text + "Download Support Files" button, CTL_SUPPORT_GET 0x281B).
Reuses sel_uim_support_status/label/enabled; consent from pref library.support_downloads via host->config_get; have/total/result from sel_state.
mui_support_sync runs in mui_refresh while Settings is open (status text, caption, MUIA_Disabled when consent off or nothing missing). SUPPORT_GET "beepola" "count" sent on each open; "get" sent on press only if enabled (as desktop).
Verified: Amiga cross build of target sel_plugin_mui_ui, -Werror, clean. Not verified: layout/look on the rig, button behaviour, host test (no MUI host test exists; dui settings test is desktop-only). Row sits after the pref rows, before About.
