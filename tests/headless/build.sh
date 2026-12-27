#!/bin/sh
# Fetches melonDS 1.1 (GPLv3) and builds the headless test runner into build/dsrun.
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
src=${MELONDS_SRC:-$root/build/melonDS}
[ -d "$src/src" ] || git clone -q --depth 1 --branch 1.1 https://github.com/melonDS-emu/melonDS.git "$src"
b=${MELONDS_BUILD:-$root/build/melonDS-build}
if [ ! -f "$b/src/libcore.a" ]; then
    cmake -S "$src" -B "$b" -DCMAKE_BUILD_TYPE=Release -DBUILD_QT_SDL=OFF -DENABLE_OGLRENDERER=OFF \
        -DENABLE_GDBSTUB=OFF -DENABLE_JIT=ON -DENABLE_LTO_RELEASE=OFF >/dev/null
    cmake --build "$b" -j6 --target core >/dev/null
fi
mkdir -p "$root/build"
c++ -std=c++17 -O2 -DJIT_ENABLED -I"$src/src" "$here/main.cpp" "$here/platform.cpp" "$src/src/net/LocalMP.cpp" \
    "$b/src/libcore.a" "$b/src/teakra/src/libteakra.a" -o "$root/build/dsrun"
echo "built $root/build/dsrun"
