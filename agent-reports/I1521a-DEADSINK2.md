# I1521a-DEADSINK2

Branch worktree-agent-a76c68de05d64edc9, merge commit 286b8190 (main 98656d28 + 616d207a). Report commit follows it.
Conflicts (10) resolved: main's initializer kept, only the listing slot (NULL after tags / after description) removed:
plugins/sources/{amp/amp.c,modulespl/modulespl.c,turran/turran.c}, tests/engine/{search_keeps_sync,search_source_timeout,source_search_all,source_search_cache,source_search_format,source_search_grouped,source_search_view}_test.c

Grep: `grep -rn "listing_sink\|\.listing\b" include src plugins tests` -> no output (rc=1). Also no conflict markers left.
Syntax: `cc -fsyntax-only` with flags from build/host/compile_commands.json, -I remapped to this worktree include/: all 10 files rc=0.
Not built, ctest not run.
