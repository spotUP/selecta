# I1503 next item: Amiga PT2/STC exemption row

Branch i1503-amiga-ay-exemption. First open row item was "Amiga PT2/STC exemption row" (the other open [ ] spec-check row was superseded by the spec rerun and needs Johan).

Changed: RULES.md gains exemption 11 (ZX Spectrum AY formats on the Amiga: zxtune host only, PT3 via MIT plugin, rest stays Mac/host, no rewrite); todos.md row ticked.
Build/ctest: none needed (docs only). Nothing to run.
Unverified: the exact zxtune format list in the exemption is from the plugin header comment plus memory; the I1503-pt3-ref dir was not present in this worktree (git-ignored), so no scratch deleted. Review wording, then merge.
