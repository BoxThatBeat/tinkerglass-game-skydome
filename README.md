# Sky Dome

A [tinkerglass](https://github.com/tinkerglass-org/tinkerglass) mod for the DJI Goggles 3: targets
fixed in the sky, scored by how fast you point at them.

A target is a direction (so many degrees right, so many above the horizon), infinitely far away.
Something that far away does not shift when you move, so attitude alone is enough to draw it in
the right place. No GPS, no position.

## What this version does

The attitude comes from one of two places (the "Aim with" setting):

- **Head tracker** (the default): the goggles' own, so it runs on the bench with no aircraft. You
  aim by turning your head.
- **Aircraft**: the heading, roll and pitch that a Betaflight OSD shows. You aim by pointing the
  aircraft's camera.

The game is the same for both:

- One target at a time, as an amber ring. The ring is as wide as the aim allows: when the centre
  mark is inside it, you are holding. A green arc fills while you hold.
- A target outside the picture shows as an arrow at the edge it lies towards.
- The count (`3/10`) sits beside the target. After the last one the round's time shows, with the
  best time below it when this one was slower. A new round starts five seconds later.
- Targets stay within 80° left and right. With the head tracker they lie between 15° below and
  40° above the horizon; with the aircraft, within 15° of where its camera looks in a hover.
- An aircraft's round is timed from its first target, so taking off is not on the clock.

The switch is at More → tinkerglass → Mods → Sky Dome. The settings are read when the game is
switched on.

## Aiming with the aircraft

In Betaflight's OSD tab, enable **Numerical heading**, **Roll angle** and **Pitch angle**, and the
accelerometer in the Configuration tab. Put the three in a corner outside the 4:3 picture, the
heading next to the other two, with no other number in the cell after any of them.

Settings to match your aircraft: the camera's tilt (**Camera angle**), the horizontal angle its
picture covers (**Camera field of view**; 94° is an estimate for the O4 Air Unit's 4:3 picture)
and whether the picture is 4:3 or 16:9.

How it works: the goggles' UI draws the OSD into its own picture, and nothing else in the goggles
has the OSD's characters. A small library of this mod inside the UI (`preload/`) reads the cells of
the three numbers from that picture about 25 times a second, only while the game is on, and hands
them to the game through a record in RAM (`src/att.h`). It hooks nothing and draws nothing. The
characters are told apart by coarse pictures of them (`osd/glyphs.h`) measured with the goggles'
standard OSD font; another font (the OSD fonts mod) needs its own.

Limits that follow from the OSD:

- Betaflight sends it about 12 times a second and the heading in whole degrees. The game carries
  the last turn rate on between frames; fast moves still lag a little.
- Without a magnetometer the heading starts at 0 at power-up and may drift. Each round takes its
  own zero, so only drift within a round matters.
- While a menu of the goggles covers the OSD there is no attitude, and nothing is drawn.

## Status

- Head tracker: **run on a Goggles 3** (firmware 01.00.1600, as a `tg dev push`); it looked and
  played as intended. Memory and the UI's load were not measured.
- Aircraft: **run on a Goggles 3 with a Meteor75 Pro (O4), moved by hand**: the reader found the
  OSD and the targets stayed in place as the aircraft turned and tilted. **Not yet flown.** Not
  measured: how much the library's reads cost the UI, and whether the field of view's default
  matches the picture away from the centre. Host tests cover the characters (four panel pictures,
  `osd_*.png`), the signs, the camera's tilt and the wide-angle projection.
- The overlay card has one writer: while Analog's reception HUD holds it, this waits.

If the game shows nothing with "Aircraft" chosen, `tg logs --mod=boxthatbeat_skydome` says which
element the reader does not find.

## Build and test

```sh
sh test/run.sh                 # host test; TG_SDK=<tinkerglass>/device/sdk if not next to this checkout
sh test/run.sh /tmp/shots      # also writes a few frames there as PPM pictures

# from a tinkerglass checkout, with the Android NDK:
pnpm tg dev check --dir=../tinkerglass-mod-skydome --target=g3
pnpm tg dev pack --dir=../tinkerglass-mod-skydome
```

## Layout

| File | What |
|---|---|
| `src/dome.c` | directions on the sphere to pixels |
| `src/game.c` | the round: targets, the hold, times |
| `src/draw.c` | ring, arrow, digits; which parts of the frame changed |
| `src/overlay.c` | the frame file and the overlay's lock |
| `src/drone.c`, `src/att.h` | the aircraft's attitude from the reader, carried on between OSD frames |
| `src/main.c` | the loop for either source and the menu's switch |
| `osd/` | the OSD's characters from pixels, and where the three elements are |
| `preload/reader.c` | the library in the goggles' UI that reads them |
| `osd_*.png` | panel pictures of an OSD, the test's input |

License: AGPL-3.0-or-later (the SDK headers it builds against are).
