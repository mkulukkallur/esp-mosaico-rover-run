// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "../../app_game/include/app_game.h"

/** Draw one frame of the world between BeginDrawing/EndDrawing.
 * Stateless: everything animated derives from world fields (tick, distance). */
void game_view_draw(const app_game_world_t *world);
