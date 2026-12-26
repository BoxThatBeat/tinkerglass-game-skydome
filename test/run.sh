#!/bin/sh
# Host test (Linux, cc). TG_SDK: the SDK headers of a tinkerglass checkout (default: next to this one).
# An argument: a directory for PPM pictures of a few frames.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
sdk=${TG_SDK:-$here/../../tinkerglass/device/sdk}
[ -f "$sdk/tg_popup.h" ] || { echo "no SDK headers at $sdk (set TG_SDK)" >&2; exit 1; }
mkdir -p "$here/build"
flags="-std=gnu11 -O2 -Wall -Wextra -Werror -I$sdk -I$here/../src"
cc $flags -o "$here/build/test" "$here/test.c" "$here/../src/dome.c" "$here/../src/game.c" \
    "$here/../src/draw.c" "$here/../src/overlay.c" -lm
# the program itself: compiled only (it needs the goggles' hub to run)
cc $flags -fsyntax-only "$here"/../src/main.c
"$here/build/test" "$@"
