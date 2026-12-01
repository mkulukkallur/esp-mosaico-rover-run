// SPDX-License-Identifier: Apache-2.0
/* Rover Run renderer. Procedural pixel art drawn as merged horizontal runs with
 * the engine's accelerated rectangle, circle and text calls; no assets. The
 * palette blends between day and night from world->night. */
#include <stdio.h>
#include "private/game_view.h"
#include "raylib_lite_raylib.h"

enum { S = APP_GAME_SPRITE_SCALE, HUD_TEXT = 20, BIG_TEXT = 44, MID_TEXT = 24 };

typedef struct {
    int w, h;
    const char *rows[14];   /* '.' transparent, 'a'..'d' palette index 0..3. */
} sprite_t;

/* ---- sprites (original designs) --------------------------------------- */

/* Rover: camera mast with lens (d), antenna, solar-panel stripe (b), 3 wheels. */
static const sprite_t k_rover[2] = {
    {16, 14, {"........aaaa....", "........adda....", "........aaaa....", ".........aa.....",
              ".b.......aa.....", ".b.......aa.....", "aaaaaaaaaaaaaaa.", "abbbbbbbbbbbbba.",
              "aaaaaaaaaaaaaaaa", ".aaaaaaaaaaaaaa.", "..a....a....a...", ".aaaa.aaaa.aaaa.",
              ".acaa.acaa.acaa.", ".aaaa.aaaa.aaaa."}},
    {16, 14, {"........aaaa....", "........adda....", "........aaaa....", ".........aa.....",
              ".b.......aa.....", ".b.......aa.....", "aaaaaaaaaaaaaaa.", "abbbbbbbbbbbbba.",
              "aaaaaaaaaaaaaaaa", ".aaaaaaaaaaaaaa.", "..a....a....a...", ".aaaa.aaaa.aaaa.",
              ".aaca.aaca.aaca.", ".aaaa.aaaa.aaaa."}},
};

/* Ducking rover: mast folded forward, camera at the nose. */
static const sprite_t k_rover_duck[2] = {
    {18, 8, {"..............aaaa", "aaaaaaaaaaaaaaadda", "abbbbbbbbbbbbbaaaa", "aaaaaaaaaaaaaaaaa.",
             "..a....a....a.....", ".aaaa.aaaa.aaaa...", ".acaa.acaa.acaa...", ".aaaa.aaaa.aaaa..."}},
    {18, 8, {"..............aaaa", "aaaaaaaaaaaaaaadda", "abbbbbbbbbbbbbaaaa", "aaaaaaaaaaaaaaaaa.",
             "..a....a....a.....", ".aaaa.aaaa.aaaa...", ".aaca.aaca.aaca...", ".aaaa.aaaa.aaaa..."}},
};

static const sprite_t k_rock = {8, 9, {"...aa...", "..aaaa..", "..abaaa.", ".aabaaa.", ".abaaaaa",
                                       "aabaaaca", "aaaaacaa", "aaaaaaaa", "aaaaaaaa"}};

static const sprite_t k_boulder = {12, 14, {
    "....aaaa....", "...aaaaaa...", "..aabaaaaa..", "..abbaaaaa..", ".aabaaaaaaa.",
    ".abaaaacaaa.", ".abaaaacaaaa", "aabaaaaaaaaa", "abaaaaaaacaa", "abaaaaaaacaa",
    "aaaaaaaaaaaa", "aaaacaaaaaaa", "aaaaaaaaaaaa", "aaaaaaaaaaaa"}};

static const sprite_t k_drone[2] = {
    {14, 8, {"aaaa......aaaa", "..a........a..", "..aaaaaaaaaa..", ".aabbbbbbbbaa.",
             ".aabdbbbbdbaa.", "..aaaaaaaaaa..", "....a....a....", "...aa....aa..."}},
    {14, 8, {".aa........aa.", "..a........a..", "..aaaaaaaaaa..", ".aabbbbbbbbaa.",
             ".aabdbbbbdbaa.", "..aaaaaaaaaa..", "....a....a....", "...aa....aa..."}},
};

/* ---- palette ------------------------------------------------------------ */

