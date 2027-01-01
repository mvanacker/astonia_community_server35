/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * No limit on raised skills and items, see nolimit.h.
 */

#include "server.h"
#include "nolimit.h"

int nolimit_on = 0;

int raise_limit(int v, int arch) {
    if (v == V_PROFESSION) return arch ? PROFESSION_MAX : PROFESSION_MAX_EARLY;
    if (!arch) return RAISE_MAX_EARLY;
    return nolimit_on ? RAISE_NO_LIMIT : RAISE_MAX;
}

int plus_allowed(int plus) {
    return nolimit_on || plus <= PLUS_MAX;
}

// 3.5's table, which ends at 76, and after it the same slope: 10 levels for 3
// points, +30 at 96 and +36 at 116.
int item_level_of(int plus) {
    static const unsigned char level[] = {0, 2, 3, 5, 10, 15, 17, 20, 23, 26, 30, 33, 36, 40, 43, 46, 50, 53, 56, 60, 63, 66, 70, 73, 76};

    if (plus < 0) return 0;
    if (plus < (int)sizeof(level)) return level[plus];
    return nolimit_on ? (plus - 1) * 10 / 3 : 76;
}

int stone_strength(int kind, int level) {
    static const struct {
        int kind, strength, first; // first: level of the weakest demons who have it (zones/*/*pents.chr)
    } stone[] = {
        {0x17, 100, 7}, // earth
        {0x15, 250, 39}, // fire
        {0x16, 500, 71}, // ice
        {0x18, 1000, 103}, // hell
    };
    int n;

    for (n = 0; n < 4; n++)
        if (stone[n].kind == kind) return stone[n].strength * (100 + STONE_STEP * max(0, level - stone[n].first)) / 100;

    return 0;
}

static int difference(int a, int b, int scale) {
    int both = a + b, diff = a - b;

    if (!nolimit_on || both <= 2 * scale) return diff;
    return (int)((long long)diff * 2 * scale / both);
}

int skill_difference(int a, int b) {
    return difference(a, b, SKILL_SCALE);
}

int melee_difference(int offense, int defense) {
    return difference(offense, defense, SKILL_SCALE * MELEE_SKILLS);
}
