---
date: 2026-11-24
author: spot (agent aa881003, session musicplayer-4e)
row: I285p
status: design, decisions open (section 9)
extends:
  - thoughts/shared/plans/2026-10-26-youtube-source.md sections 2, 2.1, 3, 4
  - thoughts/shared/designs/2026-11-23-i285g-youtube-video.md sections 11, 12
  - thoughts/shared/designs/2026-11-20-i1465-i1468-source-independent-metadata.md section 3
---

# Other sites through yt-dlp (I285p): SoundCloud, Bandcamp, Mixcloud, Vimeo and any pasted link

Johan 2026-11-24 chose: "SoundCloud, Bandcamp and more through the same helper; design the source plugin first."
Design only; nothing here is built or tested. Every file:line below was read on main at 52537d96.

## 1. What exists (search and reuse first)

Searched: `grep -rn "yt-dlp\|yt_dlp" src plugins`, the `sel_source` struct, the plugin descriptor helper, the paste path,
the fan-out cap, the Sources hint, the youtube net tests.

| Piece | Where | Reusable for other sites? |
|---|---|---|
| Source plugin, all yt-dlp code | `plugins/sources/youtube/youtube.c` (716 lines), built only `if(NOT SEL_AMIGA)` (`plugins/sources/youtube/CMakeLists.txt`) | Most of it, after extraction (section 2.2) |
| PATH setup for Finder launches, exit 127 when absent | `youtube.c:27-30` `YTDLP_PATH_SETUP` | yes, as is |
| Shell quoting of a query | `youtube.c:52` `quote_into` | yes |
| Login (cookies-from-browser) from a fixed list | `youtube.c:84` `login_flag` | yes; pref name is youtube-specific (section 9 D6) |
| Helper spawn under a 60 s alarm, stats counters | `youtube.c:99` `helper_open`, `:115` `helper_close`, `:646` `yt_stats` | yes |
| Flat JSON entry reader (`id`, `title`, `uploader`, `channel`) | `youtube.c:136-196`, `:268` `read_entries` (rejects ids that are not 11 chars, `:290`) | yes once the id check is a callback |
| Title tidy ("Artist - Title (Official Video)") | `youtube.c:198-266` | YouTube and Vimeo only |
| YouTube Music search through curl | `youtube.c:393-504` | no (YouTube only) |
| Playlist import (`--flat-playlist --dump-single-json <url>`) | `youtube.c:506-533`, `expand` hook `:697` | yes: SoundCloud sets, Bandcamp albums, Mixcloud playlists |
| Warm-up of the first yt-dlp run | `youtube.c:537` | yes, one per process (shared) |
| Play pipe: yt-dlp -> ffmpeg FLAC, spool, seek by `--download-sections` | `youtube.c:605-644` | yes once the id is replaced by a URL and a spool name |
| Paste a URL: any STREAMS source's `path_in` claims it | `src/library/source.c:180-199`, called from `cmd_OPEN` `src/engine/engine.c:3966-3969` | yes, no engine change for known sites |
| Slow search cap in the All-sources fan-out | `SEL_SOURCE_SLOW_SEARCH` `include/selecta/source.h:106`, `search_cap_ms` `src/engine/engine.c:10010-10016` | yes, by flag |
| Rich search row (album, duration) | `sel_search_sink.row_ext` `include/selecta/source.h:52-55` | yes |
| `pipe:` live stream, helper failure message | `src/library/stream_open.c:612`, `src/engine/engine.c:2288-2295`, `:2952-2953` | yes, already source-neutral ("the download helper failed") |
| "yt-dlp not found" install hint | `src/uimodel/sources.c:84-86`, keyed on `r->key == "youtube"` | yes after dropping the key test (section 6) |
| Descriptor helper: ONE source per plugin file | `plugins/shared/source/descriptor.h:1-2,9-10` (static tag lists) | forces one plugin binary per source id |
| Source table limit | `SEL_SOURCE_MAX 32` (`include/selecta/source.h:14`); registered today: 3 built-ins (`source.c:114-124`) + 19 source plugins (count of `sel_add_plugin` in `plugins/sources/*/CMakeLists.txt`) = 22 | 10 free slots |
| Persistent resolver (design 11) | `thoughts/shared/designs/2026-11-23-i285g-youtube-video.md` section 11; protocol takes an 11-char `id` | needs a `url` form (section 5) |
| Host relay for the Amiga (design 12) | branch `i285i-relay`, NOT on main (no `youtube_relay` in `src` or `plugins` on main) | URL shape is `/yt/<id>.mp3`, needs a general form (section 7) |
| Fake yt-dlp tests | `tests/net/youtube_search.cmake`, `youtube_pipe.cmake`, `youtube_playlist.cmake` (shell fake first on PATH, `SELECTA_YTDLP_DIRS` hermetic hook) | copy the pattern per site class |
| catrave plays through YouTube keys | `plugins/sources/catrave/catrave.c:440` (`youtube:%s`) | unaffected; keep `youtube:` keys stable |

