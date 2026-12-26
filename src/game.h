// SPDX-License-Identifier: AGPL-3.0-or-later
/* The round: one target at a time, hit by keeping the view on it; the time for all of them counts. */
#ifndef SKY_GAME_H
#define SKY_GAME_H

#include <stdint.h>

#include "dome.h"

enum { GAME_PLAY, GAME_DONE };
enum { GAME_NONE, GAME_HIT, GAME_FINISHED };

/* One arm's reach of sky: a seated player need not turn round, and the head tracker's cable allows it. */
#define GAME_AZ_SPAN 80.f
#define GAME_EL_MIN (-15.f)
#define GAME_EL_MAX 40.f
#define GAME_MIN_APART 30.f     /* degrees between a target and the next */
#define GAME_RESULT_MS 5000     /* the result stays this long, then a new round begins */
#define GAME_STEP_MAX_MS 100    /* a longer gap between steps counts as this much holding */

typedef struct {
    uint32_t rng;
    int total, aim_deg10, hold_ms;
    float el_min, el_max;           /* where targets go; GAME_EL_* unless set after game_init */
    int state, hits, held_ms;
    dome_dir target;
    uint64_t start_ms, last_ms, done_ms;
    uint32_t time_ms, best_ms;      /* the round just finished; the best since the program started (0: none) */
    int new_best;
} game_t;

void game_init(game_t *g, uint32_t seed, int total, float aim_deg, int hold_ms);
/* A new round; the first target is placed away from where the player looks. */
void game_start(game_t *g, uint64_t now_ms, dome_dir view);
/* `view`: where the camera's axis points. Returns GAME_HIT, GAME_FINISHED or GAME_NONE. */
int game_step(game_t *g, uint64_t now_ms, dome_dir view);

#endif
