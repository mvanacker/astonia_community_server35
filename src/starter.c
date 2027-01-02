/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The rules of gear for new characters, see starter.h.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "bondrule.h"
#include "drvlib.h"
#include "gearrule.h"
#include "item_id.h"
#include "tool.h"
#include "starter.h"

// The best bonus of a level is +2 at 3, +3 at 5, +4 at 10, +5 at 15 and +7 at
// 20 (item_requirements() in tool.c): a gift stays one below, two at the end.
const struct starter_tier starter_tier[] = {
    {1, 0, 0, 0, 0, 0}, // the start: zones/generic/player.chr
    {3, 1, 0, 2, 1, 0},
    {5, 2, 2, 3, 1, 2},
    {10, 3, 2, 3, 2, 4},
    {15, 4, 3, 3, 2, 4},
    {20, 5, 3, 3, 2, 5},
};
const int starter_tiers = ARRAYSIZE(starter_tier);

#define WEAPON_BEST 4 // tier of a given weapon at most

int starter_due(int level, int given) {
    int n;

    if (!given && level > starter_tier[starter_tiers - 1].level) return -1;
    for (n = starter_tiers - 1; n >= 0; n--)
        if (level >= starter_tier[n].level) break;
    return n >= given ? n : -1;
}

static int best(const struct starter_hero *h, const int *skill, int cnt) {
    int n, b = skill[0];

    for (n = 1; n < cnt; n++)
        if (h->raised[skill[n]] > h->raised[b]) b = skill[n];
    return b;
}

static int spell(const struct starter_hero *h) {
    static const int skill[] = {V_FLASH, V_FIRE, V_FREEZE};
    return best(h, skill, ARRAYSIZE(skill));
}

int starter_caster(const struct starter_hero *h) {
    if (!(h->flags & CF_MAGE)) return 0;
    if (!(h->flags & CF_WARRIOR)) return 1;
    return h->raised[spell(h)] > h->raised[V_ATTACK];
}

// The weapon skill he trained, what he holds if two are even.
static int weapon(const struct starter_hero *h) {
    static const int fighter[] = {V_SWORD, V_TWOHAND}, mage[] = {V_DAGGER, V_STAFF};
    const int *skill = (h->flags & CF_WARRIOR) ? fighter : mage;
    int b = best(h, skill, 2);

    if (h->raised[skill[0]] == h->raised[skill[1]] && h->held == skill[1]) b = skill[1];
    return b;
}

int starter_gear(const struct starter_hero *h, int tier, struct starter_piece piece[STARTER_PIECES]) {
    static const struct {
        int slot;
        const char *base;
    } jewel[] = {{WN_RRING, "plain_gold_ring"}, {WN_LRING, "plain_gold_ring"}, {WN_NECK, "amulet"}, {WN_EARRINGS, "copper_earrings"}, {WN_BELT, "belt"}, {WN_FEET, "boots"}},
      metal[] = {{WN_BODY, "armor"}, {WN_LEGS, "leggings"}, {WN_ARMS, "sleeves"}, {WN_HEAD, "helmet"}};
    const struct starter_tier *t = starter_tier + tier;
    int n, cnt = 0, w = weapon(h), caster = starter_caster(h);
    int stat[ARRAYSIZE(jewel)];

    bzero(piece, sizeof(piece[0]) * STARTER_PIECES);

    if (caster) {
        stat[0] = spell(h);
        stat[1] = V_MAGICSHIELD;
        stat[3] = V_MANA;
        stat[5] = V_INT;
    } else {
        stat[0] = V_ATTACK;
        stat[1] = V_PARRY;
        stat[3] = w;
        stat[5] = V_STR;
    }
    stat[2] = V_IMMUNITY;
    stat[4] = V_HP;

    for (n = 0; t->bonus && n < ARRAYSIZE(jewel); n++) {
        piece[cnt].slot = jewel[n].slot;
        snprintf(piece[cnt].base, sizeof(piece[cnt].base), "%s", jewel[n].base);
        piece[cnt].stat = h->raised[stat[n]] ? stat[n] : caster ? V_WIS
                                                                : V_AGI; // a skill he didn't choose would do nothing
        piece[cnt].bonus = t->bonus;
        cnt++;
    }

    if (t->metal && h->raised[w]) {
        static const struct {
            int skill;
            const char *base;
        } kind[] = {{V_SWORD, "sword"}, {V_TWOHAND, "twohanded"}, {V_DAGGER, "dagger"}, {V_STAFF, "staff"}};

        for (n = 0; kind[n].skill != w; n++);
        piece[cnt].slot = WN_RHAND;
        snprintf(piece[cnt].base, sizeof(piece[cnt].base), "%s%dq%d", kind[n].base, min(WEAPON_BEST, h->raised[w] / 10 + 1), t->metal);
        cnt++;
    }

    // mages wear cloth, and there is only one kind of it
    for (n = 0; t->metal && (h->flags & CF_WARRIOR) && n < ARRAYSIZE(metal); n++) {
        piece[cnt].slot = metal[n].slot;
        snprintf(piece[cnt].base, sizeof(piece[cnt].base), "%s1q%d", metal[n].base, t->metal);
        cnt++;
    }
    return cnt;
}

