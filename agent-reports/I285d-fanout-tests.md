# I285d fan-out tests (coded, NOT built, NOT run)

Branch: worktree-agent-ae347a90d8eb6b879 (fast-forwarded to main 6bf6d416 first; 0f408d72 is in it).

Task A: tests/engine/source_search_all_test.c (ctest `source-search-all`). Registers 18 stand-in sources (fan00..fan17, 40 long hits each)
after the existing checks, sends VIEW_SOURCE search, VIEW_WINDOW 256, SOURCE_SEARCH * "many", then asserts a view row containing
"From fan17" exists. Before 0f408d72 the early sources fill the 16 KB text and the heading is dropped (expected FAIL there).
Row count with the fair share stays under the 256 row cap (about 10 hit rows per source), so the byte cap is what binds.

Task B: tests/dui/search_youtube.cmake sets SELECTA_NET_ALLOW=127.0.0.1 (same mechanism as tests/dui/search.cmake).

Commands:
  ~/.claude/bin/buildq --purpose "musicplayer-4e: fan-out test" -- nice -n 19 cmake --build build/host -- -j3
  nice -n 19 ctest --test-dir build/host -R "source-search-all|dui-search-youtube" -j2

Unverified: compiles; heading row text format (assumed "From <name> (n)", checked by strstr); that the test fails on the
pre-0f408d72 engine (verify by reverting the src/engine/engine.c hunk of 0f408d72 locally); that NET_ALLOW covers every listed
source (assumed same net layer as the dui-search sources).
