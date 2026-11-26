---
date: 2026-11-25
row: I1530c-settings
plan: thoughts/shared/plans/2026-11-25-pi-offload.md section 1 (B1, B2, B3)
status: code done, build and tests pending
---

# I1530c-settings: Raspberry Pi helper settings, Find, health

## State

- Branch `worktree-agent-a109c8964763e58db`. Code is in commit 1674d75b and the ledger change is in commit 0676c13c. Not merged.
- Builds are queued behind four other heavy jobs in buildq. They run in the background via `scratchpad/build_pi.sh`, which does a host build, ctest (pi-helper, uim-pref-rows, uim-actions, commands), a build/sdl selecta build for desktop_ui.c and a build/amiga 68020 build.
- The result goes to `/private/tmp/claude-501/-Users-spot-Code-MusicPlayer/0fda0ae8-8cc5-47a2-bc0f-97ec166aa2ad/scratchpad/pi_build_result.txt`: `PASS`, or a `FAIL: <step>` line. The log is `pi_build.log` beside it.
- Disk was 3.3 GB free at the start. Three fresh build trees in the worktree can fill it, and an ENOSPC shows up as a build FAIL.

## What landed

- **Prefs:**
  - `pi.address` (empty, which means no Pi), `pi.port` (8731) and `pi.key`. The key is a plain pref like `sources.youtube_relay_key`.
  - Feature toggles `pi.decode`, `pi.catalogue`, `pi.covers`, `pi.sources`, `pi.record` and `pi.scrobble`, all off.
- **Settings rows:** nine rows in `g_pref_rows` on every machine. `SEL_UIM_PREF_ROWS_MAX` goes from 28 to 40.
- **PI_FIND command (`sel_pi_find`):**
  - Broadcasts `SELECTA-PI?` to UDP 8732 and waits 1 s. The first valid reply fills `pi.address` and `pi.port`, saves prefs and resets the health cache.
  - It writes one status line to `sel_state.pi_status` and bumps `pi_serial`.
  - It runs on a thread on the host. On the Amiga it runs inline and blocks the pump for up to 1 s (shortcut comment in engine.c).
- **Health cache (`sel_pi_available`):** probes GET `/health` once per address and port per session (4 entries). The down line comes from `sel_pi_down_line()`. Nothing calls it yet; the first caller is I1530d.
- **Sockets:** UDP open, broadcast, send and recv in `src/core/posix/net.c`, and SO_BROADCAST in `src/core/amiga/net.c`.
- **UIs:** a "Raspberry Pi Helper" row with a "Find Raspberry Pi Helper" button in the desktop, text and MUI Settings. The label and status helpers are shared in `uimodel/support`.
- **Desktop bug fixed:** `set_rect[24]`, `set_reset[24]` and the `i < 24u` draw loop now use `SEL_UIM_PREF_ROWS_MAX`. With 28 host rows, the old limit would overflow the arrays and drop rows.
- **Test:** `tests/net/pi_helper_test.c`, registered as ctest `pi-helper`. It covers the parser, the feature list and the health cache with a fake probe.

## Unverified

- None of the code has been compiled or tested yet.
- Find against a real Pi on the LAN.
- The Amiga rig (no rig run was requested), including the MUI Settings window height with 22 Amiga rows.
- The format target (clang-format) has not run.
- Whether the desktop row text clips at small widths.

## Resume

When the result file exists:

- **PASS:** run `git merge --no-ff` to main, tick the ledger row with the ctest names, `git worktree remove` the worktree (this also removes its build trees) and delete `pi_build.log`.
- **FAIL:** fix the named step on this branch.
