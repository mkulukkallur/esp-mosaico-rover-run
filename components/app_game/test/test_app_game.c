// SPDX-License-Identifier: Apache-2.0
/* Host-only behaviour test for the Rover Run model (not built into firmware).
 * A bot plays several runs while invariants, phase flows and replay
 * determinism are checked. Build from the project directory:
 *   gcc -std=c11 -Wall -Wextra -Werror -O2 -o build-host/test_app_game \
 *       components/app_game/test/test_app_game.c components/app_game/app_game.c -lm
 */
#include <stdio.h>
#include <stdlib.h>
#include "../include/app_game.h"

static int s_failures;
static int s_kinds[4];   /* obstacle spawns seen by kind */

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            ++s_failures;                                                  \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                    \
            printf(__VA_ARGS__);                                           \
            printf("\n");                                                  \
        }                                                                  \
    } while (0)

enum { W = 480, H = 480, JUMP_Y = 200, DUCK_Y = 420 };

static app_game_handle_t make(void)
{
    app_game_handle_t g = NULL;
    const app_game_config_t cfg = {W, H};
    CHECK(app_game_create(&cfg, &g) == APP_GAME_OK && g, "create");
    return g;
}

static void tap(app_game_handle_t g, int y)
{
    app_game_set_pointer(g, 240, y, true);
    app_game_update(g);
    app_game_set_pointer(g, 240, y, false);
    app_game_update(g);
}

/* ---- bot ------------------------------------------------------------------ */

typedef struct {
    int hold;        /* ticks left to keep a jump finger down */
    bool ducking;
} bot_t;

/* Nearest obstacle whose hitbox is not yet fully behind the rover. */
static const app_game_obstacle_t *next_threat(const app_game_world_t *w, float *x0, float *y1)
{
    const app_game_obstacle_t *best = NULL;
    float best_x = 1e9f;
    for (int i = 0; i < APP_GAME_MAX_OBSTACLES; ++i) {
        float a, b, c, d;
        if (!app_game_obstacle_box(&w->obstacles[i], w->ground_y, &a, &b, &c, &d)) {
            continue;
        }
        if (c < APP_GAME_ROVER_X) {
            continue;
        }
        if (w->obstacles[i].kind == APP_GAME_OBSTACLE_DRONE &&
            w->obstacles[i].lane == APP_GAME_LANE_HIGH) {
            continue;  /* passes overhead */
        }
        if (a < best_x) {
            best_x = a;
            best = &w->obstacles[i];
            *x0 = a;
            *y1 = d;
        }
    }
    return best;
}

/* Returns the pointer state for this tick. */
static void bot_step(bot_t *bot, app_game_handle_t g)
{
    const app_game_world_t *w = app_game_world(g);
    float ox0 = 0, oy1 = 0;
    const app_game_obstacle_t *o = next_threat(w, &ox0, &oy1);
    const float front = APP_GAME_ROVER_X + 64.0f;
    const float dist = o ? ox0 - front : 1e9f;

    if (o && o->kind == APP_GAME_OBSTACLE_DRONE && o->lane == APP_GAME_LANE_MID &&
        dist < w->speed * 6.0f) {
        bot->hold = 0;
        bot->ducking = true;   /* duck (or fast-drop) until it has passed */
        app_game_set_pointer(g, 240, DUCK_Y, true);
        return;
    }
    if (bot->ducking) {
        bot->ducking = false;
        app_game_set_pointer(g, 240, DUCK_Y, false);
        return;
    }
    if (bot->hold > 0) {
        --bot->hold;
        app_game_set_pointer(g, 240, JUMP_Y, bot->hold > 0);
        return;
    }
    if (o && w->on_ground && dist <= w->speed * 4.0f) {
        /* Single small rocks only need a short hop; everything else a full jump. */
        const bool small = o->kind == APP_GAME_OBSTACLE_ROCK && o->count == 1;
        bot->hold = small ? 3 : 20;
        app_game_set_pointer(g, 240, JUMP_Y, true);
        return;
    }
    app_game_set_pointer(g, 240, JUMP_Y, false);
}

/* ---- invariants ---------------------------------------------------------- */