Not found: no thumbnail or cover code for YouTube rows (`grep ytimg` hits only DeepSID video links in
`src/library/db/art_scrape.c:816`). So YouTube search rows carry no cover today; section 4 adds it for all yt-dlp sites.

## 2. Source module (extends plan section 2)

### 2.1 Choice: one source per site, all built from one shared yt-dlp library

**Chosen: per-site sources (`soundcloud`, `bandcamp`, `mixcloud`, `vimeo`) plus one catch-all `web` source, each a thin
plugin over one shared library extracted from youtube.c.** Not one generic "yt-dlp site" source with sub-scopes.

Why:
- Everything above the source is per source id: the Search scope chip is "the id of one online source"
  (`plugins/ui/desktop/desktop_ui.c:490`), the fan-out makes one section per source (`engine.c:10010`), the Sources page has one
  row per source with its own helper state and hint (`src/uimodel/sources.c:84`), Song Information shows `Source: <name>`,
  the song key is `<source>:<path>`. A single generic source would need sub-scopes, sub-rows and sub-names in all of those
  (engine, uimodel, three UIs): more code than N thin descriptors.
- The descriptor helper allows one source per plugin file (`descriptor.h:1-2`), so "one source, many sites" cannot even be
  N ids from one plugin without changing the plugin ABI.
- Slots: 22 + 5 = 27 of 32. Fine now; section 9 D2 names the cost.
- YouTube stays its own plugin (YouTube Music search, title tidy, 11-char ids, playlists, catrave keys); it moves onto the
  shared library so the four sites and YouTube run the exact same spawn, login, resolver and play pipe.

### 2.2 Shared library `plugins/shared/source/ytdlp.{c,h}` (static lib `selecta_shared_ytdlp`)

Extracted from youtube.c without behaviour change (row P1):
- `YTDLP_PATH_SETUP`, `ytdlp_quote`, `ytdlp_login_flag(host)`, `ytdlp_open(host, flags, arg)` / `ytdlp_close(f, what, tag)`
  (stderr line prefixed with the source id instead of the fixed `youtube:`), `ytdlp_warm_once()`, the stats pair
  (`runs`, `state`).
- `ytdlp_read_entries(f, sink, const ytdlp_site* site)`: the flat reader with the id check and the format label from the
  site row; reads also `artist`, `track`, `album`, `duration`, `thumbnail`, `url`, `webpage_url`, `_type` (section 4).
- `ytdlp_play_url(host, const ytdlp_site*, path, out, n)`: the youtube.c:605 pipe with `'<url>'` in place of the id and the
  spool file named `<site>-<fnv1a64(path)>.flac` (paths are not file-name safe).
- `ytdlp_expand(host, site, url, sink)`: the playlist import.

Each plugin links it like youtube does with `selecta_shared_source` (`CMakeLists.txt:4`). Each plugin keeps its own counters
(static lib, one copy per plugin), which is what the Sources rows want.

### 2.3 The site table and the thin plugin

One source file `plugins/sources/ytdlp_site/ytdlp_site.c`, compiled once per site with `-DYTS_SITE=<n>`
(`sel_add_plugin(soundcloud 7 ytdlp_site.c)` etc. under `if(NOT SEL_AMIGA)`, section 7 for the Amiga build). The define picks
one row of a static table:

