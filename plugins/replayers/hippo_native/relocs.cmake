# hn_reloc_table(NAME SRC FLAGS... ) (I1503H-C7): for a flat vasm -Fbin player with absolute addresses, assemble SRC again behind a 64K ds.b pad and diff against the base-0 blob (relocs.py) into <NAME>_relocs.c; hn_common.c adds the load address to each listed long.
# A source that opens its own named section needs HN_RELOC_PRE set to that section directive plus newline (digibooster16: code section).
# Sets HN_RELOC_C in the caller's scope. Needs HN_BIN (base 0 blob), SEL_VASM, and the vasm flags/includes in ARGN.
function(hn_reloc_table NAME SRC)
  set(hi_s "${CMAKE_CURRENT_BINARY_DIR}/${NAME}_hi.s")
  set(hi_bin "${CMAKE_CURRENT_BINARY_DIR}/${NAME}_hi.bin")
  set(out_c "${CMAKE_CURRENT_BINARY_DIR}/${NAME}_relocs.c")
  file(WRITE "${hi_s}" "${HN_RELOC_PRE}\tds.b $10000\n\tinclude \"${SRC}\"\n")
  add_custom_command(OUTPUT "${hi_bin}"
    COMMAND "${SEL_VASM}" ${ARGN} -o "${hi_bin}" "${hi_s}"
    DEPENDS "${SRC}" "${HN_BIN}" COMMENT "Assembling ${NAME} behind a 64K pad")
  add_custom_command(OUTPUT "${out_c}"
    COMMAND python3 "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/relocs.py" "${HN_BIN}" "${hi_bin}" "${out_c}" "${NAME}"
    DEPENDS "${HN_BIN}" "${hi_bin}" "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/relocs.py" COMMENT "Reloc table ${NAME}")
  set(HN_RELOC_C "${out_c}" PARENT_SCOPE)
endfunction()
