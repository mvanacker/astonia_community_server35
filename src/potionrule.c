/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * What comes out of a flask, see potionrule.h.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "tool.h"
#include "error.h"
#include "log.h"
#include "potionrule.h"

const char *const potion_ingredient[POTION_TYPES] = {
    "", "Adygalah", "Bhalkissa", "Chrysado", "Domari", "Elithah", "Firuba", "Ghethiye",
    "Akond", "Barun", "Chylmoth", "Dizul", "Edyak", "Forud", "Ghestroz", "Hangot", "Ivnan",
    "Azmey", "Beelough", "Ciuba", "Dyelshi",
    "Fiery Stone", "Icy Stone", "Earth Stone", "Hell Stone"};

// flowers: wis int agi str life spirit endurance
const struct potion_recipe potion_recipe[] = {
    {"Sword, Attack and Parry", {1, 1, 2, 1, 0, 0, 0}, {V_SWORD, V_ATTACK, V_PARRY}, 4, 10},
    {"Two-Handed, Attack and Parry", {1, 1, 1, 2, 0, 0, 0}, {V_TWOHAND, V_ATTACK, V_PARRY}, 4, 10},
    {"Attack, Parry and Immunity", {0, 0, 1, 2, 1, 1, 0}, {V_ATTACK, V_PARRY, V_IMMUNITY}, 4, 10},
    {"Lightning, Shield and Immunity", {0, 1, 0, 1, 2, 1, 0}, {V_FLASH, V_MAGICSHIELD, V_IMMUNITY}, 4, 10},
    {"Fire, Shield and Immunity", {0, 0, 0, 2, 2, 1, 0}, {V_FIRE, V_MAGICSHIELD, V_IMMUNITY}, 4, 10},
    {"Lightning, Shield and Pulse", {0, 1, 0, 0, 2, 1, 1}, {V_FLASH, V_MAGICSHIELD, V_PULSE}, 4, 10},
    {"Fire, Shield and Pulse", {0, 0, 0, 1, 2, 1, 1}, {V_FIRE, V_MAGICSHIELD, V_PULSE}, 4, 10},
    {"Lightning, Immunity and Pulse", {0, 1, 0, 2, 0, 1, 1}, {V_FLASH, V_IMMUNITY, V_PULSE}, 4, 10},
    {"Fire, Immunity and Pulse", {0, 0, 0, 3, 0, 1, 1}, {V_FIRE, V_IMMUNITY, V_PULSE}, 4, 10},
    {"Attack and Parry", {1, 1, 1, 1, 0, 0, 0}, {V_ATTACK, V_PARRY, -1}, 3, 8},
    {"Lightning and Immunity", {0, 1, 0, 1, 1, 1, 0}, {V_FLASH, V_IMMUNITY, -1}, 3, 8},
    {"Fire and Immunity", {0, 0, 0, 2, 1, 1, 0}, {V_FIRE, V_IMMUNITY, -1}, 3, 8},
    {"Shield and Immunity", {0, 0, 0, 1, 2, 1, 0}, {V_MAGICSHIELD, V_IMMUNITY, -1}, 3, 10},
    {"Dagger and Lightning", {0, 0, 1, 0, 1, 1, 1}, {V_DAGGER, V_FLASH, -1}, 3, 8},
    {"Dagger and Fire", {0, 0, 1, 1, 0, 1, 1}, {V_DAGGER, V_FIRE, -1}, 3, 8},
    {"Staff and Lightning", {0, 0, 1, 1, 1, 1, 0}, {V_STAFF, V_FLASH, -1}, 3, 8},
    {"Staff and Fire", {0, 0, 1, 2, 0, 1, 0}, {V_STAFF, V_FIRE, -1}, 3, 8},
    {"Pulse", {0, 0, 0, 2, 0, 0, 1}, {V_PULSE, -1, -1}, 2, 3},
    {"Dagger", {0, 0, 2, 0, 0, 0, 1}, {V_DAGGER, -1, -1}, 2, 3}, // 3.5 wanted the same for Speed, which never came out
    {"Staff", {0, 0, 1, 1, 0, 0, 1}, {V_STAFF, -1, -1}, 2, 3},
    {"Sword", {0, 0, 2, 1, 0, 0, 0}, {V_SWORD, -1, -1}, 2, 3},
    {"Two-Handed", {0, 0, 1, 2, 0, 0, 0}, {V_TWOHAND, -1, -1}, 2, 3},
    {"Attack", {0, 1, 1, 1, 0, 0, 0}, {V_ATTACK, -1, -1}, 2, 3},
    {"Parry", {1, 0, 1, 1, 0, 0, 0}, {V_PARRY, -1, -1}, 2, 3},
    {"Perception", {0, 2, 0, 0, 0, 0, 1}, {V_PERCEPT, -1, -1}, 2, 3},
    {"Stealth", {0, 2, 1, 0, 0, 0, 0}, {V_STEALTH, -1, -1}, 2, 3},
    {"Freeze", {0, 0, 1, 0, 0, 1, 1}, {V_FREEZE, -1, -1}, 2, 3},
    {"Magic Shield", {0, 0, 0, 0, 2, 1, 0}, {V_MAGICSHIELD, -1, -1}, 2, 3},
    {"Lightning", {0, 1, 0, 0, 1, 1, 0}, {V_FLASH, -1, -1}, 2, 3},
    {"Fire", {0, 0, 0, 1, 1, 1, 0}, {V_FIRE, -1, -1}, 2, 3},
    {"Immunity", {0, 0, 0, 2, 0, 1, 0}, {V_IMMUNITY, -1, -1}, 2, 3},
    {"Warcry", {0, 1, 0, 1, 0, 0, 1}, {V_WARCRY, -1, -1}, 2, 3},
    {"Tactics", {1, 1, 1, 0, 0, 0, 0}, {V_TACTICS, -1, -1}, 2, 3},
    {"Surround Hit", {0, 1, 2, 0, 0, 0, 0}, {V_SURROUND, -1, -1}, 2, 3},
    {"Bartering", {1, 2, 0, 0, 0, 0, 0}, {V_BARTER, -1, -1}, 2, 3},
    {"Bless", {1, 1, 0, 0, 0, 1, 0}, {V_BLESS, -1, -1}, 2, 3},
    {"Heal", {1, 1, 0, 0, 1, 0, 0}, {V_HEAL, -1, -1}, 2, 3},
    {"Duration", {0, 0, 0, 0, 1, 2, 0}, {V_DURATION, -1, -1}, 2, 3},
    {"Rage", {0, 0, 0, 2, 1, 0, 0}, {V_RAGE, -1, -1}, 2, 3},
};
const int potion_recipes = ARRAYSIZE(potion_recipe);

