# I421a1: Pro Tracker 3 / Vortex Tracker II replayer plugin (adapter.c + pt3_player.c, own MIT engine, VERSION.txt) on
# Ayumi (MIT). Ayumi runs in double: SEL_RP_NEEDS_FLOAT, soft-float objects on the Amiga. On the Amiga the player is
# the LoadSeg module Players/sel_pt3; the registry links only the probe.c manifest (the arkos pattern).
set(AYUMI_DIR "${PROJECT_SOURCE_DIR}/third_party/ayumi")
if(SEL_AMIGA)
  sel_add_plugin(pt3 1 adapter.c pt3_player.c "${AYUMI_DIR}/ayumi.c" probe.c AMIGA_MANIFEST probe.c
    THIRD_PARTY_INCLUDES "${AYUMI_DIR}")
  target_link_libraries(sel_seg_pt3 PRIVATE m)
else()
  sel_add_plugin(pt3 1 adapter.c pt3_player.c "${AYUMI_DIR}/ayumi.c" probe.c THIRD_PARTY_INCLUDES "${AYUMI_DIR}")
  target_link_libraries(sel_plugin_pt3 PUBLIC m)
  target_link_libraries(sel_plugin_pt3 PUBLIC selecta_plugin_shared)
endif()