| id | name | url form (`url`) | `path_in` accepts | path charset (validated, never quoted-through) | search | expand |
|---|---|---|---|---|---|---|
| `soundcloud` | SoundCloud | `https://soundcloud.com/<path>` | `soundcloud.com/<user>/<track>`, `m.soundcloud.com/...`; `<user>/sets/<x>` = playlist hit | `[a-z0-9_-]` + one or two `/` | `scsearch25:<q>` | sets |
| `bandcamp` | Bandcamp | `https://<path>` | `<artist>.bandcamp.com/track/<slug>`; `/album/<slug>` = playlist hit | `[a-z0-9-]` host label + `.bandcamp.com/(track|album)/[a-z0-9-]+` | section 3 | albums |
| `mixcloud` | Mixcloud | `https://www.mixcloud.com/<path>/` | `mixcloud.com/<user>/<show>/` | `[A-Za-z0-9_-]` + one `/` | section 3 | playlists |
| `vimeo` | Vimeo | `https://vimeo.com/<digits>` | `vimeo.com/<digits>`, `player.vimeo.com/video/<digits>` | digits only | none (URL only) | none |
| `web` | Web Link | the stored URL | not by `path_in` (section 3.2) | RFC 3986 unreserved + `/:?=&%.#` minus `'`, `"`, `\`, `` ` ``, `$`, space | none | none |

Path validation is the trust boundary: the path reaches a shell string in single quotes (youtube.c:639 does the same with
the 11-char id). Any byte outside the row's charset rejects the path in `parse`, `url`, `play_url` and `path_in`.

Flags per row: `SEL_SOURCE_REMOTE | SEL_SOURCE_STREAMS | SEL_SOURCE_PIPE_SEEK`, plus `SEL_SOURCE_SLOW_SEARCH` when the row
has a search. `search` is NULL for vimeo and web, so they never join the fan-out and get no chip.

Format label (`parse`, search rows): `"SoundCloud"`, `"Bandcamp"`, `"Mixcloud"`, `"Vimeo"`, `"Web Link"`; a playlist hit
carries `"<Name> playlist"` as YouTube playlists do (`source.h:91`), so `expand_hit` (`engine.c:3970`) imports it.

## 3. Search and paste (extends plan sections 2.1 and 3)

### 3.1 Search