int potion_find(const unsigned char *n) {
    int r;

    for (r = 0; r < potion_recipes; r++)
        if (!memcmp(potion_recipe[r].flower, n + 1, POTION_FLOWERS)) return r;
    return -1;
}

// 0: nothing special, 1: a good time, 2: a better one, 3: the best
static int blessed(const struct potion_sky *s) {
    if (s->solstice || (s->fullmoon && s->skill >= 25)) return 3;
    if (s->equinox || (s->fullmoon && s->skill >= 15)) return 2;
    if (s->fullmoon || s->skill >= 10) return 1;
    return 0;
}

int potion_power(const unsigned char *n, const struct potion_sky *sky) {
    // two neighbours, one each
    static const unsigned char pair[POTION_MUSHROOMS - 1][3] = {{10, 12, 16}, {16, 20, 24}, {20, 26, 32}, {24, 32, 40}, {28, 38, 48}, {32, 44, 56}, {36, 50, 64}, {40, 56, 72}};
    const unsigned char *m = n + POTION_MUSHROOM;
    int k, cnt = 0, stone = 0, when = blessed(sky), good, bad = 0;

    for (k = 0; k < POTION_MUSHROOMS; k++) cnt += m[k];
    for (k = POTION_STONE; k < POTION_TYPES; k++) stone += n[k];

    if (cnt == 2 && (when || stone)) {
        for (k = 0; k < POTION_MUSHROOMS - 1; k++)
            if (m[k] == 1 && m[k + 1] == 1) return pair[k][max(0, when - 1)];
    }

    if (when) good = 1 << when;
    else good = sky->hour == 12;
    if (sky->hour == 0) bad = 1;
    if (sky->newmoon) bad = 2;

    for (k = POTION_MUSHROOMS - 1; k >= 0 && !m[k]; k--);
    if (k < 0) return -1;
    if (k > 1) return 4 + 4 * k + good - bad;
    return max(2, 6 + 2 * k + good - bad);
}

