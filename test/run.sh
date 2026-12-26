#!/bin/sh
# Host test (Linux, cc). TG_SDK: the SDK headers of a tinkerglass checkout (default: next to this one).
# An argument: a directory for PPM pictures of a few frames.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
sdk=${TG_SDK:-$here/../../tinkerglass/device/sdk}
[ -f "$sdk/tg_popup.h" ] || { echo "no SDK headers at $sdk (set TG_SDK)" >&2; exit 1; }
mkdir -p "$here/build"
flags="-std=gnu11 -O2 -Wall -Wextra -Werror -I$sdk -I$here/../src -I$here/../osd"
cc $flags -o "$here/build/test" "$here/test.c" "$here/../src/dome.c" "$here/../src/game.c" \
    "$here/../src/draw.c" "$here/../src/overlay.c" "$here/../src/drone.c" "$here/../osd/osd.c" -lm
# the program and the part in the goggles' UI: compiled only (they need the goggles to run)
cc $flags -fsyntax-only "$here"/../src/main.c
cc $flags -include "$sdk/tg_contract.h" -fsyntax-only "$here"/../preload/reader.c
# the panel pictures as raw BGRA, for the OSD's characters
if command -v magick >/dev/null 2>&1; then
    for f in "$here"/../osd_*.png; do
        [ -f "$f" ] || continue
        out="$here/build/$(basename "$f" .png).bgra"
        [ "$out" -nt "$f" ] || magick "$f" -depth 8 "bgra:$out"
    done
fi
SKY_OSD_PICTURES="$here/build" "$here/build/test" "$@"
