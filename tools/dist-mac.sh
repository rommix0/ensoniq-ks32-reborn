#!/usr/bin/env bash
# macOS counterpart of tools/dist.ps1: builds the KS-32 Standalone, VST3 and Audio Unit (Apple Clang,
# Release, for both Apple Silicon and Intel, macOS 11 and later) in build-dist-mac and assembles
# dist/KS-32-<version>-macos: KS-32.app, KS-32.vst3, KS-32.component, README.md, LICENSE and the app
# guide. --rom-folder copies the six ROM files the app needs into its roms folder, which the Standalone
# takes on its first start. The ROMs are Ensoniq's: a dist with them is for your own use only.
#
#   tools/dist-mac.sh [--rom-folder <folder with the ROMs>]
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD

rom_folder=
if [ "${1:-}" = --rom-folder ]; then rom_folder=${2:?--rom-folder needs a folder}; fi

version=$(sed -nE 's/^ *VERSION ([0-9]+\.[0-9]+\.[0-9]+).*/\1/p' app/CMakeLists.txt | head -1)
[ -n "$version" ] || { echo 'No VERSION in app/CMakeLists.txt' >&2; exit 1; }

if [ ! -f build-dist-mac/CMakeCache.txt ]; then
    cfg=(-S . -B build-dist-mac -DCMAKE_BUILD_TYPE=Release -DENS_BUILD_APP=ON
         "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0)
    if [ -d build-juce/juce-src ]; then cfg+=("-DFETCHCONTENT_SOURCE_DIR_JUCE=$root/build-juce/juce-src"); fi
    cmake "${cfg[@]}"
fi
cmake --build build-dist-mac --parallel "$(sysctl -n hw.ncpu)" --target KS32_Standalone KS32_VST3 KS32_AU

art=build-dist-mac/app/KS32_artefacts/Release
out=dist/KS-32-$version-macos
rm -rf "$out"
mkdir -p "$out"
for b in Standalone/KS-32.app VST3/KS-32.vst3 AU/KS-32.component; do
    cp -R "$art/$b" "$out/"
    b=$out/$(basename "$b")
    lipo "$b/Contents/MacOS/KS-32" -verify_arch arm64 x86_64
    # Ad hoc: there is no Apple developer certificate. The linker signs only the executable, and macOS
    # calls a downloaded bundle damaged when its signature does not cover the whole of it.
    codesign --force --sign - "$b"
    codesign --verify --strict "$b"
done
cp README.md app_preview.png LICENSE "$out/"
cp docs/ks32app.md "$out/APP-GUIDE.md"

if [ -n "$rom_folder" ]; then
    for f in ks32/ks32v301upper.bin ks32/ks32v301lower.bin sq1-u25.bin sq1-u26.bin rom2.u39 rom3.u38; do
        [ -f "$rom_folder/$f" ] || { echo "ROM missing: $rom_folder/$f" >&2; exit 1; }
        mkdir -p "$(dirname "$out/roms/$f")"
        cp "$rom_folder/$f" "$out/roms/$f"
    done
fi
echo "dist: $root/$out"
