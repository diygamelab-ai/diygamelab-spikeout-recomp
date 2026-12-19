#!/usr/bin/env bash
# A release download, as GitHub's release workflow (.github/workflows/release.yml) makes it on each system: the window
# built with the JIT (no game code inside: the game is translated from the player's own ROM set at its first start),
# stripped, with the licences and a short readme; and beside it the same program with its debug symbols (for reading
# crash reports: tools/player_report.hpp).
#
#   tools/package-release.sh VERSION PLATFORM EXE BUILD_DIR OUT
#     PLATFORM: windows-x64, linux-x64, macos-arm64 or macos-x64; EXE: the built spikeout-jit; BUILD_DIR: its build folder (the
#     libraries' sources are in BUILD_DIR/_deps); OUT: where the files go.
#   FFMPEG_BINARY=FILE and FFMPEG_NOTICES=FILE: include a standalone livestream encoder and its notices.
#   LLVM_LICENSE=FILE: use the licence from the local LLVM source instead of downloading it.
#   OPENSSL_LICENSE=FILE: OpenSSL's licence, when OpenSSL is built in (Linux, macOS).
#   DIY Windows: SPIKEOUT_LOCAL_MULTIPLAYER=1, WINDOWS_READOBJ=llvm-readobj,
#   WINDOWS_STRIP=strip (or llvm-strip). WINDOWS_CLANG=1 for LLVM-MinGW.
#   PYTHON=python if the build host calls Python 3 python (e.g. Windows Git Bash).
#
# (tools/make-release.ps1 is the same for a build on this PC; this one is what the downloads are made with.)
set -euo pipefail
version=$1 platform=$2 exe=$3 build=$4 out=$5
repo=$(cd "$(dirname "$0")/.." && pwd)
python_cmd=${PYTHON:-python3}
mkdir -p "$out"
out=$(cd "$out" && pwd)
exe=$(cd "$(dirname "$exe")" && pwd)/$(basename "$exe") # (whole paths: the steps below change folder)
build=$(cd "$build" && pwd)
name="spikeout-$version-$platform"
local_multiplayer=${SPIKEOUT_LOCAL_MULTIPLAYER:-0}
if [ "$local_multiplayer" = 1 ]; then
    if ! grep -qx "SPIKEOUT_VERSION:STRING=$version" "$build/CMakeCache.txt"; then
        echo "DIY package version must match the build cache ($version)." >&2
        exit 1
    fi
    # The DIY 0.2.52 release includes the Christmas course. A valid ZIP with a
    # default CMake cache can silently omit it, so reject that build here.
    if ! grep -qx 'SPIKEOUT_TEST_COURSE:BOOL=ON' "$build/CMakeCache.txt"; then
        echo 'DIY package requires -DSPIKEOUT_TEST_COURSE=ON (Christmas course).' >&2
        exit 1
    fi
    for feature in SPIKEOUT_FRONTEND SPIKEOUT_GPU SPIKEOUT_LOBBY SPIKEOUT_LLVM_JIT; do
        if ! grep -qx "$feature:BOOL=ON" "$build/CMakeCache.txt"; then
            echo "DIY package requires -D$feature=ON (0.2.52 feature baseline)." >&2
            exit 1
        fi
    done
    for setting in SPIKEOUT_UPDATE_KEY SPIKEOUT_DIY_REPORT_CLIENT_ID SPIKEOUT_MANUAL_REPORT_PUBLIC_KEY; do
        if ! grep -Eq "^$setting:STRING=.+$" "$build/CMakeCache.txt"; then
            echo "DIY package requires a nonempty $setting (0.2.52 feature baseline)." >&2
            exit 1
        fi
    done
    if [[ "$platform" = macos-* ]] && { [ -z "${FFMPEG_BINARY:-}" ] || [ -z "${FFMPEG_NOTICES:-}" ]; }; then
        echo 'DIY macOS package requires FFMPEG_BINARY and FFMPEG_NOTICES, as in 0.2.52.' >&2
        exit 1
    fi
    if [[ "$platform" = macos-* ]] && ! grep -qx 'CMAKE_BUILD_TYPE:STRING=RelWithDebInfo' "$build/CMakeCache.txt"; then
        echo 'DIY macOS package requires -DCMAKE_BUILD_TYPE=RelWithDebInfo for its debug-symbols ZIP.' >&2
        exit 1
    fi