yt-dlp search prefixes (unverified for the installed version; row P2 confirms with `yt-dlp --extractor-descriptions | grep -i search`
and records the answer here):
- YouTube `ytsearch` (in use), SoundCloud `scsearch` (exists in yt-dlp's SoundCloudSearchIE).
- Bandcamp, Mixcloud, Vimeo: no yt-dlp search prefix known to this author.

So:
- **SoundCloud** searches through yt-dlp: `yt-dlp --dump-single-json --flat-playlist scsearch25:<q>`, same spawn as
  `yt_search` (`youtube.c:546`).
- **Bandcamp and Mixcloud** search through curl, as YouTube Music already does (`youtube.c:457`, curl on PATH, faked in
  `tests/net/youtube_search.cmake:17`): Mixcloud `https://api.mixcloud.com/search/?q=<q>&type=cloudcast` (public JSON, no key);
  Bandcamp `https://bandcamp.com/search?q=<q>&item_type=t` (HTML; rows from the result list). Both unverified; section 9 D3.
  yt-dlp still plays every hit.
- **Vimeo and web**: URL only.

Fan-out: nothing new. A source with `search != NULL` and `SEL_SOURCE_SLOW_SEARCH` gets the long cap inside "*"
(`engine.c:10013-10015`); its section lands when it answers. Three yt-dlp sources searching at once spawn three Python
processes; with the persistent resolver (section 5) searches go through it too, so one process serves all.

### 3.2 Paste a URL

Known sites: no engine change. `sel_song_key_of_url` (`source.c:186-198`) walks every STREAMS source's `path_in`; the four
site plugins claim their URLs and `cmd_OPEN` (`engine.c:3966-3969`) plays `<site>:<path>`. A pasted set/album/playlist URL
becomes a playlist hit and imports (`expand_hit`, `engine.c:3970`).

Any other URL yt-dlp supports ("any supported URL plays"): the `web` source must NOT claim URLs in `path_in`, because it would
steal plain radio and modland stream URLs that play directly today (`source.c:200`). Instead (recommended, D4):
- The engine opens a pasted URL as today. When the HTTP answer is `text/html` (a web page, not audio), the open retries once as
  `web:<url without scheme>`. The check lives where the live stream reads the response head (`src/library/stream_open.c`;
  exact line unverified, row P5 finds it). Reported error unchanged when yt-dlp also fails (`engine.c:2952`).
- Key length: `SEL_SONG_KEY_MAX` 1200 (`src/library/song_key.h:11`); a longer URL is refused with the normal open error.

## 4. Metadata mapping (extends metadata design section 3)

From one flat JSON entry (search, playlist) or from `--dump-single-json --no-playlist <url>` (paste, first play):

| Field | Rule (first non-empty wins) | SoundCloud | Bandcamp | Mixcloud | Vimeo / web |
|---|---|---|---|---|---|
| title | `track`, `title` | title | track | title | title (YouTube tidy applies) |
| artist | `artist`, `creator`, `uploader`, `channel` | uploader | artist | uploader | uploader |
| album | `album` | none | album | none | none |
| duration | `duration` (seconds, rounded) | yes | yes | yes | yes |
| cover | `thumbnail`, else last of `thumbnails[].url` | artwork | album art | picture | thumbnail |

- Search rows go through `row_ext` (title, artist, format, album, duration) when the host sets it (`source.h:52-55`).
- Cover: the sink has no cover field. Add `const char* cover_url` as a new optional sink hook `row_art` (NULL-able, same
  pattern as `row_ext`), stored as the song's remote art URL and fetched by the existing art path on display (row P4 finds the
  store; unverified which art table takes a URL). YouTube gets it in the same row (thumbnail `https://i.ytimg.com/vi/<id>/hqdefault.jpg`).
- Paste/first play: the play pipe cannot carry tags. A one-shot `--dump-single-json` per pasted URL (through the resolver when
  up) fills title/artist/album/duration/cover for the library row, on the library worker, after play starts.
- Identity (metadata design section 3): these songs have no md5 and no SID route, so `sel_meta_key` falls to route 4, the
  song's own key. Bandcamp album+artist could later join route 3; not in scope.
- Song Information: `Source: <name>`, artist, album, and the public URL from `url()` as the link row (plan section 4).

## 5. Persistent resolver (extends video design section 11)

Protocol gains a URL form, never a shell: `{"op":"play","source":"<id>","url":"<https url>","login":...,"start":N}` and
`{"op":"json","source":"<id>","url":...}` (search and dump-single-json through the warm process). The resolver validates the
URL against the same per-site host and charset rules as section 2.3 (a copy of the table in the .py, checked by the P3 test),
then builds argv itself. `id` requests keep working for YouTube. The pipe's fallback (`printf <req> | nc -U <sock> || yt-dlp ...`)
is unchanged. One resolver per app process serves all sites. If section 11 has not merged when P1 lands, P1 ports the one-shot
path only and P3 adds the resolver form.

## 6. UIs: Mac, text, MUI in lockstep (RULES 0b) and the Amiga (RULES 4a)

No per-site UI code. What each UI gets comes from the registry and the uimodel:

| | Mac desktop | Text UI | Amiga MUI |
|---|---|---|---|
| Search scope chips | SoundCloud, Bandcamp, Mixcloud chips (sources with `search`), same as YouTube | same scopes through `/search` with the source id as prefix (`sc:`, `bc:`, `mc:`) | same chips, only when the relay is set (below) |
| All-sources fan-out | sections per site | same | same, relayed |
| Paste URL / Open | Open URL field (existing) | `/open <url>` (existing) | Open URL (existing), relayed |
| Sources page | one row per site, helper state; hint | same | rows hidden without relay; hint names the relay pref |
| Song Information | Source, artist, album, link | same lines, no cover (RULES 9 exemption) | same with cover |
| Install hint | `sel_uim_src_hint` (`src/uimodel/sources.c:84`) drops the `key == "youtube"` test: only yt-dlp sources report state `missing` (only youtube.c registers a stats hook today: `grep descriptor_stats( plugins/sources`) | same function | same function |

