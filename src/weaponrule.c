/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Weapon rules, see weaponrule.h.
 */

#include "server.h"
#include "weaponrule.h"

#define SPRITE_GLOVES 51617
#define SPRITE_RUBY_GLOVES 51616
#define SPRITE_MOONIE_SPEAR 20575
#define SPRITE_CALIGAR_SPEAR 11121
#define SPRITE_DAGGER4Q3 10193 // sold as tier 1 by 3.5 in one treasure chest of Aston's underground
#define SPRITE_SWORD4Q3 10223 // the same

int weaponrule_skill(const struct item *in) {
    if (in->flags & IF_DAGGER) return V_DAGGER;
    if (in->flags & IF_HAND) return V_HAND;
    if (in->flags & IF_STAFF) return V_STAFF;
    if (in->flags & IF_SWORD) return V_SWORD;
    if (in->flags & IF_TWOHAND) return V_TWOHAND;
    return 0;
}

int weaponrule_need(const struct item *in, int *place) {
    int n;

    for (n = 0; n < MAXMOD; n++) {
        if (in->mod_value[n] > 0 && in->mod_index[n] <= -V_DAGGER && in->mod_index[n] >= -V_TWOHAND) {
            if (place) *place = n;
            return -in->mod_index[n];
        }
    }
    return 0;
}

// Astonia 3 gave bare hands half of Body Control, 90 at most. 3.5 has no Body
// Control, so Hand to Hand takes its place.
int weaponrule_fists(int hand) {
    return max(0, min(90, hand / 2)) * WEAPON_POINT;
}

// 3.5 had 396 plus the points of Astonia 3, 390 to 402 less the offsets below
// for the other kinds: a sixth of a point more or less, left out here.
int weaponrule_elsewhere(int held, int fists) {
    int old;

    if (held <= 0) return held;
    old = 396 + held / WEAPON_POINT;
    if (fists) old = min(held, old);
    return old + (held - old) * WEAPON_ELSEWHERE / 100;
}

static int find_mod(const struct item *in, int index) {
    int n;

    for (n = 0; n < MAXMOD; n++)
        if (in->mod_value[n] && in->mod_index[n] == index) return n;
    return -1;
}

static void clear_mod(struct item *in, int place) {
    in->mod_index[place] = 0;
    in->mod_value[place] = 0;
}

int weaponrule_convert(struct item *in) {
    int weapon, defense, skill, old, base, offset, tier, value, need;

    if (!(in->flags & IF_WNRHAND)) return 0;
    if ((weapon = find_mod(in, V_WEAPON)) == -1) return 0;
    old = in->mod_value[weapon];

    // two quest weapons kept their Astonia 3 numbers in 3.5, a twentieth of
    // what they should be
    if (weaponrule_need(in, NULL)) {
        if (old < 1 || old >= 100) return 0;
        in->mod_value[weapon] = old * WEAPON_POINT;
        return 1;
    }

    if (old < 370 || old > 510) return 0; // not a 3.5 weapon value
    defense = find_mod(in, V_DEFENSE);
    if (defense != -1 && in->mod_value[defense] > 0) defense = -1; // a bonus isn't the weapon's penalty

    if (in->sprite == SPRITE_GLOVES || in->sprite == SPRITE_RUBY_GLOVES) { // the hands do the work now
        clear_mod(in, weapon);
        if (defense != -1) clear_mod(in, defense);
        return 1;
    }

    // 3.5: value = base + 10 per tier + material, Defense 1 - 2 * tier
    switch (skill = weaponrule_skill(in)) {
    case V_DAGGER:
        base = 390, offset = -3;
        break;
    case V_STAFF:
        base = 394, offset = -2;
        break;
    case V_SWORD:
        base = 396, offset = 0;
        break;
    case V_TWOHAND:
        base = 402, offset = 3;
        if (in->sprite == SPRITE_CALIGAR_SPEAR) base = 396, offset = 0;
        break;
    default:
        return 0;
    }

    if (defense != -1) tier = (1 - in->mod_value[defense]) / 2;
    else tier = (old - base + 2) / 10;
    tier = max(1, min(10, tier));
    value = old - base + offset;
    need = tier > 1 ? (tier - 1) * 10 : 1;

    if (in->sprite == SPRITE_MOONIE_SPEAR) value = 31, need = 20;
    if (tier == 1 && in->sprite == SPRITE_DAGGER4Q3) value = 41, need = 30;
    if (tier == 1 && in->sprite == SPRITE_SWORD4Q3) value = 44, need = 30;

    // the requirement takes the place of the penalty
    if (defense == -1) {
        for (defense = 0; defense < MAXMOD && in->mod_value[defense]; defense++);
        if (defense == MAXMOD) return 0; // no room, and without it a second call couldn't tell
    }

    in->mod_value[weapon] = max(1, value) * WEAPON_POINT;
    in->mod_index[defense] = -skill;
    in->mod_value[defense] = need;
    return 1;
}