fi
app_name=Spikeout
bundle_id=io.github.tastyrepublic.spikeout-recomp
if [ "$local_multiplayer" = 1 ]; then
    [[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo 'DIY releases require MAJOR.MINOR.PATCH.' >&2; exit 1; }
    case "$platform" in
        macos-arm64) name="diygamelab-spikeout-recomp-$version-macos-arm64" ;;
        *) name="diygamelab-spikeout-recomp-$version-$platform" ;;
    esac
    app_name='Spikeout Local Multiplayer'
    bundle_id=com.diygamelab.spikeout.protocol15
fi
ffmpeg_binary=${FFMPEG_BINARY:-}
ffmpeg_notices=${FFMPEG_NOTICES:-}
if [ -n "$ffmpeg_binary" ] || [ -n "$ffmpeg_notices" ]; then
    case "$platform" in
        macos-arm64|macos-x64|windows-x64|linux-x64) ;;
        *) echo "Unsupported platform for bundled FFmpeg: $platform." >&2; exit 1 ;;
    esac
    if [ ! -s "$ffmpeg_binary" ] || [ ! -s "$ffmpeg_notices" ]; then
        echo "Set FFMPEG_BINARY and FFMPEG_NOTICES to the encoder and its licence and source notices." >&2
        exit 1
    fi
fi
stage="$out/$name"
rm -rf "$stage" && mkdir -p "$stage"

# The version built in (src/net/update.cpp marks it in the file)
if ! grep -aq "SPIKEOUT_VERSION=$version" "$exe"; then
    echo "$exe is not version $version (build it with -DSPIKEOUT_VERSION=$version)" >&2
    exit 1
fi

dep() { # a library's source folder: the build's own, else the one it was pointed at
    local d="$build/_deps/$1-src"
    [ -d "$d" ] && { echo "$d"; return; }
    sed -n "s/^FETCHCONTENT_SOURCE_DIR_$(echo "$1" | tr a-z A-Z):PATH=//p" "$build/CMakeCache.txt"
}
llvm_license=${LLVM_LICENSE:-}
llvm_license_is_temporary=0
if [ -z "$llvm_license" ]; then
    llvm_license=$(mktemp)
    llvm_license_is_temporary=1
    curl -fsSL https://raw.githubusercontent.com/llvm/llvm-project/llvmorg-18.1.8/llvm/LICENSE.TXT -o "$llvm_license"
fi

