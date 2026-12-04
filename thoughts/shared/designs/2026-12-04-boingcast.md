# BoingCast streaming from Selecta on Amiga (BOINGCAST-AMIGA)

## What
BoingCast (Apache-2.0) is an AHI audio mode plus a commodity that streams AHI output to AirPlay 2/1 and Google Cast. It has a public ARexx port `BOINGCAST` (LIST, CONNECT "name", STOP, STATUS, TITLE "text", VOLUME n). Selecta only drives that port; it ships no streaming code (Johan: "Use it + ARexx picker"). Research: thoughts/shared/research/2026-11-01-airplay-chromecast.md.

## Where
- `plugins/shared/boingcast/boingcast.{h,c}`: portable reply parsing (`bc_parse_list`, `bc_parse_status`), output gate (`bc_output_ok`: only `ahi`), wrappers (list, connect, stop, get_status, title) and the song-change follower `bc_title_follow` ("artist - title", sent once per change). Host builds get stubs: `bc_present()` is 0, every send fails.
- `plugins/shared/boingcast/boingcast_amiga.c`: the only outgoing ARexx code in Selecta: `FindPort` under Forbid, `CreateRexxMsg`, argstring in ARG0, `RXCOMM|RXFF_RESULT`, wait for the reply, result string copied out. No earlier outgoing helper existed (arexx_amiga.c is the incoming port).
- MUI: menu `Output > Stream to...` (item id `CTL_STREAM`), built only if the port exists. One requester: status line, one button per receiver (max 6), Stop Streaming while streaming, Cancel.
- Text UI: key `B` (action `stream`, `src/uimodel/keybind.c`) opens a menu overlay (receivers plus Stop Streaming); status line says why it refused.
- Test: `tests/engine/boingcast_test.c`, ctest `boingcast-parse`.

## Limits
- Output switch: the existing engine verb `OUTPUT <id>` (commands.def "Select Output") now swaps the open output at runtime through the app's output-switch callback (`switch_output`, the path I532 uses for PCM songs); a failed swap reports `output_switch_failed` and keeps the old output. When the open output is not `ahi`, MUI (requester) and text UI (menu) offer "Switch to AHI and stream": send `OUTPUT ahi`, then continue to the receiver list and CONNECT. The song keeps playing at its engine position; the device is closed and reopened, so a short stretch of audio is dropped. A Paula-direct (voice sink) song stays on Paula until the next song, so it is not streamed. The swap is applied on the engine's next pump, so CONNECT may precede it by one pump. Test: ctest `boingcast-output-verb` (pcm_route_test verb).
- The menu entry is decided when the menu is built; starting BoingCast later needs a UI restart (text UI checks at key press).
- Sends block the UI task until BoingCast replies; a hung BoingCast freezes the UI.
- The STATUS and LIST reply formats are not verified against a running BoingCast (README only): the parser takes one receiver per LIST line and a leading state word (idle, connecting, streaming, error) for STATUS. Check on the rig with BoingCast installed.
- Receivers beyond 6 are not offered; names with a double quote are refused.
- TITLE is sent from the UI refresh/step while a connection made through Selecta is open; a stream started elsewhere gets no titles. VOLUME is not used.
- Not built or run on Amiga: only `-fsyntax-only` with the m68k compiler on mui_ui.c, boingcast.c, boingcast_amiga.c.