typedef struct {
    Color sky, soil, ink, far, near, rock, rock_hi, rock_dark, cloud, text_dim;
} palette_t;

static const palette_t k_day = {
    {247, 238, 218, 255}, {238, 222, 192, 255}, {88, 64, 46, 255}, {228, 205, 170, 255},
    {214, 184, 144, 255}, {160, 116, 82, 255}, {205, 160, 118, 255}, {96, 66, 44, 255},
    {255, 252, 244, 255}, {150, 120, 95, 255},
};
static const palette_t k_night = {
    {16, 20, 40, 255}, {26, 28, 50, 255}, {232, 222, 200, 255}, {36, 40, 68, 255},
    {50, 52, 84, 255}, {118, 112, 132, 255}, {165, 160, 180, 255}, {70, 66, 88, 255},
    {44, 50, 82, 255}, {140, 140, 170, 255},
};

static const Color C_ORANGE = {232, 120, 44, 255};
static const Color C_LENS = {60, 190, 230, 255};
static const Color C_ALARM = {255, 70, 70, 255};
static const Color C_SUN = {255, 196, 90, 255};
static const Color C_MOON = {240, 236, 220, 255};

static unsigned char mix8(unsigned char a, unsigned char b, int t)
{
    return (unsigned char)(a + (b - a) * t / 255);
}

static Color mix(Color a, Color b, int t)
{
    return (Color){mix8(a.r, b.r, t), mix8(a.g, b.g, t), mix8(a.b, b.b, t), 255};
}

static palette_t blend_palette(int night)
{
    const Color *d = &k_day.sky, *n = &k_night.sky;
    palette_t out;
    Color *o = &out.sky;
    for (size_t i = 0; i < sizeof(palette_t) / sizeof(Color); ++i) {
        o[i] = mix(d[i], n[i], night);
    }
    return out;
}

static uint32_t hash32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

/* ---- drawing helpers ------------------------------------------------------ */

static void draw_sprite(const sprite_t *s, int x0, int y0, const Color pal[4])
{
    for (int r = 0; r < s->h; ++r) {
        const char *row = s->rows[r];
        int c = 0;
        while (c < s->w) {
            const char ch = row[c];
            int run = 1;
            while (c + run < s->w && row[c + run] == ch) {
                ++run;
            }
            if (ch >= 'a' && ch <= 'd') {
                DrawRectangle(x0 + c * S, y0 + r * S, run * S, S, pal[ch - 'a']);
            }
            c += run;
        }
    }
}

static void draw_centered(const char *text, int y, int size, Color color)
{
    DrawText(text, (480 - MeasureText(text, size)) / 2, y, size, color);
}

/* ---- scenery -------------------------------------------------------------- */

static void draw_sky(const app_game_world_t *w, const palette_t *p)
{
    ClearBackground(p->sky);
    const int night = w->night;
    /* Stars fade in at night. */
    if (night > 0) {
        for (uint32_t i = 0; i < 40; ++i) {
            const uint32_t h = hash32(i * 977u + 13u);
            const int x = 30 + (int)(h % 420), y = 40 + (int)((h >> 9) % 230);
            const bool twinkle = ((w->tick / 8 + i) % 11) == 0;
            const int size = (h >> 20) % 4 == 0 ? 3 : 2;
            DrawRectangle(x, y, size, size, mix(p->sky, C_MOON, twinkle ? night / 2 : night));
        }
    }
    /* Sun by day, crescent moon by night, both settled into the same corner. */
    if (night < 255) {
        DrawCircle(404, 84, 22, mix(C_SUN, p->sky, night));
    }
    if (night > 0) {
        DrawCircle(404, 84, 19, mix(p->sky, C_MOON, night));
        DrawCircle(413, 78, 16, p->sky);
    }
    /* Slow blocky clouds. */
    for (int i = 0; i < 3; ++i) {
        const float drift = (float)w->tick * 0.15f + w->distance * 0.04f;
        int x = (int)(560.0f - drift - (float)i * 190.0f) % 640;
        if (x < 0) {
            x += 640;
        }
        x -= 80;
        const int y = 66 + i * 15;
        DrawRectangle(x, y, 66, 12, p->cloud);
        DrawRectangle(x + 12, y - 9, 30, 9, p->cloud);
    }
}