notices="$stage/THIRD-PARTY-NOTICES.txt"
{
    echo "Spikeout: Final Edition recomp $version: the libraries and files built into it, and their licences."
    echo "The program itself is under the GNU GPL version 3 (LICENSE.txt)."
    part() { # (a licence file missing: the build took that library from the system, not built in: said, and stopped)
        [ -f "$2" ] || { echo "package-release.sh: no licence file for: $1 ($2): is it built in?" >&2; exit 1; }
        echo; printf '=%.0s' {1..78}; echo; echo "$1"; printf '=%.0s' {1..78}; echo; cat "$2"; }
    part "SDL 3 (zlib licence)" "$(dep sdl3)/LICENSE.txt"
    part "SDL_image 3 (zlib licence, GIF decoder)" "$(dep sdl3_image)/LICENSE.txt"
    part "RmlUi (MIT)" "$(dep rmlui)/LICENSE.txt"
    part "RmlUi's SDL GPU renderer" "$repo/third_party/rmlui_sdl_gpu/LICENSE.txt"
    part "FreeType (FreeType Licence). Portions of this software are copyright (c) The FreeType Project (www.freetype.org). All rights reserved." "$(dep freetype)/docs/FTL.TXT"
    part "LLVM 18.1.8 (Apache 2.0 with LLVM exceptions)" "$llvm_license"
    part "curl" "$(dep curl)/COPYING"
    [ -n "${OPENSSL_LICENSE:-}" ] && part "OpenSSL (Apache 2.0)" "$OPENSSL_LICENSE"
    part "utf8proc (MIT and Unicode data licences)" "$(dep utf8proc)/LICENSE.md"
    part "Zstandard (BSD)" "$(dep zstd)/LICENSE"
    part "Opus (BSD)" "$(dep opus)/COPYING"
    part "minimp3 (CC0)" "$repo/third_party/minimp3/LICENSE"
    part "QR Code generator, Project Nayuki (MIT)" "$repo/third_party/qrcodegen/LICENSE"
    part "Monocypher (CC0 or BSD-2-Clause)" "$repo/third_party/monocypher/LICENCE.md"
    part "Moira" "$repo/third_party/moira/LICENSE"
    part "Barlow Condensed font (SIL Open Font License)" "$repo/assets/fonts/OFL.txt"
    part "Country flags" "$repo/assets/ui/flags-LICENSE.txt"
    part "Santa Hat models" "$repo/assets/christmas/NOTICE.txt"
    part "Christmas course assets" "$repo/assets/custom-stage/NOTICE.txt"
    part "SDL_GameControllerDB, controller layouts (zlib licence)" "$repo/assets/controllers/LICENSE.txt"
    case $platform in
    windows-*)
        if [ "${WINDOWS_CLANG:-0}" = 1 ]; then
            echo
            echo "LLVM libc++, libc++abi, libunwind and compiler-rt (Apache 2.0 with LLVM exceptions)."
        else
        echo; printf '=%.0s' {1..78}; echo; echo "winpthreads (mingw-w64), Windows only (MIT)"; printf '=%.0s' {1..78}; echo
        echo "Copyright (c) 2011 mingw-w64 project"
        echo "Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated"
        echo "documentation files (the \"Software\"), to deal in the Software without restriction, including without limitation the"
        echo "rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit"
        echo "persons to whom the Software is furnished to do so, subject to the following conditions:"
        echo "The above copyright notice and this permission notice shall be included in all copies or substantial portions of the"
        echo "Software."
        echo "THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED."
        echo
        echo "The GNU C++ library (libstdc++) and libgcc: GPL version 3 with the GCC Runtime Library Exception."
        fi ;;
    linux-*)
        echo
        echo "The GNU C++ library (libstdc++) and libgcc, built in: GPL version 3 with the GCC Runtime Library Exception." ;;
    esac
} > "$notices"
if [ "$llvm_license_is_temporary" = 1 ]; then rm -f "$llvm_license"; fi
if [ -n "$ffmpeg_binary" ]; then cp "$ffmpeg_notices" "$stage/FFMPEG-NOTICES.txt"; fi
cp "$repo/LICENSE" "$stage/LICENSE.txt"

