# Rover Run

An original endless runner for ESP-Mosaico built on Raylib Lite Engine. A little
desert rover races across the dunes; jump the rocks and boulders, duck under
patrol drones, and see how far you get. The pace keeps rising, and the desert
drifts from day into a starry night and back.

## How to play

- **Tap** the title screen to start.
- **Tap** anywhere above the ground to jump; **hold** for a higher jump.
- **Touch the ground strip** (bottom quarter of the screen) to duck. In the air,
  it drops the rover fast.
- One hit ends the run. Tap to retry once the game-over screen settles.

| Obstacle | How to pass |
| --- | --- |
| Rock (1-3 in a row) | Short hop for one, a held jump for a row |
| Boulder (1-2) | Held jump |
| Low drone | Jump |
| Mid drone | Duck (or jump) |
| High drone | Keep running underneath; don't jump into it |

Score is distance (about 10 points per second at the start); the score blinks
every 100 points. Drones appear from 250 points. Night falls from 800 to 1,200
points, and then every 1,200 points after that.

All art is procedural pixel art drawn in C with the engine's accelerated
rectangle, circle and text primitives. There are no image or audio assets.

## Develop

From the workspace root:

```sh
python mosaico.py game sim --project projects/rover_run
python mosaico.py game sim --project projects/rover_run --headless --frames 120
python mosaico.py game build --project projects/rover_run
python mosaico.py iris system-update --project projects/rover_run
```

The Host simulator needs a C compiler (`gcc`/`clang` on `PATH`) and Pillow.
Run the model behaviour test (bot player, physics, invariants, determinism) from
this directory:

```sh
gcc -std=c11 -Wall -Wextra -Werror -O2 -o build-host/test_app_game \
    components/app_game/test/test_app_game.c components/app_game/app_game.c -lm
build-host/test_app_game
```

Run `python mosaico.py recover` before first installation on a blank or
unverified device. New applications, changed layouts or external resources use
`iris system-update`. USB High-Speed remains owned by Iris.

## Layout

- `components/app_game`: pure C gameplay model (rover physics, obstacles,
  spawning, scoring, day/night). No graphics or hardware dependency; see its
  README for contracts.
- `components/app_game/test`: Host-only behaviour test, not part of firmware.
- `components/app_game_runtime`: Engine lifecycle/input adapter, state JSON and
  `game_view.c` renderer (sprites, parallax desert, HUD, screens).
- `components/app_game_runtime/private/game_config.h`: identity, viewport, tick rate.
- `main/game_entry.c`: selects the adapter for the Engine module ABI.
- `game.sim.json`: the sources shared by the Host simulator and firmware.

Dependencies flow `main -> app_game_runtime -> app_game`. The display has ~60 px
rounded corners, so the HUD is centred at the top.

Host state JSON exposes `phase` (`title`/`playing`/`game_over`/`paused`), `tick`,
pointer fields, `score`, `hi_score`, `speed`, `rover_alt`, `on_ground`, `ducking`,
`night` and `state_hash` for replay automation.

## Store release

`mosaico-ideas.json` describes the Mosaico Ideas listing (category Games).
`tools/gen_store.py` regenerates `store/icon.png`, `preview.png` and the
prebuilt bilingual device presentations in `store/device/`. To release, build the
bundle, then package and validate:

```sh
python mosaico.py project package --project projects/rover_run --output dist/rover_run-X.Y.Z.zip
python mosaico.py project validate dist/rover_run-X.Y.Z.zip --json
```

Bump the version in both `CMakeLists.txt` (`project(... VERSION ...)`) and
`CONFIG_APP_PROJECT_VER` in `sdkconfig.defaults`, and add a `CHANGELOG.md` entry.

## License

Copyright 2026 Madhavan Kulukkallur. Licensed under the [Apache License 2.0](LICENSE).
The store presentation text is rendered from Noto Sans SC glyph subsets
(SIL Open Font License 1.1, see `store/OFL-NotoSansSC.txt`).
