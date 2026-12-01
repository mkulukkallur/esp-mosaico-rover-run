// SPDX-License-Identifier: Apache-2.0
/* Rover Run gameplay model: an endless desert runner. Pure C, no Engine,
 * RTOS or display dependency. Units are pixels and 30 Hz ticks. */
#include <stdlib.h>
#include <string.h>
#include "include/app_game.h"

/* ---- tuning ------------------------------------------------------------- */

#define SPEED_START 8.6f        /* px/tick */
#define SPEED_MAX 15.5f
#define SPEED_ACCEL 0.0026f     /* px/tick per tick */
#define JUMP_VELOCITY 15.3f     /* px/tick upward at take-off */
#define GRAVITY_HOLD 0.83f      /* rising while the finger stays down: higher jump */
#define GRAVITY_NORMAL 1.93f
#define GRAVITY_FAST 4.3f       /* touching the duck zone in the air: fast drop */
#define PX_PER_POINT 25.0f

enum {
    JUMP_BUFFER_TICKS = 4,      /* a tap just before landing still jumps */
    GAME_OVER_LOCK_TICKS = 18,  /* ignore taps right after a crash */
    MILESTONE_TICKS = 30,
    NIGHT_PERIOD = 1200,        /* points per day/night cycle ... */
    NIGHT_START = 800,          /* ... night covers the last 400 of them */
    NIGHT_FADE = 6,             /* night level change per tick */
    DRONES_FROM_SCORE = 250,
};

/* Art sizes in art pixels (see game_view.c); multiplied by APP_GAME_SPRITE_SCALE. */
enum { ROCK_W = 8, ROCK_H = 9, BOULDER_W = 12, BOULDER_H = 14, DRONE_W = 14, DRONE_H = 8 };
enum { ROVER_W = 16, ROVER_H = 14, ROVER_DUCK_W = 18, ROVER_DUCK_H = 8 };

#define S APP_GAME_SPRITE_SCALE

struct app_game {
    app_game_config_t config;
    app_game_world_t world;
    int32_t pointer_x, pointer_y;
    bool pointer_down;
    bool press_latched;          /* press edge since the last tick */
    int32_t press_y;             /* where that press landed */
    float rover_vy;              /* px/tick, positive is down */
    uint8_t jump_buffer;
    float next_spawn;            /* px of travel until the next obstacle */
    uint32_t rng;
};

/* ---- helpers ------------------------------------------------------------ */

static uint32_t rng_next(struct app_game *g)
{
    uint32_t x = g->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return x;
}

static int rng_range(struct app_game *g, int lo, int hi) /* inclusive */
{
    return lo + (int)(rng_next(g) % (uint32_t)(hi - lo + 1));
}

static float rng_float(struct app_game *g, float lo, float hi)
{
    return lo + (hi - lo) * (float)(rng_next(g) & 0xFFFF) / 65535.0f;
}

static int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int32_t duck_zone_y(const struct app_game *g)
{
    return g->world.ground_y;   /* touching the ground strip ducks */
}

static void spawn_particle(struct app_game *g, float x, float y, float vx, float vy,
                           uint8_t life, uint8_t color)
{
    for (int i = 0; i < APP_GAME_MAX_PARTICLES; ++i) {
        app_game_particle_t *p = &g->world.particles[i];
        if (p->life == 0) {
            *p = (app_game_particle_t){x, y, vx, vy, life, color};
            return;
        }
    }
}

static void dust_burst(struct app_game *g, int n)
{
    app_game_world_t *w = &g->world;
    for (int i = 0; i < n; ++i) {
        spawn_particle(g, APP_GAME_ROVER_X + rng_float(g, 6.0f, 58.0f), (float)w->ground_y - 2.0f,
                       -w->speed * rng_float(g, 0.2f, 0.6f), -rng_float(g, 0.4f, 1.8f),
                       (uint8_t)rng_range(g, 10, 18), 0);
    }
}

bool app_game_obstacle_box(const app_game_obstacle_t *o, int16_t ground_y,
                           float *x0, float *y0, float *x1, float *y1)
{
    if (!o || o->kind == APP_GAME_OBSTACLE_NONE) {
        return false;
    }
    switch (o->kind) {
    case APP_GAME_OBSTACLE_ROCK:
        *x0 = o->x + 3; *x1 = o->x + o->count * ROCK_W * S - 3;
        *y0 = o->y + 4; *y1 = ground_y;
        break;
    case APP_GAME_OBSTACLE_BOULDER:
        *x0 = o->x + 3; *x1 = o->x + o->count * BOULDER_W * S - 3;
        *y0 = o->y + 4; *y1 = ground_y;
        break;
    default: /* drone: body rows 2..7, rotors are harmless */
        *x0 = o->x + 3; *x1 = o->x + DRONE_W * S - 3;
        *y0 = o->y + 2 * S; *y1 = o->y + DRONE_H * S;
        break;
    }
    (void)ground_y;
    return true;
}

