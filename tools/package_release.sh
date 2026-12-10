#!/usr/bin/env bash
# Assemble MQ-5 release archives from built bundles and record SHA-256 of the exact binaries.
# Usage: tools/package_release.sh <version> <win-dll> <linux-bundle-dir> <sdk-dir> <out-dir>
set -euo pipefail
VER=$1; WIN_DLL=$2; LNX=$3; SDK=$4; OUT=$5
HERE=$(cd "$(dirname "$0")/.." && pwd)
rm -rf "$OUT"; mkdir -p "$OUT"

stage_common() {  # $1 = staging dir
  mkdir -p "$1/LICENSES"
  cp "$SDK/LICENSE.txt" "$1/LICENSES/VST3_SDK_MIT.txt"
  cp "$HERE/docs/RELEASE_v$VER.md" "$1/RELEASE_NOTES.md"
}

# ---- Windows x64 (MinGW-w64 cross test build)
W="$OUT/MQ-5-$VER-win-x64-test"
mkdir -p "$W/MQ-5.vst3/Contents/x86_64-win" "$W/MQ-5.vst3/Contents/Resources"
cp "$WIN_DLL" "$W/MQ-5.vst3/Contents/x86_64-win/MQ-5.vst3"
# moduleinfo.json is generated from the plug-in factory; the factory is identical on both platforms.
cp "$LNX/Contents/Resources/moduleinfo.json" "$W/MQ-5.vst3/Contents/Resources/moduleinfo.json"
stage_common "$W"
for f in /usr/share/doc/mingw-w64-common/copyright /usr/share/doc/gcc-mingw-w64-base/copyright; do
  [ -f "$f" ] && cp "$f" "$W/LICENSES/MinGW-w64_$(basename "$(dirname "$f")").txt"
done
cat > "$W/INSTALL.txt" <<TXT
MQ-5 $VER (R4N) - Windows x64 VST3 - ENGINEERING TEST BUILD, NOT OWNER-APPROVED

Install
  1. Close FL Studio.
  2. Copy the folder MQ-5.vst3 to C:\Program Files\Common Files\VST3\
     If an earlier MQ-5.vst3 exists there, first move it somewhere else (rollback copy).
  3. Start FL Studio > Options > Manage plugins > Find more plugins (or Rescan) and confirm MQ-5 0.1.0 by R4N.
Uninstall
  Delete C:\Program Files\Common Files\VST3\MQ-5.vst3 and rescan.
Rollback
  Delete the new MQ-5.vst3, move your saved earlier copy back, rescan.
Verify
  certutil -hashfile "C:\Program Files\Common Files\VST3\MQ-5.vst3\Contents\x86_64-win\MQ-5.vst3" SHA256
  must equal the value in SHA256SUMS.txt.
Limits of this build
  Built with MinGW-w64 GCC on Linux (the specified release toolchain is MSVC x64). Never loaded on Windows or in
  FL Studio. No custom editor yet (the host shows its generic parameter view). Not code-signed.
TXT
( cd "$W" && sha256sum MQ-5.vst3/Contents/x86_64-win/MQ-5.vst3 > SHA256SUMS.txt )

# ---- Linux x86_64 (validator-tested build of the same code)
L="$OUT/MQ-5-$VER-linux-x86_64-test"
mkdir -p "$L"; cp -r "$LNX" "$L/MQ-5.vst3"
stage_common "$L"
cp "$HERE/lab/results/vst3_validator_linux.txt" "$HERE/lab/results/vst3_host_test_linux.txt" "$L/"
printf 'Install: copy MQ-5.vst3 to ~/.vst3/ and rescan in your host. Uninstall: delete it.\n' > "$L/INSTALL.txt"
( cd "$L" && sha256sum MQ-5.vst3/Contents/x86_64-linux/MQ-5.so > SHA256SUMS.txt )

( cd "$OUT" && zip -qr "MQ-5-$VER-win-x64-test.zip" "$(basename "$W")" && zip -qr "MQ-5-$VER-linux-x86_64-test.zip" "$(basename "$L")" \
  && sha256sum *.zip > SHA256SUMS-archives.txt )
cat "$W/SHA256SUMS.txt" "$L/SHA256SUMS.txt" "$OUT/SHA256SUMS-archives.txt"
