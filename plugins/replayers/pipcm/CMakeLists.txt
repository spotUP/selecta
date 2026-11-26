# I1530d: plays the PCM a Raspberry Pi helper rendered (plans/2026-11-25-pi-offload.md section 2 A4). On the
# Amiga the player is the LoadSeg module Players/sel_pipcm; the registry links only the probe.c manifest.
if(SEL_AMIGA)
  sel_add_plugin(pipcm 1 adapter.c probe.c AMIGA_MANIFEST probe.c)
else()
  sel_add_plugin(pipcm 1 adapter.c probe.c)
  target_link_libraries(sel_plugin_pipcm PUBLIC selecta_plugin_shared)
endif()
