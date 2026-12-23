#!/bin/bash
# Build the SDL2 the Wii U app links: the SDL 2.32.10 release + two patches.
#   0001-wiiu-port.patch   Wii U backend port (shared with DOSBox for Wii U)
#   0002-wiistation.patch GX2 interop, texture color buffer, window texture
#                          in MEM1, ProcUI throttle (zlib, like SDL)
# Usage: deps/sdl2-wiiu/build.sh [SDL2-2.32.10.tar.gz]
#   without an argument the tarball is downloaded from libsdl.org.
# Output: deps/sdl2-wiiu/prefix (lib/libSDL2.a + include), the default
#   SDL2_WIIU_PREFIX of Gamecube/Makefile_WiiU.
set -euo pipefail
: "${DEVKITPRO:?set DEVKITPRO}"
here=$(cd "$(dirname "$0")" && pwd)
ver=2.32.10
sha=5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165
tgz=${1:-$here/SDL2-$ver.tar.gz}
[ -f "$tgz" ] || curl -fL -o "$tgz" "https://www.libsdl.org/release/SDL2-$ver.tar.gz"
echo "$sha  $tgz" | sha256sum -c -
work=$here/work; rm -rf "$work"; mkdir -p "$work"
tar -xzf "$tgz" -C "$work"
src=$work/SDL2-$ver
patch -d "$src" -p1 -s < "$here/0001-wiiu-port.patch"
patch -d "$src" -p1 -s < "$here/0002-wiistation.patch"
cmake -S "$src" -B "$work/build" -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/WiiU.cmake" \
	-DCMAKE_BUILD_TYPE=Release -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TESTS=OFF >/dev/null
cmake --build "$work/build" -j"$(nproc)" >/dev/null
# cmake --install wants to write into portlibs: copy instead.
rm -rf "$here/prefix"; mkdir -p "$here/prefix/lib" "$here/prefix/include/SDL2"
cp "$work/build/libSDL2.a" "$work/build/libSDL2main.a" "$here/prefix/lib/"
cp "$work"/build/include/SDL2/*.h "$here/prefix/include/SDL2/"
cp "$work/build/include-config-release/SDL2/SDL_config.h" "$here/prefix/include/SDL2/"
echo "built $here/prefix/lib/libSDL2.a"
