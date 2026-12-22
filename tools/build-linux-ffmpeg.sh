#!/usr/bin/env bash
# Build the standalone Linux livestream encoder inside the Steam Runtime SDK.
set -euo pipefail
test "$(uname -s)" = Linux
test "$(uname -m)" = x86_64
command -v nasm >/dev/null
openssl_root=${1:?Pass the static OpenSSL installation from the Steam Runtime build}
test -f "$openssl_root/lib/libssl.a"
test -f "$openssl_root/lib/libcrypto.a"

root="$PWD/.ffmpeg"
ffmpeg_commit=c9651e82dfe7c402cdf9df5e865a9009494a0613
x264_commit=31e19f92f00c7003fa115047ce50978bc98c3a0d
ffmpeg_url="https://github.com/FFmpeg/FFmpeg/archive/$ffmpeg_commit.tar.gz"
x264_url="https://github.com/mirror/x264/archive/$x264_commit.tar.gz"
mkdir -p "$root/ffmpeg-src" "$root/x264-src"
cd "$root"
curl -fsSL --retry 3 "$ffmpeg_url" -o ffmpeg.tar.gz
curl -fsSL --retry 3 "$x264_url" -o x264.tar.gz
sha256sum -c <<'SUMS'
806253e6835d8468538b680435cd4c29379206a27659aeded5da1604f847fb7f  ffmpeg.tar.gz
d053c9d86988d6bc78237ca5205865c5ddf99c98ef4cd9927eec8f6d388f6dd9  x264.tar.gz
SUMS
tar -xzf ffmpeg.tar.gz -C ffmpeg-src --strip-components=1
tar -xzf x264.tar.gz -C x264-src --strip-components=1

export CC=gcc-14
x264_options=(--enable-static --disable-cli --enable-pic --bit-depth=8)
(
    cd x264-src
    ./configure --prefix="$root/x264" "${x264_options[@]}"
    make -j3
    make install
)
ffmpeg_options=(
    --disable-shared --enable-static --disable-autodetect
    --enable-gpl --enable-version3 --enable-libx264 --enable-openssl
    --pkg-config-flags=--static
    --disable-doc --disable-debug --disable-ffplay --disable-ffprobe
)
(
    cd ffmpeg-src
    PKG_CONFIG_PATH="$root/x264/lib/pkgconfig:$openssl_root/lib/pkgconfig" \
        ./configure --prefix="$root" "${ffmpeg_options[@]}"
    make -j3
    make install
)

{
    printf 'Standalone FFmpeg (GPL version 3 or later) with x264 and OpenSSL.\n'
    printf 'Corresponding FFmpeg source: %s\nCorresponding x264 source: %s\n' "$ffmpeg_url" "$x264_url"
    printf 'Build recipe: tools/build-linux-ffmpeg.sh in the accompanying Spikeout source tree.\n'
    printf 'x264 configuration: %s\n' "${x264_options[*]}"
    printf 'FFmpeg configuration: %s\n' "${ffmpeg_options[*]}"
    cat ffmpeg-src/COPYING.GPLv3 x264-src/COPYING "$openssl_root/LICENSE.txt"
} > FFMPEG-NOTICES.txt
