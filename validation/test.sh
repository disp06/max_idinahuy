#!/bin/sh
# Run from the project root. Optional argument points to a local mirror
# with manifest.json, voice/ and books/. Installation uses a temporary folder.
set -eu
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
sed -n '/^#define BLOCK/,$p' src/voice.c >"$d/audio.inc"
cc -O2 -pthread -I"$d" validation/audio_host.c -o "$d/audio"
"$d/audio"
if [ "$#" -gt 0 ]; then
 sed -n '/^#define DATA_URL/,/^static int net_start(/{ /^static int net_start(/!p; }; /^static int download_once/,$p' src/sync.c >"$d/sync.inc"
 cc -O2 -I"$d" validation/sync_host.c -o "$d/sync"
 for item in voice books manifest.json; do ln -s "$(realpath "$1/$item")" "$d/$item"; done
 (cd "$d"; ./sync)
fi
