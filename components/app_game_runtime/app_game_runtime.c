// SPDX-License-Identifier: Apache-2.0
#include <stdio.h>
#include "include/app_game_runtime.h"
/* Engine Host accepts source lists, not component include paths. Reference only
 * the model's public header so these translation units work on both targets. */
#include "../app_game/include/app_game.h"
#include "private/game_config.h"
#include "private/game_view.h"
#include "raylib_lite_raylib.h"

typedef struct {
    app_game_handle_t game;
    int32_t active_track;   /* Pointer track driving the rover, or -1. */
} host_state_t;

static int initialize(void *value, const char *asset_root)
{
    (void)asset_root;
    host_state_t *state = value;
    const app_game_config_t config = {GAME_WIDTH, GAME_HEIGHT};
    if (app_game_create(&config, &state->game) != APP_GAME_OK) {
        return -1;
    }
    state->active_track = -1;
    InitWindow(GAME_WIDTH, GAME_HEIGHT, GAME_NAME);
    SetTargetFPS(GAME_TICK_HZ);
    return 0;
}

static void shutdown(void *value)
{
    host_state_t *state = value;
    app_game_destroy(&state->game);
}

static void input(void *value, const raylib_lite_game_input_v1_t *event)
{
    host_state_t *state = value;
    if (!event) {
        return;
    }
    if (event->type == RAYLIB_LITE_GAME_INPUT_POINTER) {
        /* Follow the first finger down; track ids differ between touch panels
         * and the browser preview, so do not assume track 0. */
        const int32_t track = (int32_t)event->track_id;
        if (state->active_track < 0 && event->pressed) {
            state->active_track = track;
        }
        if (track == state->active_track) {
            app_game_set_pointer(state->game, event->x, event->y, event->pressed);
            if (!event->pressed) {
                state->active_track = -1;
            }
        }
    } else if (event->type == RAYLIB_LITE_GAME_INPUT_CONTROL) {
        switch (event->code) {
        case RAYLIB_LITE_GAME_CONTROL_PAUSE: app_game_set_paused(state->game, true); break;
        case RAYLIB_LITE_GAME_CONTROL_RESUME: app_game_set_paused(state->game, false); break;
        case RAYLIB_LITE_GAME_CONTROL_RESET: app_game_reset(state->game); break;
        default: break;
        }
    } else if (event->type == RAYLIB_LITE_GAME_INPUT_ACTION && event->pressed) {
        if (event->code == GAME_ACTION_RESET) {
            app_game_reset(state->game);
        }
        if (event->code == GAME_ACTION_PAUSE) {
            app_game_set_paused(state->game, !app_game_read(state->game).paused);
        }
    }
}

static void update(void *value)
{
    app_game_update(((host_state_t *)value)->game);
}

static int render(void *value)
{
    if (!((host_state_t *)value)->game) {
        return -1;
    }
    BeginDrawing();
    if (!raylib_lite_raylib_frame_available()) {
        EndDrawing();
        return -1;
    }
    game_view_draw(app_game_world(((host_state_t *)value)->game));
    EndDrawing();
    return 0;
}

static uint32_t state_hash(const void *value)
{
    return app_game_state_hash(((const host_state_t *)value)->game);
}

static const char *phase_name(const app_game_world_t *world)
{
    if (world->paused) {
        return "paused";
    }
    switch (world->phase) {
    case APP_GAME_PHASE_PLAYING: return "playing";
    case APP_GAME_PHASE_GAME_OVER: return "game_over";
    default: return "title";
    }
}

static int state_json(const void *value, char *output, size_t capacity)
{
    if (!output || !capacity) {
        return -1;
    }
    app_game_handle_t game = ((const host_state_t *)value)->game;
    const app_game_snapshot_t input = app_game_read(game);
    const app_game_world_t *world = app_game_world(game);
    if (!world) {
        return -1;
    }
    int size = snprintf(output, capacity,
                        "{\"phase\":\"%s\",\"tick\":%lu,\"pointer_x\":%ld,\"pointer_y\":%ld,"
                        "\"pointer_down\":%s,\"score\":%lu,\"hi_score\":%lu,\"speed\":%.2f,"
                        "\"rover_alt\":%.1f,\"on_ground\":%s,\"ducking\":%s,\"night\":%u,"
                        "\"state_hash\":\"%08lx\"}",
                        phase_name(world), (unsigned long)world->tick,
                        (long)input.pointer_x, (long)input.pointer_y,
                        input.pointer_down ? "true" : "false",
                        (unsigned long)world->score, (unsigned long)world->hi_score,
                        (double)world->speed, (double)world->rover_alt,
                        world->on_ground ? "true" : "false", world->ducking ? "true" : "false",
                        (unsigned)world->night, (unsigned long)state_hash(value));
    return size < 0 || (size_t)size >= capacity ? -1 : size;
}

static const raylib_lite_game_module_v1_t s_module = {
    .descriptor = {
        RAYLIB_LITE_GAME_MODULE_ABI_V1, GAME_NAME, GAME_NAME,
        GAME_WIDTH, GAME_HEIGHT, GAME_TICK_HZ, 1
    },
    .state_size = sizeof(host_state_t),
    .initialize = initialize, .shutdown = shutdown, .input = input,
    .update = update, .render = render,
    .state_hash = state_hash, .state_json = state_json,
};

const raylib_lite_game_module_v1_t *app_game_runtime_module(void)
{
    return &s_module;
}
