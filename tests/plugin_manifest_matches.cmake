# I1193b-M3: re-dump the manifest from the built modules and compare with the one compiled into sel_manifest.
# Catches a manifest_gen.c that no longer matches the modules beside it. -DCLI -DGEN -DMODDIR -DOUT -DHAND (list)
string(REPLACE "|" ";" HAND "${HAND}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E env SELECTA_NO_MANIFEST=1 "SELECTA_BUILTIN_MODULES_DIR=${MODDIR}"
  "${CLI}" plugins --manifest-c "${OUT}" ${HAND} RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "manifest re-dump failed (${rc})")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${GEN}" "${OUT}" RESULT_VARIABLE diff)
if(NOT diff EQUAL 0)
  message(FATAL_ERROR "sel_manifest is stale: ${GEN} differs from a fresh dump (${OUT})")
endif()
message(STATUS "plugin_manifest_matches_ok")
