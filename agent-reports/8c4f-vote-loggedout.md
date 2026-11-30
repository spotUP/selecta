# 8c4f: vote circles logged out, hover flicker

Branch `fix/8c4f-vote-loggedout`, commit 1be334713. Not merged yet.

## VOTE-LOGGEDOUT-8C4F

Cause: when the user was logged out, a vote on a DEViLBOX-shared song (a remote source such as modland) did three things wrong:
- every UI opened the login and still sent RATE;
- the engine queued that RATE (I1500) and drew an optimistic star, which is the "delayed prompt" Johan saw;
- nothing drew the marks as disabled.

Fix:
- **Engine** (`src/engine/engine.c`): `sel_engine_account_wanted` keeps its remote-song check, and now reads the login state from a cached `g_acct_token`:
  - take ok sets it to 1;
  - logout sets it to 0;
  - the first query reads it once with `sel_devilbox_has_token`.
  The per-row check runs every frame, so the cache keeps it from reading the keystore each frame (rule 1a).
- **Desktop** (`plugins/ui/desktop/desktop_ui.c`):
  - a locked song's marks draw in `SEL_GUI_TOKEN_TEXT_DISABLED`, with no hover and no stored fill;
  - Now Playing adds a "Log in to vote" hint in `TEXT_MUTED`;
  - a click opens the login with "Log in to vote." and sends no RATE, so nothing is stored or drawn;
  - this covers the Now Playing marks and the list rows (queue, playlist, collection).
- **Text UI** (`plugins/ui/text/text_ui.c`):
  - every RATE line is checked against its song: the quoted path, else the playing song;
  - if that song is locked, the UI opens the login and sends nothing;
  - locked rows show `-----`, and Now Playing shows "Rating: Log in to vote".
- **MUI** (`plugins/ui/mui/mui_ui.c`):
  - when the song is locked, the rating cycle resets to None and the login opens;
  - the cycle has the ShortHelp "Rating. Log in to vote on DEViLBOX songs.";
  - the contract test string is updated to match.
- Local songs keep their local rating (design doc section 8). Only remote songs lock.

## VOTE-HOVER-FLICKER-8C4F

Cause: the desktop hover and hit rects were the 12 px circles only. Between two circles no rect matched, so the hot mark was -1. The preview then snapped back to the stored rating, which shows as flicker.

Fix: `rate_cell()` tiles the whole strip, split at the midpoints between marks. The edge cells stop at the outer circle edges. Hover registration, the hover fill and `rate_marks_hit` all use the cells.

The text UI uses keys and MUI uses a cycle gadget. Neither has a pointer hit test on the marks, so neither has a twin bug.

## Tests

- `tests/dui/vote_loggedout.cmake` (dui-vote-loggedout) runs logged out with a modland queue row. It checks:
  - the row reads locked=1 with stars=0;
  - a click on mark 3 gives login_opens=1, rate clicks=0 and stars=0;
  - the account dialog opens.
- `tests/dui/vote_hover_gap.cmake` (dui-vote-hover-gap) runs with a local queue row. It checks:
  - the row reads locked=0;
  - with the pointer halfway through the gap between marks 2 and 3, hot is 1 or 2;
  - a click in the gap rates (clicks=1).
- Both tests read two new dump lines: `raterow ...` and `np_rate ...`.
- Each test has its own label, so dui-ratchet is not affected.

## State

- Done:
  - desktop and text UI pass a syntax-only compile;
  - engine.c needs a generated header, so the full build checks it.
- Waiting:
  - the full build is queued in buildq;
  - when scratchpad `7a7d5567.../scratchpad/vote.rc` exists, run ctest with `-R 'dui-vote-loggedout|dui-vote-hover-gap|dui-nowplaying|dui-hover-nowplaying|dui-account-dialog|mui-contract'`.
- Unverified:
  - no test has run yet;
  - the MUI cycle has no disabled look, because MUIA_Disabled would also block the click that opens the login;
  - no Amiga build;
  - no live Mac check;
  - text UI rows lock only when the row has a key.