Amiga (RULES 4a): no yt-dlp or Python on the Amiga, so it plays through the I285i host relay (video design section 12), and the
site plugins are built for the Amiga too (not `if(NOT SEL_AMIGA)`) in relay-only form: on the Amiga `play_url` returns the relay
URL, `search` calls the relay, nothing spawns a process. Relay changes:
- URL shape generalised: `http://<host>:<port>/s/<source>/<percent-encoded path>.mp3[?start=N]`; `/yt/<id>.mp3` stays as an
  alias so a deployed relay keeps working. The relay resolves through `sel_source_stream_url` on `<source>:<path>` as today,
  for any source flagged `PIPE_SEEK` (allow-list = the section 2.3 table + youtube), 404 for anything else.
- Search relay `/s/<source>/search?q=` (design 12 left YouTube search "not relayed yet"; this row does it for all, D5).
- Pref: `sources.youtube_relay` keeps its name or becomes `sources.ytdlp_relay` (D6).
The relay is on branch `i285i-relay`, not main: Amiga rows P7/P8 depend on it landing.

Exemption (to write into RULES if Johan agrees): none needed if the relay path ships; without a relay set the sites are hidden on
the Amiga with the one-line pref hint (same as YouTube, design 12).

## 7. Tests (extends plan section 5): one hermetic host test per site class

All copy `tests/net/youtube_search.cmake`: shell fake `yt-dlp` (and `curl` where used) first on PATH, `SELECTA_YTDLP_DIRS` set to an
empty dir so a real Homebrew yt-dlp never runs, argv logged to a file and asserted, `selecta-cli --exec` driving `SOURCE_SEARCH`
and `OPEN`.

| Test | Class | Asserts |
|---|---|---|
| `tests/net/ytdlp_site_search.cmake` | yt-dlp-searched site (soundcloud) | `scsearch25:<q>` reaches the fake as one argv; rows keyed `soundcloud:<user>/<track>`; `row_ext` album/duration; a set entry becomes a "SoundCloud playlist" hit and expands; no yt-dlp = search_failed + hint |
| `tests/net/ytdlp_site_curlsearch.cmake` | curl-searched site (mixcloud; bandcamp shares the code path) | fake curl answers fixed API JSON; rows keyed `mixcloud:<user>/<show>`; curl failure = search_failed, not a hang |
| `tests/net/ytdlp_site_paste.cmake` | URL-only site + paste | `OPEN https://vimeo.com/123` becomes `vimeo:123`; the play pipe argv holds `https://vimeo.com/123`; a URL with a quote or `$` is refused before any spawn (argv log empty); `OPEN https://soundcloud.com/a/b` claims via path_in |
| `tests/net/ytdlp_web_fallback.cmake` | catch-all `web` | fixture server answers `text/html` for a page URL: the open retries as `web:<url>` and the fake yt-dlp gets the URL; an `audio/mpeg` URL plays directly with zero yt-dlp runs (sentinel `helper_runs=0`) |
| `tests/net/youtube_*.cmake` (existing three) | regression for P1 extraction | unchanged, must pass byte for byte |
| relay case in the I285i relay test | Amiga path | `/s/soundcloud/a%2Fb.mp3` resolves through the fake; unknown source 404 |

Rig check (Amiga, RULES 4a): one batch at the end (memory "rig test at end"): relay on the Mac, rig plays one SoundCloud hit and
one pasted Bandcamp URL.

## 8. Rows (each names this doc's section)