static void check_world(const app_game_world_t *w, uint32_t prev_score)
{
    CHECK(w->rover_alt >= 0.0f, "rover below ground: %f", (double)w->rover_alt);
    CHECK(!w->on_ground || w->rover_alt == 0.0f, "on ground but alt %f", (double)w->rover_alt);
    CHECK(!(w->ducking && !w->on_ground), "ducking in the air");
    CHECK(w->speed >= 8.5f && w->speed <= 15.51f, "speed %f", (double)w->speed);
    if (w->phase == APP_GAME_PHASE_PLAYING) {
        CHECK(w->score >= prev_score, "score went down %u -> %u", prev_score, w->score);
        CHECK(w->score == (uint32_t)(w->distance / 25.0f), "score/distance mismatch");
    }
    for (int i = 0; i < APP_GAME_MAX_OBSTACLES; ++i) {
        const app_game_obstacle_t *o = &w->obstacles[i];
        if (o->kind == APP_GAME_OBSTACLE_NONE) {
            continue;
        }
        CHECK(o->kind <= APP_GAME_OBSTACLE_DRONE, "bad kind");
        CHECK(o->count >= 1 && o->count <= 3, "bad count %u", o->count);
        CHECK(o->x < W + 16 && o->x > -200, "obstacle x %f", (double)o->x);
        CHECK(o->y > 200 && o->y < w->ground_y, "obstacle y %d", o->y);
    }
}

/* Plays one run with the bot until the crash or max_ticks; returns the score. */
static uint32_t play_run(app_game_handle_t g, int max_ticks, uint32_t *hash_out, int *ticks_out)
{
    bot_t bot = {0};
    const app_game_world_t *w = app_game_world(g);
    uint32_t prev = 0;
    int t = 0;
    int ducked = 0, jumped = 0, nights = 0;
    bool was_night = false;
    while (w->phase == APP_GAME_PHASE_PLAYING && t < max_ticks) {
        bot_step(&bot, g);
        const bool ground_before = w->on_ground;
        app_game_update(g);
        check_world(w, prev);
        prev = w->score;
        for (int i = 0; i < APP_GAME_MAX_OBSTACLES; ++i) {
            const app_game_obstacle_t *o = &w->obstacles[i];
            if (o->kind && o->x > W + 8 - w->speed - 0.01f) {
                s_kinds[o->kind]++;   /* spawned this tick */
            }
        }
        ducked += w->ducking;
        jumped += ground_before && !w->on_ground;
        if (w->night == 255 && !was_night) {
            ++nights;
        }
        was_night = w->night == 255;
        ++t;
    }
    app_game_set_pointer(g, 240, JUMP_Y, false);
    printf("  run: score %u, %d ticks, speed %.2f, jumps %d, duck ticks %d, nights %d, %s\n",
           w->score, t, (double)w->speed, jumped, ducked, nights,
           w->phase == APP_GAME_PHASE_GAME_OVER ? "crashed" : "survived");
    if (hash_out) {
        *hash_out = app_game_state_hash(g);
    }
    if (ticks_out) {
        *ticks_out = t;
    }
    return w->score;
}

/* ---- tests --------------------------------------------------------------- */

static void test_api_edges(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(NULL, &g) == APP_GAME_INVALID_ARGUMENT && !g, "null config");
    const app_game_config_t zero = {0, 480};
    CHECK(app_game_create(&zero, &g) == APP_GAME_INVALID_ARGUMENT, "zero width");
    app_game_update(NULL);
    app_game_reset(NULL);
    app_game_set_pointer(NULL, 1, 1, true);
    CHECK(app_game_world(NULL) == NULL, "world null");
    CHECK(app_game_state_hash(NULL) == 0, "hash null");
    app_game_destroy(NULL);
    app_game_destroy(&g);
}

