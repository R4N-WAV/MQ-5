#!/usr/bin/env bash
# Build the Windows installer from a packaged Windows staging dir (tools/package_release.sh output).
# Usage: tools/build_installer.sh <version> <win-staging-dir> <out-dir>
set -euo pipefail
VER=$1; WIN=$2; OUT=$3
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)   # absolute: makensis resolves relative paths against the .nsi folder
HERE=$(cd "$(dirname "$0")/.." && pwd)
ST=$(mktemp -d)
cp -r "$WIN/MQ-5.vst3" "$WIN/LICENSES" "$WIN/RELEASE_NOTES.md" "$WIN/SHA256SUMS.txt" "$ST/"
cp "$HERE/resource/mq5.ico" "$ST/mq5.ico"
{
  echo "R4N MQ-5 $VER - notices"
  echo
  echo "MQ-5 is provided as is, without warranty. Back up your projects before use."
  echo "Windows binary: cross-compiled with MinGW-w64; not code-signed (Windows SmartScreen may warn)."
  echo
  echo "Third-party components included in the plug-in binary:"
  echo " - Steinberg VST3 SDK 3.8.1 (MIT License), full text below."
  echo " - GCC/MinGW-w64 runtime libraries (statically linked; GCC Runtime Library Exception and"
  echo "   mingw-w64 permissive licences; texts installed in the LICENSES folder)."
  echo
  echo "------------------------------------------------------------------------"
  cat "$WIN/LICENSES/VST3_SDK_MIT.txt"
} | sed 's/$/\r/' > "$ST/NOTICES.txt"
mkdir -p "$OUT"
VER_NUM=$(printf "%s" "$VER" | sed -E 's/^([0-9]+\.[0-9]+\.[0-9]+).*/\1/')
makensis -V2 -DVERSION="$VER" -DVERSION_NUM="$VER_NUM" -DSTAGE="$ST" -DOUTFILE="$OUT/MQ-5-$VER-win-x64-setup.exe" "$HERE/installer/mq5_installer.nsi"
rm -rf "$ST"
( cd "$OUT" && sha256sum "MQ-5-$VER-win-x64-setup.exe" )
