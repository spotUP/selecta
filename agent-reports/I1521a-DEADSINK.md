# I1521a-DEADSINK

Verification (twice):
- grep `sel_listing_sink` across repo (excl. build/.git): only include/selecta/source.h (typedef + `listing` member) and two old plan docs. No .c user.
- grep `.listing` / `->listing` in src, include: no hits. No caller of `sel_source.listing`.
- Second pass from the struct side: every sel_source initializer (src/library/sources/{modland,hippo,local}.c, 17 plugins/sources/*, tests) is positional with NULL at the `listing` slot (6th field); none set a function. Designated-init sources never named `.listing`.

Changed: include/selecta/source.h (typedef + member removed); one NULL removed from positional initializers in src/library/sources/{modland,hippo,local}.c, 17 plugins/sources/*/*.c, and 14 tests under tests/ (engine tests with positional or SRC macro initializers, tests/sources/testsrc).
Design doc thoughts/shared/designs/2026-11-25-i1521-source-browse.md (untracked in main, not in this branch): section 5 item 1, section 2 and the closing line now name sel_catalogue_song.
Syntax: `cc -fsyntax-only` with build/host compile_commands flags on all 32 touched .c files, rc=0 for all. Not built.
