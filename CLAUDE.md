Read RULES.md. Anything below is Claude-specific only.

- Subagent briefs name the design doc section they implement.
- The `amiga` MCP server for the rig lives in `~/Code/UP-Term/vtcon` (`make wasabi`); use it for Amiga checks instead of guessing.
- Amiga API, NDK header, autodoc, MUI and 68k toolchain questions: load skill `amiga-guru` (its SDK cache, RKRM links, gotchas). Amiga agent briefs say so. Builds still go through buildq and `build/amiga`, never the skill's Docker/make patterns.
