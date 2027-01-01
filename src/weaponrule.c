/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Weapon rules, see weaponrule.h.
 */

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "server.h"
#include "tool.h"
#include "weaponrule.h"

#define SPRITE_GLOVES 51617
#define SPRITE_RUBY_GLOVES 51616
#define SPRITE_MOONIE_SPEAR 20575
#define SPRITE_CALIGAR_SPEAR 11121
#define SPRITE_DAGGER4Q3 10193 // sold as tier 1 by 3.5 in one treasure chest of Aston's underground
#define SPRITE_SWORD4Q3 10223 // the same
#define SPRITE_DAGGERQ2 10179 // and the tier: the steel daggers of zones/generic/weapons.itm

int weaponrule_skill(const struct item *in) {
    if (in->flags & IF_DAGGER) return V_DAGGER;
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

// Astonia 3 gave bare hands half of Body Control, 90 at most. Nobody has that
// here, so it is half of what one hits with, at most about 20.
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

static int is_gloves(const struct item *in) {
    return (in->flags & IF_WNRHAND) && !(in->flags & IF_WEAPON) && (in->sprite == SPRITE_GLOVES || in->sprite == SPRITE_RUBY_GLOVES);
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

    if (is_gloves(in)) { // weaponrule_handless() makes a dagger of them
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

// Where word is in text, whatever its case
static char *find_text(char *text, const char *word) {
    for (; *text; text++)
        if (!strncasecmp(text, word, strlen(word))) return text;
    return NULL;
}

// Replaces old by new, once, without a capital where old had none. Too long: the end is cut.
static void reword(char *text, size_t size, const char *old, const char *new) {
    char buf[256], *p;
    int small;

    text[size - 1] = 0;
    if (!(p = find_text(text, old))) return;
    small = *p >= 'a' && *p <= 'z' ? 'a' - 'A' : 0;
    snprintf(buf, sizeof(buf), "%.*s%c%s%s", (int)(p - text), text, new[0] + small, new + 1, p + strlen(old));
    buf[size - 1] = 0;
    strcpy(text, buf);
}

static void gloves_to_dagger(struct item *in) {
    int tier = max(1, min(10, in->min_level / 10 + 1)), n, place[2], cnt = 0;

    for (n = 0; n < MAXMOD; n++)
        if (in->mod_value[n] && in->mod_index[n] == V_WEAPON) clear_mod(in, n);
    for (n = 0; n < MAXMOD && cnt < 2; n++)
        if (!in->mod_value[n]) place[cnt++] = n;
    if (cnt == 2) { // gloves have three stats at most, so there always is room
        in->mod_index[place[0]] = V_WEAPON;
        in->mod_value[place[0]] = (10 * tier - 3) * WEAPON_POINT;
        in->mod_index[place[1]] = -V_DAGGER;
        in->mod_value[place[1]] = tier > 1 ? (tier - 1) * 10 : 1;
    }
    in->flags |= IF_DAGGER;
    in->sprite = SPRITE_DAGGERQ2 + tier;

    reword(in->name, sizeof(in->name), find_text(in->name, "pair of") ? "pair of gloves" : "gloves", "Dagger");
    reword(in->description, sizeof(in->description), find_text(in->description, "pair of") ? "pair of gloves" : "gloves", "Dagger");
}

int weaponrule_handless(struct item *in) {
    static const struct {
        int v;
        char *name;
    } instead[] = {{V_ATTACK, "Attack"}, {V_PARRY, "Parry"}, {V_TACTICS, "Tactics"}, {V_IMMUNITY, "Immunity"}, {V_DAGGER, "Dagger"}, {V_STAFF, "Staff"}, {V_SWORD, "Sword"}, {V_TWOHAND, "Two-Handed"}};
    int n, m, changed = 0, own;

    if (is_gloves(in)) {
        gloves_to_dagger(in);
        changed = 1;
    }
    if (!(in->flags & IF_WEAR)) return changed;

    own = weaponrule_skill(in);
    for (n = 0; n < MAXMOD; n++) {
        if (!in->mod_value[n] || in->mod_index[n] != V_HAND) continue;

        // on a weapon its own skill, and never what is on the item already
        for (m = 0; m < ARRAYSIZE(instead) && instead[m].v != own; m++);
        if (m == ARRAYSIZE(instead) || find_mod(in, own) != -1)
            for (m = 0; find_mod(in, instead[m].v) != -1; m++); // five stats can't be on it, with this one
        in->mod_index[n] = instead[m].v;
        reword(in->name, sizeof(in->name), "Hand to Hand", instead[m].name);
        reword(in->description, sizeof(in->description), "Hand to Hand", instead[m].name);
        changed = 1;
    }
    return changed;
}
