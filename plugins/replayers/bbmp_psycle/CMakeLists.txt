# bbmp psycle replayer (I710u): Psycle songs (.psy). The engine is Psycle's own player code (r12005, GPL-2.0-or-later) with
# bbmp's helper glue (GPL-3.0-or-later) and 64 of Psycle's native plugins, built by third_party/bbmp_psycle/build.sh into a
# folder "bbmp_psycle/" beside the module (bin/bbmp-psycle + lib/psycle-plugins); the module runs the helper as a child
# process (the helper keeps process-wide singletons). GPL, so a loadable module under SELECTA_GPL_PLUGINS; the MIT core never
# links it. Host only: C++14 engine with dlopen'd plugin libraries (exemption in ledger row I710u, RULES 4a).
set(BBPSY_DIR "${PROJECT_SOURCE_DIR}/third_party/bbmp_psycle")
if(SEL_AMIGA)
  enable_language(CXX)
  # The prepared tree (vendored sources + patches, no compile) is made at configure time; the engine is compiled into the module.
  set(BBPSY_WORK "${CMAKE_CURRENT_BINARY_DIR}/work")
  execute_process(COMMAND ${CMAKE_COMMAND} -E env SEL_AMIGA=1 PREPARE_ONLY=1 /bin/sh "${BBPSY_DIR}/build.sh" "${CMAKE_CURRENT_BINARY_DIR}/out" "${BBPSY_WORK}"
    RESULT_VARIABLE BBPSY_PREP OUTPUT_QUIET ERROR_VARIABLE BBPSY_PREP_ERR)
  # Re-prepare when the prep script or the Amiga patch changes; otherwise an existing build dir keeps a stale work tree.
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${BBPSY_DIR}/build.sh"
    "${PROJECT_SOURCE_DIR}/third_party/patches/bbmp_psycle/psycle-r12005-amiga.patch")
  if(NOT BBPSY_PREP EQUAL 0)
    message(FATAL_ERROR "bbmp_psycle: preparing the Psycle tree failed: ${BBPSY_PREP_ERR}")
  endif()
  set(BBPSY_H "${BBPSY_WORK}/psycle/src/psycle/host")
  set(BBPSY_U "${BBPSY_WORK}/universalis/src/universalis")
  set(BBPSY_ENGINE)
  foreach(f AudioDriver FileIO Instrument internal_machines Machine Player Plugin Preset Sampler Song XMInstrument XMSampler ExclusiveLock InstPreview LoaderHelper)
    list(APPEND BBPSY_ENGINE "${BBPSY_H}/${f}.cpp")
  endforeach()
  file(GLOB BBPSY_HELPERS "${BBPSY_WORK}/psycle-helpers/src/psycle/helpers/*.cpp")
  list(APPEND BBPSY_ENGINE ${BBPSY_HELPERS}
    ${BBPSY_U}/exception.cpp ${BBPSY_U}/compiler/exception.compiler.cpp ${BBPSY_U}/compiler/typenameof.cpp ${BBPSY_U}/cpu/exception.cpu.cpp
    ${BBPSY_U}/os/clocks.cpp ${BBPSY_U}/os/exception.os.cpp ${BBPSY_U}/os/loggers.cpp ${BBPSY_U}/os/terminal.cpp ${BBPSY_U}/os/thread_name.cpp ${BBPSY_U}/os/sched.cpp
    ${BBPSY_U}/stdlib/exception.stdlib.cpp "${BBPSY_DIR}/bbmp/host.cpp" "${BBPSY_DIR}/bbmp/bbmp-psycle.cpp")
  set(BBPSY_INC "${BBPSY_DIR}/bbmp/compat" "${BBPSY_DIR}/bbmp/compat/host" "${BBPSY_DIR}/bbmp" "${BBPSY_WORK}/psycle/src" "${BBPSY_WORK}/psycle-helpers/src"
    "${BBPSY_WORK}/universalis/src" "${BBPSY_WORK}/diversalis/src" "${BBPSY_WORK}/psycle-plugins/src")
  # The native machines (no dlopen here): build_plugins.py compiles the same plugin list as the host build, renames each
  # plugin's globals apart and writes libbbpsy_machines.a + the name->entry table that compat.hpp's LoadLibrary reads.
  set(BBPSY_MACH "${CMAKE_CURRENT_BINARY_DIR}/machines")
  string(TOUPPER "${CMAKE_BUILD_TYPE}" BBPSY_BT)
  set(BBPSY_CXX "${CMAKE_CXX_COMPILER} ${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${BBPSY_BT}} -fexceptions -frtti -include ${PROJECT_SOURCE_DIR}/plugins/shared/sel_amiga_cxx_compat.h")
  add_custom_command(OUTPUT "${BBPSY_MACH}/bbpsy_machines.cpp" "${BBPSY_MACH}/libbbpsy_machines.a"
    COMMAND ${CMAKE_COMMAND} -E env "BBMP_PSYCLE_AMIGA=${AMIGA_GCC_ROOT}/bin/m68k-amigaos-" "BBMP_PSYCLE_CXX=${BBPSY_CXX}" JOBS=2
      python3 "${BBPSY_DIR}/bbmp/build_plugins.py" "${BBPSY_WORK}" "${BBPSY_MACH}" "${BBPSY_DIR}/bbmp/compat"
    DEPENDS "${BBPSY_DIR}/bbmp/build_plugins.py" "${BBPSY_DIR}/bbmp/compat/plugin.hpp" "${BBPSY_DIR}/bbmp/compat/amiga.hpp"
    COMMENT "bbmp_psycle: building the native Psycle machines into the Amiga module (several minutes)" VERBATIM)
  sel_add_plugin(bbmp_psycle 1 adapter.c probe.c ${BBPSY_ENGINE} "${BBPSY_MACH}/bbpsy_machines.cpp" AMIGA_MANIFEST probe.c THIRD_PARTY_INCLUDES ${BBPSY_INC})
  # SEL_AMIGA for C too: adapter.c guards dladdr with it. SHELL: keeps CMake from de-duplicating the second -include.
  target_compile_definitions(sel_seg_bbmp_psycle PRIVATE SEL_AMIGA)
  target_compile_options(sel_seg_bbmp_psycle PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-w -fpermissive -fexceptions -frtti -DWINAMP_PLUGIN>
    "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${BBPSY_DIR}/bbmp/compat/amiga.hpp>"
    "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${BBPSY_DIR}/bbmp/compat/compat.hpp>")
  set_target_properties(sel_seg_bbmp_psycle PROPERTIES CXX_STANDARD 14)
  target_link_libraries(sel_seg_bbmp_psycle PRIVATE "${BBPSY_MACH}/libbbpsy_machines.a" stdc++)
