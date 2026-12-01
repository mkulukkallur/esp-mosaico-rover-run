# app_game

Owns the Rover Run rules: phases (title, playing, game over), rover physics
(variable-height jump, duck, fast drop), obstacle spawning and movement,
collisions, scoring, the session high score, the day/night level and effect
particles. It is pure C with no Engine, RTOS, display or other application
dependency. The private instance is defined only in `app_game.c`;
`include/app_game.h` exports an opaque handle, configuration, a value snapshot
and a borrowed read-only world for rendering.

```c
app_game_handle_t game = NULL;
const app_game_config_t config = {480, 480}; /* pixels */
if (app_game_create(&config, &game) == APP_GAME_OK) {
    app_game_set_pointer(game, 240, 150, true);   /* press: start / jump */
    app_game_update(game);                        /* one 30 Hz tick */
    const app_game_world_t *world = app_game_world(game);
    (void)world;                                  /* draw from this */
    app_game_destroy(&game);
}
```

## Contracts

- The creator owns the handle and serializes every call on one loop; no locks,
  waits or ISR use. Only create/destroy allocate (one small block).
- `app_game_world()` borrows instance memory; the pointer stays valid until
  destroy, but its contents change on every mutating call. Never write through it.
- Input: a press edge (pointer down after up) is latched until the next tick, so
  short taps are never lost. A press above the ground line (`ground_y`, 3/4 of
  the height) jumps, with a 4-tick buffer before landing. Holding the pointer
  above the ground while rising lowers gravity for a higher jump. Holding at or
  below the ground line ducks on the ground and drops fast in the air.
- `app_game_reset()` returns to the title screen and keeps the session high score.
  A game-over screen ignores taps for 18 ticks before a tap restarts.
- Pausing stops ticks (and therefore all motion); input is still recorded.
- Determinism: the RNG is per-instance xorshift32, seeded from the tick at which
  a run starts, so identical input sequences replay identically on Host and
  device. `app_game_state_hash()` covers phase, score, distance, speed, rover,
  spawner, RNG and every obstacle.
- Hitboxes: `app_game_obstacle_box()` gives the slightly shrunk obstacle box. The
  rover uses its mast and body boxes standing, or one low box ducking. Sizes
  assume the art in `game_view.c` at `APP_GAME_SPRITE_SCALE`.
- Units: positions are pixels, velocities pixels per tick, timers ticks.

## Testing

`test/test_app_game.c` is a Host-only behaviour test (not built into firmware).
It checks API edges, title/pause flows, jump heights (tap vs hold), ducking,
fast drop and the jump buffer. It checks that an idle rover crashes and that the
game-over lockout holds. A bot plays eight 3-minute runs (fairness of obstacle
spacing, all obstacle kinds, invariants, high score), and a replay checks
determinism.