case $platform in
windows-*) data='C:\Users\<you>\AppData\Roaming\spikeout-recomp\Spikeout (%APPDATA%\spikeout-recomp\Spikeout)' ;;
linux-*) data='~/.local/share/spikeout-recomp/Spikeout' ;;
macos-*) data='~/Library/Application Support/spikeout-recomp/Spikeout' ;;
esac
{
    if [ "$local_multiplayer" = 1 ]; then
        echo 'DIY Game Lab edition: optional player accounts, friends and voice independently operated by DIY Game Lab.'
        echo 'These services require registration and email verification. Ordinary compatible network play needs no service account.'
        echo 'Not operated by the original Spikeout Recomp project. Original game/client attribution and licenses are retained.'
        echo 'Service support: support@diygamelab.com'
        echo 'Friendly Fire HUD shows hit and K.O. counts while signed in: your row totals what you dealt to teammates; each teammate row shows what they dealt to you.'
        echo 'App startup syncs pending account match totals; Retry or Skip for now if offline.'
        echo 'Player account > Friendly Fire History shows saved totals. This needs DIY VPS 0.4.8.'
        echo 'Local CSVs and sync journals are stored in the friendly-fire folder in your game data.'
        echo 'Game networking: protocol 16, using the original public lobby. Voice-only rooms require compatible voice support, not sign-in or an open mic.'
        echo
    fi
    cat <<EOF
Spikeout: Final Edition recomp $version

The arcade game Spikeout: Final Edition (Sega, 1999), recompiled to run natively.
No game files are included: no ROMs and nothing made from them. You need your own
ROM set, spikeofe.zip, as MAME and Supermodel have it.

First start: choose spikeofe.zip in the window. The game is then translated from it
(about 15-25 seconds, once; later starts take a moment). Esc opens the menu.

Your settings, the rankings, the translated game and the game's log (spikeout.log):
$data
To keep them next to the program instead, put an empty file called portable.txt
beside it. Save states (F9) go in its saves folder, screenshots (F12) in its
screenshots folder.

Something wrong? Open Esc > Game > Report a problem. Describe what happened and
choose Send to GitHub after signing in. Your description and diagnostic text
will be public on DIY Game Lab's GitHub Issues:
https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/issues
Use Save as a zip to keep the full diagnostics on your computer. For network or
speed problems, turn on Detailed logging first, restart and reproduce the problem.

New versions: at start the game asks GitHub whether a newer one is out, and the menu
says so (Esc > Game > Check for updates turns that off). Choose it there to install
it: the game downloads it, checks it, and starts again as it. The version before is
kept in the spikeout-update folder beside the game (Esc > Game > Go back). Players
need the same version to play together.
EOF
    if [ "$local_multiplayer" = 1 ]; then
        echo
        if [ -n "$ffmpeg_binary" ]; then
            echo "Live stream: FFmpeg is included. Sign in under Player account."
        else
            echo "Live stream: install FFmpeg and sign in under Player account."
        fi
        cat <<'EOF'
Fill in the YouTube push address, stream key, and an unused watching link in Live settings.
Choose 720p, 1080p, 1440p or 2160p in Live settings. The menu creates and
saves youtube-live.ini as plain text on macOS and Windows, including the stream key.
Start a broadcast from the menu, in a room or during a game. Private settings
screens are replaced by a holding screen. Stopping from the menu clears the
watching link used for that broadcast. If an older build encrypted the settings
file, re-enter them once. The old file is kept as a backup.

Change the layout, joystick overlay, artwork and Stream audio while live.
Game effects and character voices, original or custom background music, room
voice and your microphone are controlled separately from what you hear locally.
Choose a local MP3 or WAV for custom music. Room voice and microphone start off.
Resolution, push address, stream key and watching link changes apply next time.

Put optional transparent PNG or animated GIF files in live-art alongside
settings.ini. Folders are spike, white, linda, tenshin, empty-seat,
empty-side, solo-left and solo-right. Same-name files come first,
followed by filename order.
Choose a single PNG, a PNG slideshow or a looping GIF for each folder.
EOF
    fi
    case $platform in
    windows-*)
        if [ "$local_multiplayer" = 1 ]; then
            echo
            echo 'Windows 10 or 11, x64. Extract the ZIP to a local folder and open spikeout.exe.'
            echo 'The release includes its program dependencies. No compiler, installer, or extra DLLs are needed.'
            echo 'The EXE is unsigned. You can move the extracted files to another PC and choose your own ROM on first start.'
        fi ;;
    linux-*)
        echo
        echo "Linux: built in Valve's Steam Runtime (sniper) SDK: runs on Linux from about 2020 on"
        echo "(glibc 2.31 or later), the Steam Deck included. Make it runnable (chmod +x spikeout) if"
        echo "your file manager doesn't."
        echo "The icon is spikeout.png (for Steam's artwork, as a non-Steam game). ./add-to-menu.sh adds"
        echo "Spikeout to your desktop's applications menu, with the icon (again if you move the folder)."
        echo "The Steam Deck, step by step: https://github.com/diygamelab-ai/diygamelab-spikeout-recomp/blob/main/docs/steam-deck.md" ;;
    macos-*)
        echo
        [ "$platform" = macos-arm64 ] && kind="Apple silicon: M1 and later" || kind="Intel processors"
        minimum=$(/usr/bin/vtool -show-build "$exe" | awk '$1 == "minos" {print $2; exit}')
        echo "macOS $minimum or later, for Macs with $kind. Not Apple-notarized: on first launch use the macOS approval flow,"
        echo "such as System Settings > Privacy & Security > Open Anyway. This Mac"
        echo "build includes its program dependencies; no Homebrew or developer tools are needed." ;;
    esac
    echo
    if [ "$local_multiplayer" = 1 ] && [ "$platform" = windows-x64 ]; then
        echo "DIY Game Lab release. Not affiliated with or endorsed by SEGA."
    else
        echo "This is a preview build. Not affiliated with or endorsed by SEGA."
    fi
    if [ "$local_multiplayer" = 1 ]; then
        case "$platform" in
            macos-*) launcher='Launch Multiplayer.command' ;;
            windows-x64) launcher='Launch Multiplayer.cmd' ;;
            *) launcher='' ;;
        esac
        if [ -n "$launcher" ]; then
            cat <<EOF

