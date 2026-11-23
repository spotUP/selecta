# I1223e: bbmp_ay (Beepola and friends) without C++ exceptions

Branch: worktree-agent-a2b6dc22fa7ba6eaa. Not merged.

## Result

- Amiga seg `sel_bbmp_ay` now builds with `-fno-exceptions`.
- The host tests pass: `bbmp-ay-decode` and `bbmp-beepola-decode`, 2/2. These cover a good song, refusal of a truncated `.bbsong`, and the integer sound path (1775713 frames, unchanged).
- Rig 2: **NOT RUN**. When I checked at 11:28, rig 2 was owned by another session (`build/rig2/owner.json` purpose "Release Packer session: packer-cli window and build test", fs-uae pid 19805, started 11:17). I left it alone.

## Throw/try/catch inventory (grep count, before the change)

| File | throw | try/catch sites |
|---|---|---|
| third_party/bbmp_ay/aychip.cpp | 2 (Refused) | 0 |
| third_party/bbmp_ay/beepola_engine.cpp | 40 (20 Refused; 20 control flow) | 9 |
| third_party/bbmp_ay/fls_engine.cpp | 16 | 2 |
| third_party/bbmp_ay/fxm_engine.cpp | 16 | 2 |
| third_party/bbmp_ay/stc_cr.cpp | 9 | 0 |
| plugins/replayers/bbmp_ay/shim.cpp | 0 | 2 |
| tests/m3/beepola_int_sound.cpp | 0 | 1 |

Total: 83 throws.

- The control-flow faults are SongOver, Unplayable, Stopped, BackToLoop, NoteOver, DrumOver and Broken.
- BackToLoop is thrown from Savage::tick on every loop.
- These faults leave from inside about 925 `step()` call sites. Real error returns would have meant threading a status through all of those calls, so I did not use them.

Second count, from the compiler:
- The Amiga build compiles with `-fno-exceptions`. Any `throw` or `try` left in the source would be a compile error.
- A host `-fsyntax-only -fno-exceptions` check passed for all five engines, and for beepola plus the shim with `BBAY_NO_THREADS BBAY_INT_SOUND`.

## Fix

The change is in `engine.h`:
- `enum Fault` replaces the exception structs.
- `ay::fail(code)` does a `longjmp` to the innermost `ay::attempt(f)`. `attempt()` returns 0 on success or the fault code.
- `ay::caught(code, f)` handles one fault code and passes any other code on to the outer attempt.
- The catch stack is `thread_local` on the host, because Beepola's second pass runs on a `std::thread`. Under `BBAY_NO_THREADS` it is a plain static.
- The host uses the same mechanism as the Amiga, so the host tests exercise the Amiga code path.

`fail()` runs no destructors. These frames free their heap first:
- the `refuse()` lambdas in `Beepola::open` and the fxm open;
- `Output::flush`, which unlocks its mutex before `kStopped`;
- `second_pass`, whose objects now live outside the attempt;
- the shim, which owns `bbay*` outside the attempt.

The refusal messages were never read (no `what()` caller), so they remain only as a source-only argument. CMake now passes `-fno-exceptions` for `bbmp_ay_engine` and `sel_seg_bbmp_ay` on Amiga. The host flags are unchanged.

## Amiga build

The build is `build/amiga`, Release, `cmake/amiga-68020.cmake`, target `sel_seg_bbmp_ay`. It exits with code 0, and `Players/sel_bbmp_ay` is 324008 bytes.

objdump and nm show:
- Sections are only `.text .data .bss`: no `.eh_frame` and no `.gcc_except_table`.
- There is no `___init_eh` and no EH_FRAME symbol.
- `_setjmp`/`_longjmp` come from libnix.

## Unverified / edges

- **Rig.** Rig behaviour has not been checked: whether plastic_galaxy plays without a reset, and whether the truncated file is refused without a reset. The earlier run had also reset on the good song, which pointed at seg init. Whether removing the eh frames cures that is unproven.
- **libstdc++ throw paths.** `___cxa_throw`, `___cxa_begin_catch` and the libgcc `___register_frame*` functions are still linked into the seg. They come from the prebuilt libstdc++ `__throw_*` helpers (for example bad_alloc and vector length_error). With no frames registered, any such throw on Amiga would crash rather than refuse.
- **bad_alloc on the host.** The host shim no longer catches `std::bad_alloc`; before, it turned into a nullptr.
- **Small leak.** A truncated file refused in `read_song` leaks two small strings, because fail() skips their destructors.
- **Build dirs.** `build/host` (937 MB) and `build/amiga` (36 MB) in the worktree were deleted after the run. A merge needs a rebuild from main anyway. A copy of the seg is kept at `/private/tmp/claude-501/-Users-spot-Code-MusicPlayer/da402ac1-1464-4ebd-8abd-c6398686cd06/scratchpad/i1223e-sel_bbmp_ay`.

## Rig steps for the next run (rig 2, free)

1. `UPTERM_RIG=2 rig.py start --ram 256 --purpose "Selecta I1223e: Beepola no-exceptions check"`.
2. Use `ami.py put` to copy the Amiga `selecta-cli` and `Players/sel_bbmp_ay` to the rig, plus plastic_galaxy.bbsong, a 40-byte truncated copy, and the three Beepola data files (into `<cache>/support`).
3. Run `selecta-cli render` on each song.
4. Stop the rig 5 s after the last command.

## Commits

- f281a45a Build bbmp_ay without C++ exceptions on Amiga (I1223e)
- this report
