# d4f7 YouTube video for Music search hits (YT-VIDEO-D4F7)

Design: thoughts/shared/designs/2026-11-23-i285g-youtube-video.md, I285g-2 (picture track via `yt-dlp -g`) and I285g-5 (lookup thread + cancel).

## Cause (measured)
- WEB_REMIX songs search for "roffe ruff du har ingen aning" returns pliGsjaabCc first (MUSIC_VIDEO_TYPE_ATV, channel "Daltone - Topic").
- `yt-dlp -F pliGsjaabCc`: avc1 formats exist (144..1080) but all square (1080x1080): the picture is the cover art. The lookup succeeds, so the video pane shows the cover.
- The real music video is a separate id, s_-YtDY9KF4 (DaltoneMusic, 233 s, avc1 up to 1080p, 16:9). It is the first hit of the Music videos filter search for "Daltone Du har ingen aning".
- Ruled out: 11-char id (ATV ids are 11 chars), avc1-only (both ids have avc1), 10 min miss cache (no miss: lookup succeeded). The WEB_REMIX `next` endpoint gives no anonymous counterpart OMV id.

## Fix (commit 3575c60cd, branch worktree-agent-aad407be254978a6d, based on main 3656bb986)
plugins/sources/youtube/youtube.c:
- The -g run also prints `-O '%(channel)s\t%(artists.0)s\t%(track)s\t%(duration)s'` (measured order: meta line, then URL). The -g/fork/cancel/kill block moved to `vid_run` so it runs twice with the same cancel rules.
- Channel ends in " - Topic": `music_search(..., 2)` (new videos filter EgWKAQIQAW...) for "artist track"; first row whose title contains the track (ASCII case fold) and length within 20 s; its -g URL becomes video_url, cached under the song id. No match / failure: the art track picture stays (old behaviour).
- shortcut: title+length match, not the OMV type flag; the search curl (max 20 s) is not killed by cancel, the -g after it is.

## Test
tests/net/youtube_video.cmake case 7: fake yt-dlp + fake curl; art track swaps to the omv URL, videos filter + query in curl argv, same-title decoy of 9:59 not taken, plain upload sends no videos search.

## Not verified
- No build (Johan's go needed): `cc -fsyntax-only -Wall -Wextra` clean only; youtube-video ctest not run.
- Live Mac check after a build: search "roffe ruff du har ingen aning" in Selecta on Mac, play the first song; PASS = the 16:9 music video plays, not the square cover.

## Ledger text for YT-VIDEO-D4F7 (append; write to main checkout was blocked)
| 2026-11-27 aad407be: CAUSE Music songs hit is the art track (pliGsjaabCc, "Daltone - Topic", avc1 but square cover picture); music video is s_-YtDY9KF4. FIX 3575c60cd (branch worktree-agent-aad407be254978a6d, unmerged, unbuilt): Topic channel -> Music videos search, title+length match, that id's picture. Test youtube_video.cmake case 7 (not run). Open: build go, ctest youtube-video, Mac live check
