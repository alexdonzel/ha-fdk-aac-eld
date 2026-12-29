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
    -DBUILD_SHARED_LIBS=OFF
# Only the AAC library: the xHE-AAC library in the same tree isn't needed
cmake --build build/fdk-aac/out --target fdk-aac -j"$(nproc)"

# The library's public headers, as its install step lays them out
mkdir -p build/include/fdk-aac
for h in libSYS/include/machine_type.h libSYS/include/genericStds.h \
         libSYS/include/FDK_audio.h libSYS/include/syslib_channelMapDescr.h \
         libAACenc/include/aacenc_lib.h libAACdec/include/aacdecoder_lib.h; do
    cp "build/fdk-aac/cpp/$h" build/include/fdk-aac/
done

mkdir -p "dist/$machine"
gcc -O2 -Wall -Wno-unused-function -c src/eld-enc.c -o build/eld-enc.o \
    -I build/include
# The library is C++, so link with g++; -static removes any dependency on the
# host's libraries, so the binary runs in any Home Assistant installation
g++ -static -o "dist/$machine/eld-enc" build/eld-enc.o build/fdk-aac/out/libfdk-aac.a -lm
strip "dist/$machine/eld-enc"

for args in "" "-f 512" "-r 24000 -b 32000" "-r 32000 -b 48000"; do
    # shellcheck disable=SC2086
    "dist/$machine/eld-enc" $args --selftest
done
file "dist/$machine/eld-enc" 2>/dev/null || true

enc="dist/$machine/eld-enc"
if "$enc" --nut --loas </dev/null 2>/dev/null; then exit 1; fi
if "$enc" --nut -f 512 </dev/null 2>/dev/null; then exit 1; fi
dd if=/dev/zero of=build/input.pcm bs=960 count=80 2>/dev/null
"$enc" --loas <build/input.pcm >build/legacy.loas
test -s build/legacy.loas
"$enc" --nut <build/input.pcm >build/doorbell.nut
apk add --no-cache ffmpeg >/dev/null
ffprobe -v error -show_entries packet=pts -of csv=p=0 build/doorbell.nut >build/pts
awk 'NF && ($1 != (NR-1)*480) {exit 1} END {if (NR < 80) exit 1}' build/pts
