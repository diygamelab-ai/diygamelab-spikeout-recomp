#!/usr/bin/env bash
# Pinned LGPL FFmpeg with native macOS VideoToolbox, no third-party dylibs.
set -euo pipefail
[ "$(uname -s)" = Darwin ]
[ "$(uname -m)" = x86_64 ]
export MACOSX_DEPLOYMENT_TARGET=13.3
root="$PWD/.ffmpeg"
source_commit=f46e514491172d15bd74b4abb1814cd2f05a763e
source_url="https://github.com/FFmpeg/FFmpeg/archive/$source_commit.tar.gz"
mkdir -p "$root/src"
curl -fL --retry 3 "$source_url" -o "$root/source.tar.gz"
echo "1fa39b5a6ae9ac02c2cf280ec5cc8321a0dd0b9ab34b6c73133cafccaf5dfa79  $root/source.tar.gz" | shasum -a 256 -c
tar -xzf "$root/source.tar.gz" -C "$root/src" --strip-components=1
cd "$root/src"
./configure --prefix="$root" --arch=x86_64 --target-os=darwin \
    --disable-shared --enable-static --disable-autodetect --disable-x86asm \
    --disable-doc --disable-debug --disable-ffplay --disable-ffprobe \
    --enable-videotoolbox --enable-audiotoolbox --enable-securetransport \
    --extra-cflags=-mmacosx-version-min=13.3 --extra-ldflags=-mmacosx-version-min=13.3
make -j3
make install
{
    echo 'FFmpeg 7.1.3 (LGPL 2.1 or later), built from the following pinned source:'
    echo "$source_url"
    echo 'Build recipe: tools/build-intel-ffmpeg.sh in the accompanying source branch.'
    echo 'No external libraries enabled; native Apple VideoToolbox / AudioToolbox.'
    cat COPYING.LGPLv2.1
    cat LICENSE.md
    "$root/bin/ffmpeg" -version
} > "$root/FFMPEG-NOTICES.txt"
test "$(lipo -archs "$root/bin/ffmpeg")" = x86_64
"$root/bin/ffmpeg" -hide_banner -encoders | grep h264_videotoolbox
# Exercise container decoding and filters without requiring a GPU on the runner.
"$root/bin/ffmpeg" -v error -f lavfi -i testsrc2=size=64x64:rate=30 \
    -f lavfi -i sine=frequency=440:sample_rate=48000 -t 1 \
    -c:v ffv1 -pix_fmt bgra -c:a pcm_s16le -f matroska "$root/input.mkv"
"$root/bin/ffmpeg" -v error -i "$root/input.mkv" -vf setsar=1,fps=30 \
    -pix_fmt yuv420p -c:v rawvideo -c:a pcm_s16le -f nut "$root/check.nut"
"$root/bin/ffmpeg" -v error -i "$root/input.mkv" -vn -c:a aac -f flv "$root/audio.flv"
