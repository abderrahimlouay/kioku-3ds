#!/bin/sh
# Builds build-3ds/kioku.3dsx in devkitPro's container.
set -e
root=$(cd "$(dirname "$0")" && pwd)
# The RomFS, with a font of your own when OWN_FONT names a folder that holds regular.otf and bold.otf.
mkdir -p "$root/build-3ds/romfs"
rsync -a --delete "$root/romfs/" "$root/build-3ds/romfs/"
if [ -n "$OWN_FONT" ]; then python3 "$root/tools/own_font.py" "$OWN_FONT/regular.otf" "$OWN_FONT/bold.otf" "$root/build-3ds/romfs/fonts"; echo "With your own font: not for release."; fi
rm -f "$root/build-3ds/kioku.3dsx" "$root/build-3ds/kioku.cia" # a change in the RomFS alone would go unnoticed, and a font that must not be released could stay inside
docker run --rm --user "$(id -u):$(id -g)" -v "$root:$root" -w "$root" devkitpro/devkitarm:latest sh -ec "
    cmake -S . -B build-3ds -G Ninja -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/3DS.cmake -DCMAKE_BUILD_TYPE=Release >/dev/null
    cmake --build build-3ds -- -j 8"
python3 "$root/tools/check3dsx.py" "$root/build-3ds/kioku.3dsx" # Luma3DS would refuse to start a program that fails this
ls -l "$root/build-3ds/kioku.3dsx"
