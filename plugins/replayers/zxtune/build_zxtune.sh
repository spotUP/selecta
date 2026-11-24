#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the ZXTune static libraries the Selecta zxtune plugin links (row I421).
#   usage: build_zxtune.sh <zxtune-checkout> <work-dir> <plugin-dir> <stamp-file>
# <zxtune-checkout> is a clean checkout of github.com/vitamin-caig/zxtune at the revision in ZXTUNE_REVISION (the one
# bbmp builds). It is never modified: the script copies it (without samples and regression data) into <work-dir>,
# applies bbmp's patches, trims the player list to the Spectrum and chiptune families Selecta does not already
# play through another replayer, and runs ZXTune's own make. The libraries land in <work-dir>/lib/<platform>/release.
set -eu
SRC=$1
WORK=$2
PLUGIN=$3
STAMP=$4

case "$(uname -s)" in
  Darwin) PLATFORM=darwin ;;
  *) PLATFORM=linux ;;
esac

# The marker is written last: an interrupted copy or patch run (buildq kills I/O-bound jobs it sees as hung) is redone
# from scratch instead of being built half-patched.
if [ ! -f "$WORK/.selecta-prepared" ]; then
  rm -rf "$WORK"
  mkdir -p "$WORK"
  # Skip the sample corpus, regression data and the build output of an already built checkout. Only top-level names
  # are skipped: a tar --exclude=lib would also drop 3rdparty/lhasa/lib, which the LHA decoder needs.
  set --
  for entry in "$SRC"/*; do
    case "${entry##*/}" in
      samples|regression|lib|obj) ;;
      *) set -- "$@" "${entry##*/}" ;;
    esac
  done
  tar -C "$SRC" --exclude=.git -cf - "$@" | tar -C "$WORK" -xf -
  for p in pt2-player pt2-patterns pt3-byte-sums no-z80ex no-ps2-bios no-rar-vgmstream no-libvgm no-shared-ptr-unique amiga-m68k; do
    patch -d "$WORK" -p1 -s -i "$PLUGIN/patches/$p.patch"
  done
  rm -f "$WORK/src/module/players/xsf/scph10000_he.inc" "$WORK/src/formats/archived/generic/rar.cpp" \
    "$WORK/src/module/players/external/vgmstream.cpp" "$WORK/src/module/players/external/libvgm.cpp"
  python3 -I "$PLUGIN/trim_players.py" "$WORK"
  mkdir -p "$WORK/apps/selecta-zxtune"
  cp "$PLUGIN/app.Makefile" "$WORK/apps/selecta-zxtune/Makefile"
  cp "$PLUGIN/stub.cpp" "$WORK/apps/selecta-zxtune/stub.cpp"
  cp "$PLUGIN/lazyusf2.Makefile" "$WORK/3rdparty/lazyusf2/Makefile"
  cp "$WORK/3rdparty/lazyusf2/usf/resampler.c" "$WORK/3rdparty/lazyusf2/usf/resampler.h" "$WORK/3rdparty/lazyusf2/rsp_hle/audio.c" "$WORK/3rdparty/lazyusf2/"
  touch "$WORK/.selecta-prepared"
fi
# ZXTUNE_PREPARE_ONLY=1: copy and patch only (I/O bound, so it can run outside the build queue).
[ -z "${ZXTUNE_PREPARE_ONLY:-}" ] || exit 0

cd "$WORK/apps/selecta-zxtune"
if [ -n "${CROSS_CXX:-}" ]; then
  # Amiga cross build (I1503): the m68k compilers drive ZXTune's linux platform. make/compilers/gcc.mak takes its tools
  # from tools.cxx/tools.cc/tools.ar (CC/CXX are ignored), so those are overridden.
  make -j"${ZXTUNE_JOBS:-2}" platform=linux release=1 system.zlib=1 \
    tools.cc="$CROSS_CC" tools.cxx="$CROSS_CXX" tools.ld="$CROSS_CXX" tools.ar="$CROSS_AR" \
    cxx_flags="$CROSS_FLAGS -include $PLUGIN/stdint-both.h -include $PLUGIN/amiga_dlfcn.h"
else
  make -j"${ZXTUNE_JOBS:-2}" platform=$PLATFORM release=1 system.zlib=1 \
    cxx_flags="-D_LIBCPP_ENABLE_CXX20_REMOVED_FEATURES -isystem /opt/homebrew/include -include $PLUGIN/stdint-both.h"
fi
touch "$STAMP"