static void draw_mesas(const app_game_world_t *w, const palette_t *p)
{
    const int ground = w->ground_y;
    /* Far flat-topped mesas, slow parallax, 96 px segments. */
    const int far_scroll = (int)(w->distance * 0.12f);
    for (int sx = -(far_scroll % 96) - 96; sx < 480 + 96; sx += 96) {
        const uint32_t h = hash32((uint32_t)((sx + far_scroll) / 96) + 101u);
        if (h % 3 == 0) {
            continue;
        }
        const int height = 40 + (int)(h >> 8) % 70;
        const int inset = 10 + (int)(h >> 16) % 14;
        DrawRectangle(sx, ground - height + 14, 96, height - 14, p->far);
        DrawRectangle(sx + inset, ground - height, 96 - inset * 2, 14, p->far);
    }
    /* Nearer dunes, faster parallax, 48 px segments. */
    const int near_scroll = (int)(w->distance * 0.35f);
    for (int sx = -(near_scroll % 48) - 48; sx < 480 + 48; sx += 48) {
        const uint32_t h = hash32((uint32_t)((sx + near_scroll) / 48) + 7u);
        const int height = 6 + (int)(h % 18);
        DrawRectangle(sx, ground - height, 48, height, p->near);
        DrawRectangle(sx + 12, ground - height - 5, 24, 5, p->near);
    }
}

static void draw_ground(const app_game_world_t *w, const palette_t *p)
{
    const int ground = w->ground_y;
    DrawRectangle(0, ground, 480, 480 - ground, p->soil);
    DrawRectangle(0, ground, 480, 3, p->ink);
    /* Pebbles and ruts scroll with the ground; positioned by world column. */
    const int scroll = (int)w->distance;
    for (int sx = -(scroll % 16) - 16; sx < 480; sx += 16) {
        const uint32_t h = hash32((uint32_t)((sx + scroll) / 16));
        if (h % 4 == 0) {
            DrawRectangle(sx, ground + 8 + (int)((h >> 8) % 60), 3 + (int)((h >> 4) % 2) * 3, 3, p->ink);
        } else if (h % 7 == 1) {
            DrawRectangle(sx, ground + 5 + (int)((h >> 12) % 10), 9, 2, p->near);
        }
        if (h % 23 == 2) {
            DrawRectangle(sx, ground - 3, 6, 3, p->ink);   /* small bump on the line */
        }
    }
}

/* ---- actors --------------------------------------------------------------- */

static void draw_obstacles(const app_game_world_t *w, const palette_t *p)
{
    const Color rock_pal[4] = {p->rock, p->rock_hi, p->rock_dark, {0}};
    const Color drone_pal[4] = {p->ink, p->far, {0}, C_ALARM};
    for (int i = 0; i < APP_GAME_MAX_OBSTACLES; ++i) {
        const app_game_obstacle_t *o = &w->obstacles[i];
        const int x = (int)o->x;
        switch (o->kind) {
        case APP_GAME_OBSTACLE_ROCK:
            for (int k = 0; k < o->count; ++k) {
                draw_sprite(&k_rock, x + k * k_rock.w * S, o->y, rock_pal);
            }
            break;
        case APP_GAME_OBSTACLE_BOULDER:
            for (int k = 0; k < o->count; ++k) {
                draw_sprite(&k_boulder, x + k * k_boulder.w * S, o->y, rock_pal);
            }
            break;
        case APP_GAME_OBSTACLE_DRONE:
            draw_sprite(&k_drone[(w->tick / 2) % 2], x, o->y, drone_pal);
            break;
        default:
            break;
        }
    }
}

static void draw_rover(const app_game_world_t *w, const palette_t *p)
{
    const bool blink = w->phase == APP_GAME_PHASE_TITLE && (w->tick % 90) < 6;
    const Color lens = w->crashed ? C_ALARM : (blink ? p->ink : C_LENS);
    const Color pal[4] = {p->ink, C_ORANGE, p->sky, lens};
    const int frame = w->on_ground && !w->crashed && w->phase == APP_GAME_PHASE_PLAYING
                          ? ((int)(w->distance / 10.0f)) % 2 : 0;
    const int bottom = w->ground_y - (int)w->rover_alt;
    if (w->ducking) {
        draw_sprite(&k_rover_duck[frame], APP_GAME_ROVER_X, bottom - k_rover_duck[0].h * S, pal);
    } else {
        draw_sprite(&k_rover[frame], APP_GAME_ROVER_X, bottom - k_rover[0].h * S, pal);
    }
}

