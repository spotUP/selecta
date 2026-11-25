# I1390d step 1: AirPlay video delay tries

Probe: tools/airplay-video-probe (AVAssetWriter fMP4 HLS, H.264 + ALAC, served from the Mac
192.168.0.57:8099 to the Apple TV 192.168.0.60 through AVPlayer external playback).
Latency = writer wall-clock time of the frame minus the player's current time while external
playback is active; "steady" = mean of samples after the first ~20 s. Logs were in the session
scratchpad (run-A..G.log), deleted after this report.

| Try | Settings | Steady latency | Notes |
|-----|----------|----------------|-------|
| A | seg 1, keep 3, EXT-X-START 1.5 | 5.71 s | |
| B | seg 1, keep 3, start 1.5, preferredForwardBufferDuration 1, automaticallyWaitsToMinimizeStalling NO | **4.74 s** (min 4.72, max 4.76, n 19) | best, no stalls |
| C | seg 0.5 | 3.9-4.0 s, then a stall left it at 12.1 s | not stable |
| D | START-TIME closer than 3 x TARGETDURATION | failed | rejected by the player |
| E | seg 1, keep 4, fwd 0.5, nowait, configuredTimeOffsetFromLive 3 | 5.11 s | |
| F | LL-HLS: seg 1, keep 4, parts 0.333, fwd 0.5, nowait | 9.76 s (starts 7.5, drifts to 9.8) | TV fetches parts, but sits further back |
| G | LL-HLS: seg 1, keep 3, parts 0.5, fwd 1, nowait, live offset 1.5 | 9.74 s | same as F |

Findings
- Plain HLS floor is about 4.7 s: the AirPlay client starts about 3 x TARGETDURATION from the live edge.
- 0.5 s segments are faster at first but stall on the TV and never recover; not usable.
- LL-HLS works (the Apple TV pulls partial segments) but its hold-back makes it about twice as slow.
  First LL-HLS try failed with CoreMediaErrorDomain -12642 until PART-TARGET covered the writer's
  real part length (0.3333 > 0.333); fixed in the probe.
- Pick: try B. Selecta delays its own audio/visuals by the measured stream latency instead.

Johan check (TV): with try B the picture and sound on the TV should be in sync with each other;
the Mac UI is about 4.7 s ahead of the TV until Selecta's own outputs are delayed to match.
