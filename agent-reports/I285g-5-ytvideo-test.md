# I285g-5 youtube-video ctest failure on local main 610951c9

## Result
Flaky, not deterministic. With main's built selecta-cli (build/host, 16:34) the full script passed 3 of 5 runs; step 1 alone failed 3 of 12 under load (tsc + Defender busy). Not a merge-resolution loss: 610951c9 only renamed src_tags -> ex_tags; the video code is d703e1ac's.

## Cause (step 1 "video line")
- src/engine/engine.c video_stop (~line 2332): when vid_live it always called sel_source_video_cancel. vid_live stays 1 after the job answered until the pump's video_take joins it (refresh_snapshot, ~line 13383).
- plugins/sources/youtube/youtube.c yt_video_url (~line 404): a cancel with no helper running sets g_vid.cancelled = 1, consumed by the NEXT call, which then returns 0 before its cache check.
- Failing sequence (argv.log of a failed run shows exactly one -g): first lookup is slower than the 500 ms sleep under load, so the first STATUS has no video_url; it answers just before the second OPEN; the OPEN's video_stop sends a cancel to a finished job; it sticks; the second OPEN's lookup consumes it and returns no URL instead of the cache hit; second STATUS has none either.
- Real user impact too: STOP or next OPEN in the window between answer and take makes the next YouTube song show no video.

## Fix (branch worktree-agent-a2410f5c659fa2745)
video_stop cancels only when vid_done != vid_gen (the job is still inside its lookup). Remaining window: a job returning between that load and the cancel (nanoseconds), marked as a shortcut comment; a race-free version needs a cancel token in the source API.
Test unchanged: the design (I285g-5) keeps "the second OPEN of one id is a cache hit", so the test is right.

## Not verified
- NOT BUILT: df -h / showed 1.6 GB free, under the 2 GB rule. Next: free disk, build selecta-cli via buildq, run ctest -R "^youtube-video$" about 10 times.
- Step 6 ("STOP did not kill the yt-dlp -g helper") also failed 1 of 5 runs; cause not investigated (budget). Separate row.
- Step 1 can still fail its one-(-g) count if the first lookup is still running at the second OPEN (over ~500 ms + open time): that is a load-timing limit of the test, not seen in the failing logs.
