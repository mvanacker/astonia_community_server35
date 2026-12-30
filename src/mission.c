/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Rules of the governor's missions and army ranks, see mission.h.
 */

#include <stdlib.h>
#include <string.h>

#include "mission.h"

const int mission_length[MISSION_LENGTH_CNT] = MISSION_LENGTHS;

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

int mission_valid_length(int count) {
    int n;

    for (n = 0; n < MISSION_LENGTH_CNT; n++)
        if (mission_length[n] == count) return 1;

    return 0;
}

int mission_kill(struct mission *m, int demon) {
    if (m->done >= m->count || demon != m->level) return 0;

    m->done++;
    return 1;
}

int mission_solved(const struct mission *m) {
    return m->count > 0 && m->done >= m->count;
}

// What the demons slain so far are worth. points_rest (hundredths of a
// point) and pay_rest (silver / MISSION_PAY_DIV) carry the fractions from
// one mission to the next.
void mission_pay(const struct mission *m, int mercenary, int *points_rest, int *pay_rest, struct mission_reward *r) {
    int sum;

    r->exp = m->done * m->level * MISSION_EXP_PERCENT / 100;

    sum = m->done * m->points + *points_rest;
    r->points = sum / 100;
    *points_rest = sum % 100;

    r->pay = 0;
    if (mercenary > 0) {
        sum = m->done * (m->level + MISSION_PAY_BASE) * mercenary + *pay_rest;
        r->pay = sum / MISSION_PAY_DIV;
        *pay_rest = sum % MISSION_PAY_DIV;
    }
}

// Understand "200", "200 demons", "level 45", "200 level 45" or "200 45".
// Sets what was named, the other stays 0. Returns 0 if the words are not
// about a mission.
int mission_words(char word[][256], int cnt, int *count, int *level) {
    static const char *filler[] = {"demon", "demons", "of", "at", "slay", "please", "mission", "a", NULL};
    int n, f, nr, is_level = 0;
    char *end;

    *count = *level = 0;

    for (n = 0; n < cnt; n++) {
        if (!strcmp(word[n], "level") || !strcmp(word[n], "lvl")) {
            is_level = 1;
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

    return *count || *level;
}

// Rank n takes n * n * n points.
int army_rank_for(int points) {
    int rank = 0;

    while (rank < ARMY_RANKS && (rank + 1) * (rank + 1) * (rank + 1) <= points) rank++;

    return rank;
}