int starter_things(const struct starter_hero *h, int tier, char thing[STARTER_THINGS][40]) {
    const struct starter_tier *t = starter_tier + tier;
    int n, cnt = 0, mana = 0;

    if (h->flags & CF_MAGE) mana = starter_caster(h) ? (t->potions + 1) / 2 : t->potions / 2;
    for (n = 0; n < t->potions; n++) snprintf(thing[cnt++], sizeof(thing[0]), "%s_potion%d", n < mana ? "mana" : "healing", t->size);
    if (t->recall) snprintf(thing[cnt++], sizeof(thing[0]), "recall_scroll%d", t->recall);
    return cnt;
}

// What orbs would have wanted for its one bonus, so that orbs, silver and gold
// work on it. Exactly 100%: what is found has 110%, and +5 would give 6.
static void strength(struct item *in) {
    int n;

    for (n = in->complexity = 0; n < MAXMOD; n++)
        if (in->mod_value[n] > 0 && is_gear_stat(in->mod_index[n])) in->complexity += in->mod_value[n] * (in->mod_value[n] + 1) * 125;
    in->quality = in->complexity;
}

void starter_mark(struct item *in, unsigned int account) {
    if (account) bond_item(in, account);
    in->flags |= IF_GIFT;
    in->value = 0;
    in->quality = in->complexity = 0;
    if (in->driver == IDR_POTION) in->drdata[0] = 0; // no empty flask to sell
    if (!(in->flags & IF_WEAR) || in->driver) { // the torch is used up, no gear
        in->flags |= IF_NOENHANCE;
        return;
    }
    in->ID = IID_STARTER_GIFT;
    strength(in);
}

void starter_convert(struct item *in) {
    if (in->ID != IID_STARTER_GIFT || !(in->flags & IF_NOENHANCE)) return;
    in->flags &= ~IF_NOENHANCE;
    in->flags |= IF_GIFT;
    strength(in);
}

int starter_is_gift(const struct item *in) {
    return in->ID == IID_STARTER_GIFT;
}

// what armor or weapon gives, and the bonuses on it
static void worth(const struct item *in, int *base, int *bonus) {
    int n;

    for (n = *base = *bonus = 0; n < MAXMOD; n++) {
        if (in->mod_value[n] <= 0 || in->mod_index[n] < 0) continue;
        switch (in->mod_index[n]) {
        case V_ARMOR:
        case V_WEAPON:
            *base += in->mod_value[n];
            break;
        case V_LIGHT:
        case V_SPEED:
        case V_DEMON:
        case V_COLD:
            break;
        default:
            *bonus += in->mod_value[n];
            break;
        }
    }
}

int starter_as_good(const struct item *worn, const struct item *gift) {
    int base1, bonus1, base2, bonus2;

    worth(worn, &base1, &bonus1);
    worth(gift, &base2, &bonus2);
    return bonus1 >= bonus2 && base1 >= base2;
}

int starter_may_replace(const struct item *worn, const struct item *gift) {
    int base, bonus;

    if (starter_is_gift(worn)) return 1;
    if (worn->driver || worn->ID) return 0;
    if ((worn->flags & IF_WEAPON) != (gift->flags & IF_WEAPON)) return 0;
    worth(worn, &base, &bonus);
    return !bonus && starter_as_good(gift, worn);
}