| Row | Size / model | Section | Content |
|---|---|---|---|
| I285p-P1 | opus | 2.2 | Extract `plugins/shared/source/ytdlp.{c,h}` from youtube.c, youtube.c on it, no behaviour change; existing youtube net tests pass unchanged |
| I285p-P2 | sonnet | 2.3, 3.1 (yt-dlp part), 4 | `ytdlp_site.c` + table, soundcloud and vimeo plugins, `row_ext` mapping; confirm search prefixes and record them in 3.1; tests `ytdlp_site_search`, `ytdlp_site_paste` |
| I285p-P3 | sonnet | 2.3, 3.1 (curl part) | bandcamp and mixcloud plugins with curl search and album/playlist expand; test `ytdlp_site_curlsearch` |
| I285p-P4 | opus | 4 | `row_art` sink hook + cover store for all yt-dlp sources incl. YouTube; paste-time metadata fill on the library worker |
| I285p-P5 DROPPED (Johan D4: known sites only) | opus | 3.2 | `web` source + engine text/html retry; test `ytdlp_web_fallback` |
| I285p-P6 | sonnet | 5 | resolver `url`/`json` ops with per-site validation (after video design 11 merges) |
| I285p-P7 Mac | sonnet | 6 | chips/sections/Sources rows/hint check on Mac, hint generalised in `sel_uim_src_hint`; dui goldens |
| I285p-P7 text | sonnet | 6 | `/search sc:`/`bc:`/`mc:` prefixes, Song Information lines |
| I285p-P7 MUI | sonnet | 6 | chips and Sources rows behind the relay pref; relay hint row |
| I285p-P8 Amiga relay | opus | 6, 7 | generalised relay URL + search relay (after i285i-relay merges); Amiga build of the site plugins in relay-only form; one rig batch |

Order: P1, then P2 and P3 in parallel, then P4/P5/P6, then the three P7 parts together (RULES 0b), P8 last.

## 9. Decisions for Johan

- **D1 Shape.** (a) per-site sources sharing one yt-dlp library (Recommended): own chip, row, name, key per site; costs one
  source slot per site. (b) one generic "yt-dlp site" source: one slot, but sub-scopes and sub-names in engine, uimodel and
  three UIs.
- **D2 First sites.** (a) SoundCloud, Bandcamp, Mixcloud, Vimeo (Recommended): 27 of 32 source slots used. (b) also
  Audiomack/Bilibili/NicoNico now: slots run low (`SEL_SOURCE_MAX` raise is a separate row). (c) SoundCloud and Bandcamp only.
- **D3 Search for sites yt-dlp cannot search.** (a) curl the public pages/APIs for Bandcamp and Mixcloud, as YouTube Music does
  (Recommended): real search, but two scrapers to keep alive. (b) URL-only for them: no maintenance, paste only.
- **D4 Any pasted URL.** (a) `web` catch-all reached only when a pasted URL answers `text/html` (Recommended): plain audio URLs
  keep playing directly. (b) known sites only: no engine change, other links fail. (c) send every unknown URL to yt-dlp first:
  slower and breaks direct radio URLs.
- **D5 Amiga.** (a) sites play and search through the host relay, hidden without it (Recommended): full parity, depends on
  i285i-relay landing. (b) relay play only, no search on the Amiga: smaller, needs a written RULES 4a exemption.
- **D6 Relay pref name.** (a) rename to `sources.ytdlp_relay` with `sources.youtube_relay` read as fallback (Recommended):
  honest name, one compat line. (b) keep `sources.youtube_relay`: zero change, misleading for SoundCloud.
- **D7 Login.** (a) one shared login pref for every yt-dlp source (Recommended): one setting; SoundCloud Go+ and Bandcamp
  purchases use the same browser cookies. (b) per-site login: more rows in Settings, rarely needed.

### Johan's answers (2026-11-24)

- D1 + D2: (a) per-site sources sharing one yt-dlp library, SoundCloud, Bandcamp, Mixcloud and Vimeo first.
- D5: (a) sites play and search through the host relay on the Amiga, hidden when no relay is set.
- D3: (a) curl the public search pages for Bandcamp and Mixcloud.
- D4: (b) KNOWN SITES ONLY (against the recommendation): no `web` catch-all source, no engine content-type change; a pasted link from another site fails as today. Drop every `web` row.
- D6: (a) rename to `sources.ytdlp_relay`, read `sources.youtube_relay` as fallback.
- D7: (a) one shared login pref for every yt-dlp source.