else()
  set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
  set(BBPSY_STAGE "${SEL_MODULE_OUTPUT_DIR}/bbmp_psycle")
  file(GLOB_RECURSE BBPSY_SOURCES CONFIGURE_DEPENDS "${BBPSY_DIR}/src/*" "${BBPSY_DIR}/bbmp/*" "${PROJECT_SOURCE_DIR}/third_party/patches/bbmp_psycle/*")
  add_custom_command(OUTPUT "${BBPSY_STAGE}/bin/bbmp-psycle"
    COMMAND /bin/sh -c "JOBS=2 nice -n 19 \"${BBPSY_DIR}/build.sh\" \"${BBPSY_STAGE}\" \"${CMAKE_CURRENT_BINARY_DIR}/work\" > \"${CMAKE_CURRENT_BINARY_DIR}/build.log\" 2>&1 || { tail -n 20 \"${CMAKE_CURRENT_BINARY_DIR}/build.log\"; exit 1; }"
    COMMAND ${CMAKE_COMMAND} -E remove_directory "${CMAKE_CURRENT_BINARY_DIR}/work"
    COMMAND ${CMAKE_COMMAND} -E copy "${PROJECT_SOURCE_DIR}/third_party/bbmp_psycle/COPYING" "${BBPSY_STAGE}/COPYING.bbmp"
    DEPENDS "${BBPSY_DIR}/build.sh" ${BBPSY_SOURCES}
    COMMENT "bbmp_psycle: building the Psycle helper and its 64 native plugins (a few minutes)" VERBATIM)
  add_custom_target(bbmp_psycle_helper DEPENDS "${BBPSY_STAGE}/bin/bbmp-psycle")

  sel_add_plugin(bbmp_psycle 1 MODULE adapter.c probe.c)
  target_link_libraries(sel_module_bbmp_psycle PRIVATE ${CMAKE_DL_LIBS})
  add_dependencies(sel_module_bbmp_psycle bbmp_psycle_helper)
  # The helper folder travels into Selecta.app/Contents/PlugIns/bbmp_psycle (apps/selecta/CMakeLists.txt).
  set_target_properties(sel_module_bbmp_psycle PROPERTIES SEL_MODULE_DATA_DIR "${BBPSY_STAGE}")
endif()