static void draw_particles(const app_game_world_t *w, const palette_t *p)
{
    for (int i = 0; i < APP_GAME_MAX_PARTICLES; ++i) {
        const app_game_particle_t *q = &w->particles[i];
        if (q->life == 0) {
            continue;
        }
        Color c = q->color == 0 ? p->near : (q->color == 1 ? p->ink : C_ORANGE);
        const int size = q->color == 0 ? (q->life > 8 ? 4 : 3) : 4;
        if (q->color == 0) {
            c = mix(p->sky, c, q->life > 12 ? 255 : q->life * 21);
        }
        DrawRectangle((int)q->x - size / 2, (int)q->y - size / 2, size, size, c);
    }
}

/* ---- HUD and screens ------------------------------------------------------ */

static void draw_hud(const app_game_world_t *w, const palette_t *p)
{
    char hi[16], score[16];
    snprintf(hi, sizeof(hi), "HI %05lu", (unsigned long)(w->hi_score % 100000));
    snprintf(score, sizeof(score), "%05lu", (unsigned long)(w->score % 100000));
    const int gap = 22;
    const int wh = MeasureText(hi, HUD_TEXT), ws = MeasureText(score, HUD_TEXT);
    const int x0 = (480 - wh - gap - ws) / 2;
    DrawText(hi, x0, 26, HUD_TEXT, p->text_dim);
    if (!(w->milestone_flash && (w->milestone_flash / 5) % 2)) {
        DrawText(score, x0 + wh + gap, 26, HUD_TEXT, p->ink);
    }
}

static void draw_title(const app_game_world_t *w, const palette_t *p)
{
    draw_centered("ROVER RUN", 104, BIG_TEXT, p->ink);
    draw_centered("an endless desert dash", 156, HUD_TEXT, p->text_dim);
    if ((w->tick / 15) % 2 == 0) {
        draw_centered("TAP TO START", 212, MID_TEXT, C_ORANGE);
    }
    draw_centered("tap: jump   hold: jump higher", 384, HUD_TEXT, p->ink);
    draw_centered("touch the ground: duck", 412, HUD_TEXT, p->ink);
}

static void draw_game_over(const app_game_world_t *w, const palette_t *p)
{
    draw_centered("GAME OVER", 116, BIG_TEXT, p->ink);
    char line[40];
    snprintf(line, sizeof(line), "SCORE %lu", (unsigned long)w->score);
    draw_centered(line, 172, MID_TEXT, p->ink);
    if (w->score >= w->hi_score && w->score > 0) {
        draw_centered("NEW BEST!", 204, HUD_TEXT, C_ORANGE);
    }
    if (w->phase_ticks > 18 && (w->phase_ticks / 15) % 2 == 0) {
        draw_centered("TAP TO RETRY", 240, MID_TEXT, C_ORANGE);
    }
}

void game_view_draw(const app_game_world_t *w)
{
    if (!w) {
        return;
    }
    const palette_t p = blend_palette(w->night);
    draw_sky(w, &p);
    draw_mesas(w, &p);
    draw_ground(w, &p);
    draw_obstacles(w, &p);
    draw_rover(w, &p);
    draw_particles(w, &p);
    switch (w->phase) {
    case APP_GAME_PHASE_TITLE:
        draw_title(w, &p);
        if (w->hi_score) {
            draw_hud(w, &p);
        }
        break;
    case APP_GAME_PHASE_GAME_OVER:
        draw_hud(w, &p);
        draw_game_over(w, &p);
        break;
    default:
        draw_hud(w, &p);
        break;
    }
    if (w->paused) {
        DrawRectangle(0, 200, 480, 64, mix(p.sky, p.ink, 40));
        draw_centered("PAUSED", 214, BIG_TEXT - 8, p.ink);
    }
}