Local multiplayer: double-click $launcher once for each local
player (up to four). Select each window and press and release a button on
that player's controller. One player hosts on This network; the others join
that nearby game. Each player has their own settings, saves, logs and
translation cache. Use Controls > Re-pair controller to change controllers.
EOF
            cat <<'EOF'

Bot teammates: create a Network play or Arcade Link room with an available
seat, open Bot settings and select a fighter. Wait for the Bot to take its
seat before starting. Add Arcade Link Bots before the room starts. In
standard Network play a Bot can also join a started game in a cabinet nobody
has used. The Bot settings page lists the controls for orders and selection.
Human players and Bots share the room's four seats.
EOF
        fi
    fi
} > "$stage/README.txt"
case $platform in
windows-*)
    cp "$exe" "$stage/spikeout.exe"
    if [ -n "$ffmpeg_binary" ]; then
        cp "$ffmpeg_binary" "$stage/ffmpeg.exe"
        "$python_cmd" "$repo/tools/verify-windows-dependencies.py" "${WINDOWS_READOBJ:-llvm-readobj}" "$stage/ffmpeg.exe" --encoder
    fi
    "${WINDOWS_STRIP:-strip}" "$stage/spikeout.exe"
    "$python_cmd" "$repo/tools/verify-release-icons.py" windows "$stage/spikeout.exe"
    if [ "$local_multiplayer" = 1 ]; then
        cp "$repo/tools/launch-multiplayer.cmd" "$stage/Launch Multiplayer.cmd"
        "$python_cmd" "$repo/tools/verify-windows-dependencies.py" "${WINDOWS_READOBJ:-llvm-readobj}" "$stage/spikeout.exe"
        grep -aq "SPIKEOUT_VERSION=$version" "$stage/spikeout.exe"
        "$python_cmd" - "$stage" "$out/$name.zip" "$exe" "$out/$name-debug-symbols.zip" <<'PYZIP'
from pathlib import Path
import sys
from zipfile import ZIP_DEFLATED, ZipFile

stage, release, executable, symbols = map(Path, sys.argv[1:])
for destination, files in [(release, sorted(stage.iterdir())), (symbols, [executable])]:
    pending = destination.with_suffix(".tmp")
    try:
        with ZipFile(pending, "w", ZIP_DEFLATED) as archive:
            for path in files:
                archive.write(path, path.name)
        with ZipFile(pending) as archive:
            if damaged := archive.testzip():
                raise SystemExit(f"Damaged ZIP entry: {damaged}")
        pending.replace(destination)
    finally:
        pending.unlink(missing_ok=True)
