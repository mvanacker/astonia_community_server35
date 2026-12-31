/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Rules of the governor's missions and army ranks, see mission.h.
 */

#include <stdlib.h>
#include <string.h>

#include "mission.h"

const int mission_length[MISSION_LENGTH_CNT] = MISSION_LENGTHS;
const int mission_silver[MISSION_DEPTHS] = MISSION_SILVER;

int mission_low(int level) {
    int low = level - MISSION_BELOW;

    if (low < MISSION_MIN_LEVEL) return MISSION_MIN_LEVEL;
    if (low > MISSION_MAX_LEVEL) return MISSION_MAX_LEVEL;
    return low;
}

int mission_high(int level) {
    int high = level + MISSION_ABOVE;

    if (high < MISSION_MIN_LEVEL) return MISSION_MIN_LEVEL;
    if (high > MISSION_MAX_LEVEL) return MISSION_MAX_LEVEL;
    return high;
}

int mission_clamp(int demon, int level) {
    if (demon < mission_low(level)) return mission_low(level);
    if (demon > mission_high(level)) return mission_high(level);
    return demon;
}

// The steps are those of 3.5, counted from the character's level instead of
// from his military points. "hard" is his own level.
int mission_difficulty(int nr, int level) {
    int step;

    if (level < 20) step = 1;
    else if (level < 50) step = 2;
    else step = 3;

    return mission_clamp(level + (nr - 3) * step, level);
}

int mission_valid_length(int count, int per) {
    int n;

    for (n = 0; n < MISSION_LENGTH_CNT; n++)
        if (mission_length[n] * per == count) return 1;

    return 0;
}

// The first and the last part of the Mine stay open to those the limits
// would leave with nothing, as the weakest and strongest demons do.
int mission_depth_low(int level) {
    int low = (level - MISSION_BELOW + 9) / 10 * 10;

    if (low < 10) return 10;
    if (low > MISSION_DEPTHS * 10) return MISSION_DEPTHS * 10;
    return low;
}

int mission_depth_high(int level) {
    int high = (level + MISSION_ABOVE) / 10 * 10;

    if (high < 10) return 10;
    if (high > MISSION_DEPTHS * 10) return MISSION_DEPTHS * 10;
    return high;
}

int mission_depth_clamp(int depth, int level) {
    depth = (depth + 5) / 10 * 10;
    if (depth < mission_depth_low(level)) return mission_depth_low(level);
    if (depth > mission_depth_high(level)) return mission_depth_high(level);
    return depth;
}

// Miners 1 to 8 are the silver golems of level 10 to 80, 9 to 16 the gold
// golems behind them.
int mission_mine_depth(int miner) {
    return miner < 1 ? 0 : (miner - 1) % MISSION_DEPTHS * 10 + 10;
}

int mission_wants(const struct mission *m, int demon) {
    return m->type == MISSION_DEMONS && m->done < m->count && demon == m->level;
}

int mission_kill(struct mission *m, int demon) {
    if (!mission_wants(m, demon)) return 0;

    m->done++;
    return 1;
}

int mission_dig(struct mission *m, int depth, int amount) {
    if (m->type != MISSION_DIG_ANYWHERE && (m->type != MISSION_DIG || depth != m->level)) return 0;

    if (amount > m->count - m->done) amount = m->count - m->done;
    if (amount < 1) return 0;

    m->done += amount;
    return amount;
}

int mission_solved(const struct mission *m) {
    return m->count > 0 && m->done >= m->count;
}

static int whole(long long sum, int div, int *rest) {
    sum += *rest;
    *rest = sum % div;
    return sum / div;
}

// Pay for what was done so far. Every demon or its silver is
// MISSION_PARTS parts, and what is left of the division is carried over in
// *rest, so it does not matter how the work is split over missions.
void mission_pay(const struct mission *m, int mercenary, struct mission_rest *rest, struct mission_reward *r) {
    long long parts = (long long)m->done * MISSION_PARTS / (m->per > 0 ? m->per : 1);

    r->exp = whole(parts * m->level * MISSION_EXP_PERCENT, 100 * MISSION_PARTS, &rest->exp);
    r->points = whole(parts * m->points, 100 * MISSION_PARTS, &rest->points);
    r->pay = mercenary > 0 ? whole(parts * (m->level + MISSION_PAY_BASE) * mercenary, MISSION_PAY_DIV * MISSION_PARTS, &rest->pay) : 0;
}

// Understand "200", "200 demons", "level 45", "200 level 45", "200 45",
// "silver", "400 silver" or "400 silver level 40". Sets what was named, the
// others stay 0, *type -1. Returns 0 if the words are not about a mission.
int mission_words(char word[][256], int cnt, int *count, int *level, int *type) {
    static const char *filler[] = {"of", "at", "in", "the", "mine", "slay", "dig", "for", "units", "please", "mission", "a", NULL};
    int n, f, nr, is_level = 0;
    char *end;

    *count = *level = 0;
    *type = -1;

    for (n = 0; n < cnt; n++) {
        if (!strcmp(word[n], "level") || !strcmp(word[n], "lvl")) {
            is_level = 1;
            continue;
        }
        if (!strcmp(word[n], "demon") || !strcmp(word[n], "demons")) {
            *type = MISSION_DEMONS;
            continue;
        }
        if (!strcmp(word[n], "silver")) {
            *type = MISSION_DIG;
            continue;
        }
        for (f = 0; filler[f]; f++)
            if (!strcmp(word[n], filler[f])) break;
        if (filler[f]) continue;

        nr = strtol(word[n], &end, 10);
        if (*end || end == word[n] || nr < 1 || nr > 100000) return 0;

        if (is_level || *count) {
            if (*level) return 0;
            *level = nr;
            is_level = 0;
        } else *count = nr;
    }

    return *count || *level || *type != -1;
}

// Rank n takes n * n * n points.
int army_rank_for(int points) {
    int rank = 0;

    while (rank < ARMY_RANKS && (rank + 1) * (rank + 1) * (rank + 1) <= points) rank++;

    return rank;
}