static void test_title_and_start(void)
{
    app_game_handle_t g = make();
    const app_game_world_t *w = app_game_world(g);
    CHECK(w->ground_y == 360, "ground %d", w->ground_y);
    for (int i = 0; i < 90; ++i) {
        app_game_update(g);
    }
    CHECK(w->phase == APP_GAME_PHASE_TITLE, "title waits for input");
    tap(g, 100);
    CHECK(w->phase == APP_GAME_PHASE_PLAYING, "tap starts");
    CHECK(w->on_ground && w->score == 0, "fresh run");

    /* Pause freezes everything. */
    app_game_set_paused(g, true);
    const uint32_t h = app_game_state_hash(g);
    for (int i = 0; i < 30; ++i) {
        app_game_update(g);
    }
    CHECK(app_game_state_hash(g) == h, "paused state changed");
    app_game_set_paused(g, false);
    app_game_destroy(&g);
    CHECK(g == NULL, "destroy clears handle");
}

/* Fresh run: the first obstacle needs ~70 ticks to reach the rover, so each
 * physics check below finishes before anything can hit it. */
static void fresh_run(app_game_handle_t g)
{
    app_game_reset(g);
    tap(g, 100);
    CHECK(app_game_world(g)->phase == APP_GAME_PHASE_PLAYING, "fresh run");
}

static void test_jump_physics(void)
{
    app_game_handle_t g = make();
    const app_game_world_t *w = app_game_world(g);
    fresh_run(g);

    /* Tap: short hop. */
    app_game_set_pointer(g, 240, JUMP_Y, true);
    app_game_update(g);
    app_game_set_pointer(g, 240, JUMP_Y, false);
    float peak_tap = 0;
    int air_tap = 1;
    while (!w->on_ground && air_tap < 200) {
        app_game_update(g);
        peak_tap = w->rover_alt > peak_tap ? w->rover_alt : peak_tap;
        ++air_tap;
    }
    /* Hold: high jump. */
    fresh_run(g);
    app_game_set_pointer(g, 240, JUMP_Y, true);
    float peak_hold = 0;
    int air_hold = 0;
    do {
        app_game_update(g);
        peak_hold = w->rover_alt > peak_hold ? w->rover_alt : peak_hold;
        ++air_hold;
    } while (!w->on_ground && air_hold < 200);
    app_game_set_pointer(g, 240, JUMP_Y, false);
    printf("  tap hop: peak %.1f px, %d ticks; held jump: peak %.1f px, %d ticks\n",
           (double)peak_tap, air_tap, (double)peak_hold, air_hold);
    CHECK(peak_tap > 47 && peak_tap < 80, "tap peak %f", (double)peak_tap);
    CHECK(peak_hold > 127 && peak_hold < 153, "hold peak %f", (double)peak_hold);
    CHECK(peak_hold > peak_tap * 1.6f, "holding should jump clearly higher");

    /* Ducking on the ground, fast drop in the air. */
    fresh_run(g);
    app_game_set_pointer(g, 240, DUCK_Y, true);
    app_game_update(g);
    CHECK(w->ducking && w->on_ground, "duck zone ducks");
    app_game_update(g);
    CHECK(w->on_ground, "pressing the duck zone never jumps");
    app_game_set_pointer(g, 240, DUCK_Y, false);
    app_game_update(g);
    CHECK(!w->ducking, "release stands up");

    fresh_run(g);
    app_game_set_pointer(g, 240, JUMP_Y, true);
    for (int i = 0; i < 6; ++i) {
        app_game_update(g);
    }
    app_game_set_pointer(g, 240, JUMP_Y, false);
    app_game_set_pointer(g, 240, DUCK_Y, true);
    int fall = 0;
    while (!w->on_ground && fall < 100) {
        app_game_update(g);
        ++fall;
    }
    app_game_set_pointer(g, 240, DUCK_Y, false);
    printf("  fast drop landed after %d ticks\n", fall);
    CHECK(fall < 12, "fast drop too slow: %d", fall);

    /* Jump buffer: a tap 2 ticks before landing still jumps. */
    fresh_run(g);
    tap(g, JUMP_Y);
    for (int i = 0; i < 100 && w->rover_alt > 16.0f; ++i) {
        app_game_update(g);
    }
    tap(g, JUMP_Y);
    int guard = 0;
    while (!w->on_ground && guard++ < 10) {
        app_game_update(g);
    }
    app_game_update(g);
    app_game_update(g);
    CHECK(!w->on_ground && w->phase == APP_GAME_PHASE_PLAYING,
          "buffered tap should jump again on landing");
    app_game_destroy(&g);
}

