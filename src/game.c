// SPDX-License-Identifier: AGPL-3.0-or-later
#include "game.h"

static float rnd(game_t *g, float lo, float hi) {
    g->rng = g->rng * 1664525u + 1013904223u;
    return lo + (hi - lo) * (float)(g->rng >> 8) / 16777216.f;
}

static void place(game_t *g, dome_dir from) {
    dome_dir t = from;
    for (int i = 0; i < 32; i++) {
        t = (dome_dir){ rnd(g, -GAME_AZ_SPAN, GAME_AZ_SPAN), rnd(g, g->el_min, g->el_max) };
        if (dome_angle(t, from) >= GAME_MIN_APART) break;
    }
    g->target = t;
    g->held_ms = 0;
}

void game_init(game_t *g, uint32_t seed, int total, float aim_deg, int hold_ms) {
    *g = (game_t){ .rng = seed ? seed : 1, .total = total, .aim_deg10 = (int)(aim_deg * 10.f), .hold_ms = hold_ms,
                   .el_min = GAME_EL_MIN, .el_max = GAME_EL_MAX,
                   .state = GAME_DONE };
}

void game_start(game_t *g, uint64_t now_ms, dome_dir view) {
    g->state = GAME_PLAY;
    g->hits = 0;
    g->new_best = 0;
    g->start_ms = g->last_ms = now_ms;
    place(g, view);
}

int game_step(game_t *g, uint64_t now_ms, dome_dir view) {
    uint64_t dt = now_ms - g->last_ms;
    g->last_ms = now_ms;
    if (g->state != GAME_PLAY) return GAME_NONE;
    if (dt > GAME_STEP_MAX_MS) dt = GAME_STEP_MAX_MS;
    if (dome_angle(view, g->target) * 10.f > (float)g->aim_deg10) {
        g->held_ms = 0;
        return GAME_NONE;
    }
    g->held_ms += (int)dt;
    if (g->held_ms < g->hold_ms) return GAME_NONE;
    if (++g->hits < g->total) {
        place(g, g->target);
        return GAME_HIT;
    }
    g->state = GAME_DONE;
    g->done_ms = now_ms;
    g->time_ms = (uint32_t)(now_ms - g->start_ms);
    g->new_best = !g->best_ms || g->time_ms < g->best_ms;
    if (g->new_best) g->best_ms = g->time_ms;
    return GAME_FINISHED;
}
