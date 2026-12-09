#!/bin/sh
set -eu
folder=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
app="$folder/Spikeout Local Multiplayer.app"
if [ ! -d "$app" ]; then
    printf '%s\n' 'Keep this launcher beside Spikeout Local Multiplayer.app.' >&2
    exit 1
fi
exec /usr/bin/open -n "$app" --args --instance auto
