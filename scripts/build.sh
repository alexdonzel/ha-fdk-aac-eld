#!/bin/sh
# Build a static eld-enc for this machine from an unmodified FDK AAC release
# and run its selftests. Meant to run in an Alpine container (musl), e.g.
#   docker run --rm -v "$PWD:/w" -w /w alpine:3.22 sh scripts/build.sh v3.0.0
# Writes dist/<machine>/eld-enc.
set -eu

tag=${1:?usage: build.sh <fdk-aac tag>}
machine=$(uname -m)

apk add --no-cache build-base cmake git >/dev/null

rm -rf build/fdk-aac
git clone --quiet --depth 1 --branch "$tag" https://github.com/mstorsjo/fdk-aac build/fdk-aac
cmake -S build/fdk-aac -B build/fdk-aac/out -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_SHARED_LIBS=OFF -DCMAKE_INSTALL_PREFIX="$PWD/build/prefix" \
    -DFDK_AAC_INSTALL_CMAKE_CONFIG_MODULE=OFF -DFDK_AAC_INSTALL_PKGCONFIG_MODULE=OFF
cmake --build build/fdk-aac/out --target fdk-aac -j"$(nproc)"
cmake --install build/fdk-aac/out --component DEV

mkdir -p "dist/$machine"
gcc -O2 -Wall -Wno-unused-function -c src/eld-enc.c -o build/eld-enc.o \
    -I build/prefix/include
# The library is C++, so link with g++; -static removes any dependency on the
# host's libraries, so the binary runs in any Home Assistant installation
g++ -static -o "dist/$machine/eld-enc" build/eld-enc.o build/prefix/lib/libfdk-aac.a -lm
strip "dist/$machine/eld-enc"

for args in "" "-f 512" "-r 24000 -b 32000" "-r 32000 -b 48000"; do
    # shellcheck disable=SC2086
    "dist/$machine/eld-enc" $args --selftest
done
file "dist/$machine/eld-enc" 2>/dev/null || true
