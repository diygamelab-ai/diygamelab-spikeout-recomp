#!/usr/bin/env bash
# Extend the upstream package without changing its build or signing code.
set -euo pipefail
version=$1 platform=$2 executable=$3 build=$4 out=$5
repo=$(cd "$(dirname "$0")/.." && pwd)
encoder=${FFMPEG_BINARY:?Provide the platform FFmpeg binary}
notices=${FFMPEG_NOTICES:?Provide the notices that accompany FFmpeg}
[[ -f "$encoder" && -f "$notices" ]]
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
case $platform in
    macos-arm64|macos-x64|windows-x64|linux-x64) ;;
    *) echo "Unsupported test platform: $platform" >&2; exit 1 ;;
esac

mkdir -p "$out"
out=$(cd "$out" && pwd)
name="diygamelab-spikeout-recomp-$version-$platform"
scratch=$(mktemp -d "$out/.diy-stage.XXXXXXXX")
trap 'rm -rf -- "$scratch"' EXIT
bash "$repo/tools/package-release.sh" "$version" "$platform" "$executable" "$build" "$scratch"
archive_extension=zip
[[ "$platform" != linux-x64 ]] || archive_extension=tar.gz
source="$scratch/spikeout-$version-$platform.$archive_extension"
utf8proc_license="$build/_deps/utf8proc-src/LICENSE.md"
sdl_image_license="$build/_deps/sdl3_image-src/LICENSE.txt"
opus_license="$build/_deps/opus-src/COPYING"
[[ -s "$utf8proc_license" && -s "$sdl_image_license" && -s "$opus_license" ]]


if [[ "$platform" == linux-x64 ]]; then
    stage="$scratch/$name"
    tar -xzf "$source" -C "$scratch"
    mv "$scratch/spikeout-$version-$platform" "$stage"
    install -m 755 "$encoder" "$stage/ffmpeg"
    cp "$notices" "$stage/FFMPEG-NOTICES.txt"
    cp "$utf8proc_license" "$stage/UTF8PROC-LICENSE.txt"
    cp "$sdl_image_license" "$stage/SDL3-IMAGE-LICENSE.txt"
    cp "$opus_license" "$stage/OPUS-LICENSE.txt"
    cp "$repo/assets/christmas/NOTICE.txt" "$stage/CHRISTMAS-NOTICES.txt"
    "${PYTHON:-python3}" "$repo/tools/verify-release-icons.py" linux "$stage/spikeout"
    tar --owner=0 --group=0 -czf "$scratch/$name.tar.gz" -C "$scratch" "$name"
elif [[ "$platform" == windows-x64 ]]; then
    stage="$scratch/$name"
    mkdir "$stage"
    "${PYTHON:-python3}" -m zipfile -e "$source" "$stage"
    cp "$encoder" "$stage/ffmpeg.exe"
    cp "$notices" "$stage/FFMPEG-NOTICES.txt"
    cp "$utf8proc_license" "$stage/UTF8PROC-LICENSE.txt"
    cp "$sdl_image_license" "$stage/SDL3-IMAGE-LICENSE.txt"
    cp "$opus_license" "$stage/OPUS-LICENSE.txt"
    cp "$repo/assets/christmas/NOTICE.txt" "$stage/CHRISTMAS-NOTICES.txt"
    cp "$repo/tools/launch-multiplayer.cmd" "$stage/Launch Multiplayer.cmd"
    "${PYTHON:-python3}" "$repo/tools/verify-release-icons.py" windows "$stage/spikeout.exe"
    (cd "$stage" && 7z a -tzip -bso0 "$scratch/$name.zip" ./* >/dev/null)
else
    ditto -x -k "$source" "$scratch"
    stage="$scratch/$name"
    mv "$scratch/spikeout-$version-$platform" "$stage"
    app="$stage/Spikeout Local Multiplayer.app"
    mv "$stage/Spikeout.app" "$app"
    cp "$encoder" "$app/Contents/MacOS/ffmpeg"
    cp "$notices" "$app/Contents/Resources/FFMPEG-NOTICES.txt"
    cp "$utf8proc_license" "$stage/UTF8PROC-LICENSE.txt"
    cp "$sdl_image_license" "$stage/SDL3-IMAGE-LICENSE.txt"
    cp "$opus_license" "$stage/OPUS-LICENSE.txt"
    chmod +x "$app/Contents/MacOS/ffmpeg"
    cp "$repo/assets/christmas/NOTICE.txt" "$stage/CHRISTMAS-NOTICES.txt"
    cp "$repo/tools/launch-multiplayer.command" "$stage/Launch Multiplayer.command"
    chmod +x "$stage/Launch Multiplayer.command"
    plist="$app/Contents/Info.plist"
    minimum=$(vtool -show-build "$app/Contents/MacOS/spikeout" | awk '$1 == "minos" { print $2; exit }')
    [[ -n "$minimum" ]]
    /usr/libexec/PlistBuddy -c "Set :LSMinimumSystemVersion $minimum" "$plist"
    /usr/libexec/PlistBuddy -c 'Set :CFBundleName Spikeout Local Multiplayer' "$plist"
    /usr/libexec/PlistBuddy -c 'Set :CFBundleDisplayName Spikeout Local Multiplayer' "$plist"
    /usr/libexec/PlistBuddy -c 'Set :CFBundleIdentifier com.diygamelab.spikeout-recomp' "$plist"
    /usr/libexec/PlistBuddy -c 'Add :NSMicrophoneUsageDescription string Use your microphone when you enable team voice or include your voice in a stream.' "$plist"
    codesign --force --sign - "$app/Contents/MacOS/ffmpeg"
    codesign --force --sign - "$app"
    codesign --verify --deep --strict "$app"
    "${PYTHON:-python3}" "$repo/tools/verify-release-icons.py" macos "$app"
    ditto -c -k --keepParent "$stage" "$scratch/$name.zip"
fi

mv "$scratch/$name.$archive_extension" "$out/$name.$archive_extension"