static float obstacle_width(const app_game_obstacle_t *o)
{
    switch (o->kind) {
    case APP_GAME_OBSTACLE_ROCK: return (float)(o->count * ROCK_W * S);
    case APP_GAME_OBSTACLE_BOULDER: return (float)(o->count * BOULDER_W * S);
    default: return (float)(DRONE_W * S);
    }
}

static bool overlaps(float ax0, float ay0, float ax1, float ay1,
                     float bx0, float by0, float bx1, float by1)
{
    return ax0 < bx1 && bx0 < ax1 && ay0 < by1 && by0 < ay1;
}

static bool rover_hits(const app_game_world_t *w, const app_game_obstacle_t *o)
{
    float ox0, oy0, ox1, oy1;
    if (!app_game_obstacle_box(o, w->ground_y, &ox0, &oy0, &ox1, &oy1)) {
        return false;
    }
    const float x = APP_GAME_ROVER_X;
    const float b = (float)w->ground_y - w->rover_alt; /* rover bottom */
    if (w->ducking) {
        return overlaps(x + 2, b - (ROVER_DUCK_H * S - 3), x + ROVER_DUCK_W * S - 2, b - 1,
                        ox0, oy0, ox1, oy1);
    }
    /* Standing: camera mast (cols 8..11, rows 0..5) plus body and wheels. */
    return overlaps(x + 8 * S, b - (ROVER_H * S - 2), x + 12 * S, b - 8 * S, ox0, oy0, ox1, oy1) ||
           overlaps(x + 2, b - 8 * S, x + ROVER_W * S - 2, b - 1, ox0, oy0, ox1, oy1);
}

/* ---- phases ------------------------------------------------------------- */

static void clear_run(struct app_game *g)
{
    app_game_world_t *w = &g->world;
    w->score = 0;
    w->distance = 0.0f;
    w->speed = SPEED_START;
    w->rover_alt = 0.0f;
    w->on_ground = true;
    w->ducking = false;
    w->crashed = false;
    w->milestone_flash = 0;
    w->night = 0;
    memset(w->obstacles, 0, sizeof(w->obstacles));
    memset(w->particles, 0, sizeof(w->particles));
    g->rover_vy = 0.0f;
    g->jump_buffer = 0;
}

static void enter_phase(struct app_game *g, app_game_phase_t phase)
{
    g->world.phase = (uint8_t)phase;
    g->world.phase_ticks = 0;
}

static void start_run(struct app_game *g)
{
    clear_run(g);
    g->rng = (g->world.tick * 2654435761u) ^ 0x9E3779B9u;
    if (g->rng == 0) {
        g->rng = 1;
    }
    g->next_spawn = (float)g->config.width * 0.6f;  /* a short calm start */
    enter_phase(g, APP_GAME_PHASE_PLAYING);
}

static void crash(struct app_game *g)
{
    app_game_world_t *w = &g->world;
    w->crashed = true;
    w->ducking = false;
    if (w->score > w->hi_score) {
        w->hi_score = w->score;
    }
    const float cx = APP_GAME_ROVER_X + 32.0f;
    const float cy = (float)w->ground_y - w->rover_alt - 28.0f;
    for (int i = 0; i < 16; ++i) {
        spawn_particle(g, cx, cy, rng_float(g, -4.0f, 4.5f), rng_float(g, -8.0f, -1.5f),
                       (uint8_t)rng_range(g, 18, 34), (uint8_t)(i < 10 ? 1 : 2));
    }
    enter_phase(g, APP_GAME_PHASE_GAME_OVER);
}

/* ---- obstacles ---------------------------------------------------------- */

static void spawn_obstacle(struct app_game *g)
{
    app_game_world_t *w = &g->world;
    app_game_obstacle_t *slot = NULL;
    for (int i = 0; i < APP_GAME_MAX_OBSTACLES; ++i) {
        if (w->obstacles[i].kind == APP_GAME_OBSTACLE_NONE) {
            slot = &w->obstacles[i];
            break;
        }
    }
    if (!slot) {
        g->next_spawn = 40.0f;
        return;
    }
    app_game_obstacle_t o = {.x = (float)g->config.width + 8.0f, .count = 1};
    const int roll = rng_range(g, 0, 99);
    if (w->score >= DRONES_FROM_SCORE && roll < 25) {
        o.kind = APP_GAME_OBSTACLE_DRONE;
        o.lane = (uint8_t)rng_range(g, APP_GAME_LANE_LOW, APP_GAME_LANE_HIGH);
        static const int16_t k_bottom_above_ground[3] = {8, 40, 75};
        o.y = (int16_t)(w->ground_y - k_bottom_above_ground[o.lane] - DRONE_H * S);
    } else if (roll < 65) {
        o.kind = APP_GAME_OBSTACLE_ROCK;
        const int max_count = w->speed < 10.0f ? 2 : 3;
        o.count = (uint8_t)rng_range(g, 1, max_count);
        o.y = (int16_t)(w->ground_y - ROCK_H * S);
    } else {
        o.kind = APP_GAME_OBSTACLE_BOULDER;
        o.count = (uint8_t)(w->speed >= 12.5f ? rng_range(g, 1, 2) : 1);
        o.y = (int16_t)(w->ground_y - BOULDER_H * S);
    }
    *slot = o;
    /* The gap scales with speed so a full jump always fits between obstacles. */
    g->next_spawn = obstacle_width(&o) + w->speed * (float)rng_range(g, 26, 48) + 107.0f;
}