static void test_bot_runs(void)
{
    app_game_handle_t g = make();
    const app_game_world_t *w = app_game_world(g);
    uint32_t best = 0, total = 0;
    for (int run = 0; run < 8; ++run) {
        for (int i = 0; i < 7 + run * 13; ++i) {
            app_game_update(g);  /* vary the start tick, and so the seed */
        }
        if (w->phase == APP_GAME_PHASE_GAME_OVER) {
            /* Taps during the lockout are ignored. */
            tap(g, 100);
            CHECK(w->phase_ticks > 18 || w->phase == APP_GAME_PHASE_GAME_OVER, "lockout");
            for (int i = 0; i < 20; ++i) {
                app_game_update(g);
            }
        }
        tap(g, 100);
        CHECK(w->phase == APP_GAME_PHASE_PLAYING, "start run %d", run);
        CHECK(w->score == 0 && w->speed < 8.7f, "run resets");
        play_run(g, 30 * 60 * 3, NULL, NULL);
        best = w->score > best ? w->score : best;
        total += w->score;
        CHECK(w->hi_score >= w->score, "hi score");
        CHECK(w->hi_score == best || w->phase == APP_GAME_PHASE_PLAYING, "hi score is best");
        if (w->phase == APP_GAME_PHASE_PLAYING) {
            app_game_reset(g);  /* survived 3 minutes: end the run */
        }
    }
    printf("  bot: best %u, mean %u; spawned rocks %d boulder %d drone %d\n",
           best, total / 8, s_kinds[1], s_kinds[2], s_kinds[3]);
    CHECK(total / 8 >= 1500, "bot mean score too low (%u): spacing may be unfair", total / 8);
    CHECK(s_kinds[1] && s_kinds[2] && s_kinds[3], "all obstacle kinds appear");

    /* Reset keeps the high score. */
    const uint32_t hi = w->hi_score;
    app_game_reset(g);
    CHECK(w->phase == APP_GAME_PHASE_TITLE && w->hi_score == hi && w->score == 0, "reset");
    app_game_destroy(&g);
}

static void test_idle_crashes(void)
{
    app_game_handle_t g = make();
    const app_game_world_t *w = app_game_world(g);
    tap(g, 100);
    int t = 0;
    while (w->phase == APP_GAME_PHASE_PLAYING && t < 30 * 20) {
        app_game_update(g);
        ++t;
    }
    printf("  idle rover crashed after %d ticks at score %u\n", t, w->score);
    CHECK(w->phase == APP_GAME_PHASE_GAME_OVER && w->crashed, "idle rover must crash");
    tap(g, 100);
    CHECK(w->phase == APP_GAME_PHASE_GAME_OVER, "tap during lockout ignored");
    for (int i = 0; i < 20; ++i) {
        app_game_update(g);
    }
    tap(g, 100);
    CHECK(w->phase == APP_GAME_PHASE_PLAYING && !w->crashed, "tap after lockout restarts");
    app_game_destroy(&g);
}

static void test_determinism(void)
{
    uint32_t hashes[2];
    int ticks[2];
    for (int k = 0; k < 2; ++k) {
        app_game_handle_t g = make();
        for (int i = 0; i < 41; ++i) {
            app_game_update(g);
        }
        tap(g, 100);
        play_run(g, 30 * 90, &hashes[k], &ticks[k]);
        app_game_destroy(&g);
    }
    CHECK(hashes[0] == hashes[1] && ticks[0] == ticks[1], "replay diverged");
}

int main(void)
{
    printf("api edges\n");
    test_api_edges();
    printf("title/start/pause\n");
    test_title_and_start();
    printf("jump physics\n");
    test_jump_physics();
    printf("collisions\n");
    test_idle_crashes();
    printf("bot runs\n");
    test_bot_runs();
    printf("determinism\n");
    test_determinism();
    printf(s_failures ? "%d FAILURES\n" : "ALL PASSED\n", s_failures);
    return s_failures ? 1 : 0;
}
