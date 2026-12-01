// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Opaque model owned by one loop; no concurrent or ISR access.
 * Lifecycle, timing and gameplay contracts: ../README.md. */
typedef struct app_game *app_game_handle_t;

typedef enum {
    APP_GAME_OK = 0,
    APP_GAME_INVALID_ARGUMENT,
    APP_GAME_NO_MEMORY,
} app_game_err_t;

typedef struct {
    uint16_t width;    /**< Viewport width in pixels, 1..65535. */
    uint16_t height;   /**< Viewport height in pixels, 1..65535. */
} app_game_config_t;

/* World geometry (pixels) and pool sizes; the view may use these directly. */
enum {
    APP_GAME_MAX_OBSTACLES = 6,
    APP_GAME_MAX_PARTICLES = 48,
    APP_GAME_ROVER_X = 64,        /**< Left edge of the rover sprite. */
    APP_GAME_SPRITE_SCALE = 4,    /**< Screen pixels per art pixel; hitboxes assume it. */
};

typedef enum {
    APP_GAME_PHASE_TITLE = 0,
    APP_GAME_PHASE_PLAYING,
    APP_GAME_PHASE_GAME_OVER,
} app_game_phase_t;

typedef enum {
    APP_GAME_OBSTACLE_NONE = 0,
    APP_GAME_OBSTACLE_ROCK,       /**< `count` small rocks side by side. */
    APP_GAME_OBSTACLE_BOULDER,    /**< `count` big boulders side by side. */
    APP_GAME_OBSTACLE_DRONE,      /**< Flying drone at `lane` height. */
} app_game_obstacle_kind_t;

typedef enum {
    APP_GAME_LANE_LOW = 0,        /**< Must jump. */
    APP_GAME_LANE_MID,            /**< Duck under or jump over. */
    APP_GAME_LANE_HIGH,           /**< Passes over a standing rover. */
} app_game_lane_t;

typedef struct {
    float x;           /**< Left edge of the sprite in pixels. */
    int16_t y;         /**< Top edge of the sprite in pixels. */
    uint8_t kind;      /**< app_game_obstacle_kind_t; NONE marks a free slot. */
    uint8_t count;     /**< Rocks/boulders in a group, 1..3; drones 1. */
    uint8_t lane;      /**< app_game_lane_t, drones only. */
} app_game_obstacle_t;

typedef struct {
    float x, y, vx, vy;
    uint8_t life;      /**< Remaining ticks; 0 means free. */
    uint8_t color;     /**< 0 dust, 1 debris, 2 spark; interpreted by the view. */
} app_game_particle_t;

/** Read-only world for rendering. Valid until the next mutating call. */
typedef struct {
    uint32_t tick;           /**< Update count; not milliseconds. */
    uint32_t phase_ticks;    /**< Ticks since the current phase began. */
    uint8_t phase;           /**< app_game_phase_t */
    bool paused;
    uint32_t score;          /**< Points (distance / 25 px). */
    uint32_t hi_score;       /**< Best score this session. */
    float distance;          /**< Pixels travelled this run; drives scrolling. */
    float speed;             /**< Pixels per tick. */
    int16_t ground_y;        /**< Ground line y in pixels. */
    float rover_alt;         /**< Rover height above ground in pixels, >= 0. */
    bool on_ground;
    bool ducking;
    bool crashed;
    uint8_t milestone_flash; /**< Ticks of score blink after each 100 points. */
    uint8_t night;           /**< 0 day .. 255 night; the view blends its palette. */
    app_game_obstacle_t obstacles[APP_GAME_MAX_OBSTACLES];
    app_game_particle_t particles[APP_GAME_MAX_PARTICLES];
} app_game_world_t;

typedef struct {
    uint32_t tick;       /**< Update count, wraps modulo 2^32; not milliseconds. */
    int32_t pointer_x;   /**< Pixels from left edge, 0..width-1. */
    int32_t pointer_y;   /**< Pixels from top edge, 0..height-1. */
    bool pointer_down;
    bool paused;
} app_game_snapshot_t;

/** Copy config and create a caller-owned model; arguments must be non-NULL.
 * Width/height must be positive; clears *out_handle on failure.
 * Returns APP_GAME_OK, APP_GAME_INVALID_ARGUMENT or APP_GAME_NO_MEMORY. */
app_game_err_t app_game_create(const app_game_config_t *config, app_game_handle_t *out_handle);

/** Free the model and clear the handle; borrowed copies become invalid.
 * NULL pointer/handle is a no-op. */
void app_game_destroy(app_game_handle_t *handle);

/** Return to the title screen; keep viewport and session high score. NULL is a no-op. */
void app_game_reset(app_game_handle_t handle);
/** Change pause state. NULL is a no-op. Pausing stops ticks, not input recording. */
void app_game_set_paused(app_game_handle_t handle, bool paused);
/** Set pointer coordinates in pixels (clamped to viewport) and button state.
 * A press edge is latched until the next update. NULL handle is a no-op. */
void app_game_set_pointer(app_game_handle_t handle, int32_t x, int32_t y, bool pressed);
/** Advance one fixed 30 Hz tick unless paused. NULL handle is a no-op. */
void app_game_update(app_game_handle_t handle);
/** Return a value snapshot on the owning loop; NULL returns all zeros. */
app_game_snapshot_t app_game_read(app_game_handle_t handle);
/** Borrow the world for rendering; NULL for a NULL handle. */
const app_game_world_t *app_game_world(app_game_handle_t handle);
/** Deterministic hash of the gameplay state, for replay checks. 0 for NULL. */
uint32_t app_game_state_hash(app_game_handle_t handle);

/** Hitbox of one obstacle in pixels, shrunk slightly for fairness. Returns false
 * for a free slot. Shared by the model and the behaviour test. */
bool app_game_obstacle_box(const app_game_obstacle_t *o, int16_t ground_y,
                           float *x0, float *y0, float *x1, float *y1);

#ifdef __cplusplus
}
#endif