static void update_obstacles(struct app_game *g)
{
    app_game_world_t *w = &g->world;
    for (int i = 0; i < APP_GAME_MAX_OBSTACLES; ++i) {
        app_game_obstacle_t *o = &w->obstacles[i];
        if (o->kind == APP_GAME_OBSTACLE_NONE) {
            continue;
        }
        o->x -= w->speed;
        if (o->x + obstacle_width(o) < -8.0f) {
            *o = (app_game_obstacle_t){0};
        }
    }
    g->next_spawn -= w->speed;
    if (g->next_spawn <= 0.0f) {
        spawn_obstacle(g);
    }
}

/* ---- rover -------------------------------------------------------------- */

static void update_rover(struct app_game *g)
{
    app_game_world_t *w = &g->world;
    const bool in_duck_zone = g->pointer_down && g->pointer_y >= duck_zone_y(g);
    if (g->press_latched && g->press_y < duck_zone_y(g)) {
        g->jump_buffer = JUMP_BUFFER_TICKS;
    } else if (g->jump_buffer) {
        --g->jump_buffer;
    }

    if (w->on_ground) {
        w->ducking = in_duck_zone;
        if (g->jump_buffer && !w->ducking) {
            g->jump_buffer = 0;
            g->rover_vy = -JUMP_VELOCITY;
            w->on_ground = false;
            dust_burst(g, 4);
        } else if ((w->tick & 3) == 0) {
            spawn_particle(g, APP_GAME_ROVER_X + 4.0f, (float)w->ground_y - 3.0f,
                           -w->speed * 0.35f, -rng_float(g, 0.2f, 0.9f), 10, 0);
        }
    }
    if (!w->on_ground) {
        w->ducking = false;
        const bool holding = g->pointer_down && !in_duck_zone;
        float gravity = GRAVITY_NORMAL;
        if (in_duck_zone) {
            gravity = GRAVITY_FAST;
        } else if (holding && g->rover_vy < 0.0f) {
            gravity = GRAVITY_HOLD;
        }
        g->rover_vy += gravity;
        w->rover_alt -= g->rover_vy;
        if (w->rover_alt <= 0.0f) {
            w->rover_alt = 0.0f;
            g->rover_vy = 0.0f;
            w->on_ground = true;
            dust_burst(g, 6);
        }
    }
}

static void update_particles(struct app_game *g)
{
    for (int i = 0; i < APP_GAME_MAX_PARTICLES; ++i) {
        app_game_particle_t *p = &g->world.particles[i];
        if (p->life == 0) {
            continue;
        }
        p->x += p->vx;
        p->y += p->vy;
        if (p->color != 0) {
            p->vy += 0.47f;            /* debris and sparks fall */
            if (p->y > g->world.ground_y && p->vy > 0.0f) {
                p->y = g->world.ground_y;
                p->vy *= -0.4f;
                p->vx *= 0.6f;
            }
        }
        --p->life;
    }
}

static void update_playing(struct app_game *g)
{
    app_game_world_t *w = &g->world;
    update_rover(g);
    w->speed += SPEED_ACCEL;
    if (w->speed > SPEED_MAX) {
        w->speed = SPEED_MAX;
    }
    w->distance += w->speed;
    const uint32_t score = (uint32_t)(w->distance / PX_PER_POINT);
    if (score / 100 > w->score / 100) {
        w->milestone_flash = MILESTONE_TICKS;
    }
    w->score = score;
    if (score > w->hi_score) {
        w->hi_score = score;
    }
    update_obstacles(g);
    for (int i = 0; i < APP_GAME_MAX_OBSTACLES; ++i) {
        if (rover_hits(w, &w->obstacles[i])) {
            crash(g);
            return;
        }
    }
}