PYZIP
    else
        (cd "$out" && 7z a -tzip -bso0 "$name-debug-symbols.zip" "$(cygpath -w "$exe")" >/dev/null)
        for f in LICENSE.txt THIRD-PARTY-NOTICES.txt README.txt; do sed -i 's/$/\r/' "$stage/$f"; done
        (cd "$stage" && 7z a -tzip -bso0 "$out/$name.zip" ./* >/dev/null)
    fi ;;
linux-*)
    cp "$exe" "$stage/spikeout"
    if [ -n "$ffmpeg_binary" ]; then
        install -m 755 "$ffmpeg_binary" "$stage/ffmpeg"
    fi
    (cd "$(dirname "$exe")" && tar -czf "$out/$name-debug-symbols.tar.gz" "$(basename "$exe")")
    strip "$stage/spikeout"
    chmod +x "$stage/spikeout"
    # Steam's artwork and the desktop entry use the same logo as the game.
    cp "$repo/assets/icon/diygamelab.png" "$stage/spikeout.png"
    "$python_cmd" "$repo/tools/verify-release-icons.py" linux "$stage/spikeout"
    # (and the menu entry, made on the player's machine: a desktop entry needs this folder's full path)
    cat > "$stage/add-to-menu.sh" <<'MENU'
#!/bin/sh
# Spikeout in your desktop's applications menu, with its icon, from this folder (run it again if you move the folder).
here=$(cd "$(dirname "$0")" && pwd)
dir="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
mkdir -p "$dir"
cat > "$dir/spikeout-recomp.desktop" <<ENTRY
[Desktop Entry]
Type=Application
Name=Spikeout: Final Edition
Comment=The arcade game, recompiled
Exec="$here/spikeout"
Path=$here
Icon=$here/spikeout.png
Terminal=false
Categories=Game;ActionGame;
ENTRY
chmod +x "$dir/spikeout-recomp.desktop"
command -v update-desktop-database >/dev/null && update-desktop-database "$dir" >/dev/null 2>&1
echo "Spikeout added to the applications menu ($dir/spikeout-recomp.desktop)."
MENU
    chmod +x "$stage/add-to-menu.sh"
    (cd "$out" && tar -czf "$name.tar.gz" --owner=0 --group=0 "$name") ;;
macos-*)
    app="$stage/$app_name.app/Contents"
    mkdir -p "$app/MacOS" "$app/Resources"
    cp "$exe" "$app/MacOS/spikeout"
    if [ -n "$ffmpeg_binary" ]; then
        install -m 755 "$ffmpeg_binary" "$app/MacOS/ffmpeg"
        case "$platform" in
            macos-arm64) expected_arch=arm64 ;;
            macos-x64) expected_arch=x86_64 ;;
        esac
        [ "$(/usr/bin/lipo -archs "$app/MacOS/spikeout")" = "$expected_arch" ]
        [ "$(/usr/bin/lipo -archs "$app/MacOS/ffmpeg")" = "$expected_arch" ]
        codesign --force --sign - "$app/MacOS/ffmpeg"
    fi
    mac_icon="$repo/assets/icon/diygamelab.icns"
    mac_icon_name="diygamelab-$(shasum -a 256 "$mac_icon" | cut -c1-12)"
    cp "$mac_icon" "$app/Resources/$mac_icon_name.icns"
    if [ "$local_multiplayer" = 1 ]; then
        install -m 755 "$repo/tools/launch-multiplayer.command" "$stage/Launch Multiplayer.command"
    fi
    cat > "$app/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>$app_name</string>
    <key>CFBundleDisplayName</key><string>$app_name</string>
    <key>CFBundleIdentifier</key><string>$bundle_id</string>
    <key>CFBundleExecutable</key><string>spikeout</string>
    <key>CFBundleIconFile</key><string>$mac_icon_name</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>$version</string>
    <key>CFBundleVersion</key><string>$version</string>
    <key>LSMinimumSystemVersion</key><string>$(/usr/bin/vtool -show-build "$exe" | awk '$1 == "minos" {print $2; exit}')</string>
    <key>NSMicrophoneUsageDescription</key><string>Spikeout uses your microphone for optional team voice and the microphone test.</string>
    <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
EOF
    dsymutil "$exe" -o "$out/spikeout.dSYM"
    (cd "$out" && ditto -c -k --keepParent spikeout.dSYM "$name-debug-symbols.zip" && rm -rf spikeout.dSYM)
    strip -x "$app/MacOS/spikeout"
    "$python_cmd" "$repo/tools/verify-release-icons.py" macos "$stage/$app_name.app"
    "$python_cmd" "$repo/tools/verify-macos-dependencies.py" "$stage/$app_name.app"
    codesign --force --sign - "$stage/$app_name.app"
    codesign --verify --deep --strict "$stage/$app_name.app"
    (cd "$out" && ditto -c -k --norsrc --noextattr --keepParent "$name" "$name.zip") ;;
esac
# Keep the complete staged folder beside the ZIP for inspection and copying.
ls -l "$out"
