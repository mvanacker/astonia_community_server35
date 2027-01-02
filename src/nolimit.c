/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Higher limits on raised skills, none on items, see nolimit.h.
 */

#include "server.h"
#include "drvlib.h"
#include "item_id.h"
#include "nolimit.h"

int nolimit_on = 0;

int raise_limit(int v, unsigned long long flags) {
    int arch = (flags & CF_ARCH) != 0;

    if (v == V_PROFESSION) return arch ? PROFESSION_MAX : PROFESSION_MAX_EARLY;
    if (!arch) return RAISE_MAX_EARLY;
    if (!nolimit_on) return RAISE_MAX;
    return (flags & CF_LIMITLESS) ? RAISE_NO_LIMIT : RAISE_MAX_NEW;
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

int metal_strength(int units) {
    return nolimit_on ? (int)((long long)units * METAL_PERCENT / 100) : units;
}

int metal_units(int strength) {
    return nolimit_on ? (int)(((long long)strength * 100 + METAL_PERCENT - 1) / METAL_PERCENT) : strength;
}

// 70% of a + asks for less than 70% of its level, so who can fight the
// monster can wear it.
int drop_plus(int level, int stats) {
    int plus = 1;

    if (!nolimit_on || !DROP_PERCENT) return 1;
    level = min(level, ITEM_LEVEL_MAX);
    while (item_level_of(plus + 1) + (stats - 1) * (plus + 1) <= level) plus++;

    return max(1, plus * DROP_PERCENT / 100);
}

int lord_essences(void) {
    return nolimit_on ? LORD_ESSENCES : 1;
}

int orb_value(int strength, int new_worth) {
    return new_worth ? strength : strength * 10;
}

int gear_value(int strength, int new_worth) {
    if (!new_worth || strength <= VALUE_PLAIN) return strength * 10;
    return VALUE_PLAIN * 10 + (strength - VALUE_PLAIN) / 10;
}

void set_worth(struct item *in) {
    int new_worth;

    if (nolimit_on) in->flags |= IF_NEWWORTH;
    new_worth = (in->flags & IF_NEWWORTH) != 0;
    in->value = in->driver == IDR_ENCHANTITEM ? orb_value(in->quality, new_worth) : gear_value(in->quality, new_worth);
}

void strength_convert(struct item *in) {
    int best = max(in->quality, in->complexity);

    if (!nolimit_on) return;
    if (in->ID == IID_ALCHEMY_INGREDIENT && stone_strength(in->drdata[0], 0)) {
        in->quality = in->complexity = max(best, stone_strength(in->drdata[0], 0));
        in->flags |= IF_NEWWORTH;
    } else if (in->driver == IDR_ENCHANTITEM && in->quality < best) {
        in->quality = best;
        set_worth(in);
    }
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