static void update_night(app_game_world_t *w)
{
    const bool night = (w->score % NIGHT_PERIOD) >= NIGHT_START;
    if (night && w->night < 255) {
        w->night = (uint8_t)(w->night > 255 - NIGHT_FADE ? 255 : w->night + NIGHT_FADE);
    } else if (!night && w->night > 0) {
        w->night = (uint8_t)(w->night < NIGHT_FADE ? 0 : w->night - NIGHT_FADE);
    }
}

/* ---- public API ----------------------------------------------------------- */

app_game_err_t app_game_create(const app_game_config_t *config, app_game_handle_t *out_handle)
{
    if (!out_handle) {
        return APP_GAME_INVALID_ARGUMENT;
    }
    *out_handle = NULL;
    if (!config || config->width == 0 || config->height == 0) {
        return APP_GAME_INVALID_ARGUMENT;
    }
    struct app_game *g = calloc(1, sizeof(*g));
    if (!g) {
        return APP_GAME_NO_MEMORY;
    }
    g->config = *config;
    g->world.ground_y = (int16_t)(config->height * 3 / 4);
    clear_run(g);
    g->rng = 1;
    *out_handle = g;
    return APP_GAME_OK;
}

void app_game_destroy(app_game_handle_t *handle)
{
    if (handle && *handle) {
        free(*handle);
        *handle = NULL;
    }
}

void app_game_reset(app_game_handle_t g)
{
    if (!g) {
        return;
    }
    clear_run(g);
    g->world.paused = false;
    g->press_latched = false;
    enter_phase(g, APP_GAME_PHASE_TITLE);
}

void app_game_set_paused(app_game_handle_t g, bool paused)
{
    if (g) {
        g->world.paused = paused;
    }
}

void app_game_set_pointer(app_game_handle_t g, int32_t x, int32_t y, bool pressed)
{
    if (!g) {
        return;
    }
    g->pointer_x = clamp_i32(x, 0, g->config.width - 1);
    g->pointer_y = clamp_i32(y, 0, g->config.height - 1);
    if (pressed && !g->pointer_down) {
        g->press_latched = true;
        g->press_y = g->pointer_y;
    }
    g->pointer_down = pressed;
}

void app_game_update(app_game_handle_t g)
{
    if (!g || g->world.paused) {
        return;
    }
    app_game_world_t *w = &g->world;
    ++w->tick;
    ++w->phase_ticks;
    switch (w->phase) {
    case APP_GAME_PHASE_TITLE:
        if (g->press_latched) {
            start_run(g);
        }
        break;
    case APP_GAME_PHASE_PLAYING:
        update_playing(g);
        break;
    default:
        if (g->press_latched && w->phase_ticks > GAME_OVER_LOCK_TICKS) {
            start_run(g);
        }
        break;
    }
    if (w->milestone_flash) {
        --w->milestone_flash;
    }
    update_night(w);
    update_particles(g);
    g->press_latched = false;
}

app_game_snapshot_t app_game_read(app_game_handle_t g)
{
    if (!g) {
        return (app_game_snapshot_t){0};
    }
    return (app_game_snapshot_t){g->world.tick, g->pointer_x, g->pointer_y,
                                 g->pointer_down, g->world.paused};
}

const app_game_world_t *app_game_world(app_game_handle_t g)
{
    return g ? &g->world : NULL;
}

static uint32_t fnv(uint32_t h, const void *data, size_t n)
{
    const uint8_t *p = data;
    for (size_t i = 0; i < n; ++i) {
        h = (h ^ p[i]) * 16777619u;
    }
    return h;
}

uint32_t app_game_state_hash(app_game_handle_t g)
{
    if (!g) {
        return 0;
    }
    const app_game_world_t *w = &g->world;
    uint32_t h = 2166136261u;
    h = fnv(h, &w->phase, sizeof(w->phase));
    h = fnv(h, &w->score, sizeof(w->score));
    h = fnv(h, &w->distance, sizeof(w->distance));
    h = fnv(h, &w->speed, sizeof(w->speed));
    h = fnv(h, &w->rover_alt, sizeof(w->rover_alt));
    h = fnv(h, &g->rover_vy, sizeof(g->rover_vy));
    const uint8_t flags = (uint8_t)(w->on_ground | (w->ducking << 1) | (w->crashed << 2));
    h = fnv(h, &flags, 1);
    h = fnv(h, &g->next_spawn, sizeof(g->next_spawn));
    h = fnv(h, &g->rng, sizeof(g->rng));
    for (int i = 0; i < APP_GAME_MAX_OBSTACLES; ++i) {
        const app_game_obstacle_t *o = &w->obstacles[i];
        h = fnv(h, &o->x, sizeof(o->x));
        h = fnv(h, &o->y, sizeof(o->y));
        h = fnv(h, &o->kind, 1);
        h = fnv(h, &o->count, 1);
        h = fnv(h, &o->lane, 1);
    }
    return h;
}
