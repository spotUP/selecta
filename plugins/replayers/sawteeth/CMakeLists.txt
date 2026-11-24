# Sawteeth replayer (I1242e): Sawteeth songs (.st, SWTD binary and SWTT text) through Jonas Norberg's original player library
# (third_party/sawteeth, MIT, unchanged). Float throughout (libm only), so SEL_RP_NEEDS_FLOAT is set: an Amiga without an FPU hides it.
# Host only for now: the Amiga plugin build has no C++ plugin yet (exemption in row I1242e).
enable_language(CXX)
set(SWT_DIR "${PROJECT_SOURCE_DIR}/third_party/sawteeth")
file(GLOB SWT_SOURCES CONFIGURE_DEPENDS "${SWT_DIR}/source/*.cpp")
add_library(sawteeth_engine STATIC EXCLUDE_FROM_ALL ${SWT_SOURCES})
target_include_directories(sawteeth_engine PUBLIC "${SWT_DIR}/headers")
# Upstream code is not clean under -Wall -Wextra -Werror -pedantic (multi-character constants, old C++); third-party, so warnings are off.
target_compile_options(sawteeth_engine PRIVATE -w -fvisibility=hidden)
set_target_properties(sawteeth_engine PROPERTIES POSITION_INDEPENDENT_CODE $<NOT:$<BOOL:${SEL_AMIGA}>> CXX_STANDARD 14)

set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
# Amiga: LoadSeg module sel_seg_sawteeth with the probe.c manifest (I1503A).
if(SEL_AMIGA)
  set(SAWTEETH_T sel_seg_sawteeth)
  set(SAWTEETH_KIND "")
  set(SAWTEETH_MANIFEST AMIGA_MANIFEST probe.c)
  set(SAWTEETH_CXXLIBS stdc++ m)
else()
  set(SAWTEETH_T sel_module_sawteeth)
  set(SAWTEETH_KIND MODULE)
  set(SAWTEETH_MANIFEST "")
  set(SAWTEETH_CXXLIBS ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
endif()
sel_add_plugin(sawteeth 1 ${SAWTEETH_KIND} adapter.c probe.c shim.cpp ${SAWTEETH_MANIFEST} THIRD_PARTY_INCLUDES "${SWT_DIR}/headers")
if(SEL_AMIGA)
  target_compile_options(${SAWTEETH_T} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
endif()
target_link_libraries(${SAWTEETH_T} PRIVATE sawteeth_engine ${SAWTEETH_CXXLIBS})
set_target_properties(${SAWTEETH_T} PROPERTIES CXX_STANDARD 14)
set_property(TARGET ${SAWTEETH_T} PROPERTY SEL_MODULE_MIT ON)