int potion_duration(const unsigned char *n, double *divi) {
    static const struct {
        int type, minutes;
        double divi;
    } berry[] = {{17, 60, 1.75}, {20, 30, 1.5}, {19, 20, 1.25}, {18, 10, 1.0}};
    int k;

    for (k = 0; k < (int)ARRAYSIZE(berry); k++) {
        if (!n[berry[k].type]) continue;
        *divi = berry[k].divi;
        return berry[k].minutes;
    }
    return -1;
}

int potion_mix(const unsigned char *n, const struct potion_sky *sky, struct potion *p) {
    static const short base[POTION_FLOWERS] = {V_WIS, V_INT, V_AGI, V_STR, V_HP, V_MANA, V_ENDURANCE};
    double divi;
    int r, k, slot, cnt = 0, power, flag = 0;

    memset(p, 0, sizeof(*p));
    p->duration = potion_duration(n, &divi);
    power = potion_power(n, sky);
    if (p->duration < 1 || power < 1) return 0;

    power += n[21] * 4 + n[22] * 8 + n[24] * 12;
    power += (sky->skill >= 5 ? 2 : 0) + (sky->skill >= 10 ? 2 : 0) + (sky->skill >= 15 ? 4 : 0) + (sky->skill >= 25 ? 4 : 0);
    p->power = power;
    p->arch = n[21] || n[22] || n[24];

    for (k = 0; k < 3; k++) p->stat[k] = -1;
    for (k = 1; k <= POTION_FLOWERS; k++) cnt += n[k];

    if ((r = potion_find(n)) != -1) {
        for (k = 0; k < 3; k++) {
            if ((p->stat[k] = potion_recipe[r].stat[k]) == -1) continue;
            p->val[k] = power / divi / potion_recipe[r].divi;
        }
        flag = p->val[0];
        p->value = potion_recipe[r].value;
    } else { // everything else: a little of what each flower stands for, the first three
        for (k = slot = 0; k < POTION_FLOWERS && slot < 3; k++) {
            if (!n[k + 1]) continue;
            p->stat[slot] = base[k];
            if ((p->val[slot++] = power * n[k + 1] / divi / cnt / (k < 4 ? 4 : 2))) flag = 1;
        }
        p->value = 1;
    }
    p->value = p->value * power * 13 + 50;

    return flag != 0;
}

void potion_fill(struct item *in, const struct potion *p) {
    static const int sprite[] = {50213, 50214, 50253};
    static const char *const text[] = {"A small flask containing a magical liquid.", "A flask containing a magical liquid.", "A big flask containing a magical liquid."};
    int k, size = max(1, min(3, in->drdata[0]));

    for (k = 0; k < 3; k++) {
        in->mod_index[k] = p->stat[k];
        in->mod_value[k] = p->val[k];
    }
    in->drdata[2] = 1; // shaken
    in->drdata[3] = p->duration;
    in->value = p->value;
    in->needs_class = p->arch ? 8 : 0;
    in->sprite = sprite[size - 1];
    strcpy(in->name, "Magical Potion");
    strcpy(in->description, text[size - 1]);
}

void potion_empty(struct item *in) {
    static const int sprite[] = {10290, 10294, 10302};
    static const char *const text[] = {"A small flask made of glass.", "A flask made of glass.", "A big flask made of glass."};
    int size = in->drdata[0];

    if (size < 1 || size > 3) {
        elog("potion_empty(): %s of size %d", in->name, size);
        size = 1;
    }
    memset(in->drdata, 0, sizeof(in->drdata));
    memset(in->mod_index, 0, sizeof(in->mod_index));
    memset(in->mod_value, 0, sizeof(in->mod_value));
    in->drdata[0] = size;
    in->value = 10;
    in->needs_class = 0;
    in->sprite = sprite[size - 1];
    strcpy(in->name, "Empty Potion");
    strcpy(in->description, text[size - 1]);
}
