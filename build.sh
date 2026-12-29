#!/bin/sh
# Builds build-3ds/kioku.3dsx in devkitPro's container.
set -e
root=$(cd "$(dirname "$0")" && pwd)
docker run --rm --user "$(id -u):$(id -g)" -v "$root:$root" -w "$root" devkitpro/devkitarm:latest sh -ec "
    cmake -S . -B build-3ds -G Ninja -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/3DS.cmake -DCMAKE_BUILD_TYPE=Release >/dev/null
    cmake --build build-3ds -- -j 8"
python3 "$root/tools/check3dsx.py" "$root/build-3ds/kioku.3dsx" # Luma3DS would refuse to start a program that fails this
ls -l "$root/build-3ds/kioku.3dsx"
