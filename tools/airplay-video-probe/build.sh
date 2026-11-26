#!/bin/sh
# Builds AirPlayVideoProbe.app into $1 (default: ./build). Run through buildq, see README.md.
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=${1:-$here/build}
app="$out/AirPlayVideoProbe.app"
mkdir -p "$app/Contents/MacOS"
cp "$here/Info.plist" "$app/Contents/Info.plist"
clang -fobjc-arc -O2 -Wall -Wextra -Wno-unused-parameter -mmacosx-version-min=11.0 \
  -framework AppKit -framework AVFoundation -framework AVKit -framework CoreMedia -framework CoreVideo \
  -framework CoreText -framework UniformTypeIdentifiers \
  -o "$app/Contents/MacOS/AirPlayVideoProbe" "$here/probe.m"
codesign -s - --force "$app"
echo "built $app"
