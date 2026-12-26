# Sky Dome

A [tinkerglass](https://github.com/tinkerglass-org/tinkerglass) mod for the DJI Goggles 3: targets
fixed in the sky, scored by how fast you point at them.

A target is a direction (so many degrees right, so many above the horizon), infinitely far away.
Something that far away does not shift when you move, so attitude alone is enough to draw it in
the right place. No GPS, no position.

## What this version does

It takes the attitude from the goggles' own head tracker, so it runs on the bench with no aircraft:
you aim by turning your head.

- One target at a time, as an amber ring. The ring is as wide as the aim allows: when the centre
  mark is inside it, you are holding. A green arc fills while you hold.
- A target outside the picture shows as an arrow at the edge it lies towards.
- The count (`3/10`) sits beside the target. After the last one the round's time shows, with the
  best time below it when this one was slower. A new round starts five seconds later.
- Targets stay within 80° left and right and between 15° below and 40° above the horizon.

The switch is at More → tinkerglass → Mods → Sky Dome. Settings: field of view, targets per round,
target size, hold time; they are read when the game is switched on.

## Status

**Not yet run on goggles.** Host-tested only (`test/run.sh`): the projection's signs, a round's
rules, and the frames as core.display reads them. The device build was not done either (no NDK on
the machine it was written on); `tg dev check --target=g3` accepts the manifest.

To check on hardware first:

- The card is the whole screen: 8 MB in `/tmp` for the frame file, 8 MB for the canvas, and
  core.display keeps a bitmap of the same size. Whether `/tmp` and the UI have that room is not
  measured.
- core.display copies one box around everything that changed in a frame. The drawing keeps all it
  changes near the target for that reason; the UI's load at 30 frames a second is not measured.
- The overlay card has one writer: while Analog's reception HUD holds it, this waits.
- The head tracker's roll sign in `dome_project` follows `tg_hub_imu_ypr`'s comment (right ear
  down is positive); wrong, and targets would tilt the wrong way with the head.

## Next

The aircraft's attitude in place of the head's. `play()` in `src/main.c` only sees a `dome_att`
after it reads a sample, so the source can change without touching the rest. Candidates: the
flight controller's pitch, roll and heading read from the OSD character grid (needs a hook in the
goggles' UI that does not exist yet), or CRSF attitude frames from an ExpressLRS TX Backpack over
Wi-Fi. A wide FPV lens also needs its own projection: `dome_project` is a plain pinhole.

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
| `src/main.c` | the head tracker loop and the menu's switch |

License: AGPL-3.0-or-later (the SDK headers it builds against are).
