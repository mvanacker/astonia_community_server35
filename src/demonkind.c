/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Kinds of pentagram demons: the numbers and rules, see demonkind.h. Pure
 * functions, no world state.
 */

#include "server.h"
#include "demonkind.h"

// tools/builds/demons.py reads this table and the next: one line per entry
const struct demonkind_rule demonkind_rule[DEMONKINDS] = {
    // sprite, hp, mana, weapon, speed, attack, worth
    {DEMON_SPRITE, 100, 100, 0, 0, 100, 100}, // NONE
    {700, 35, 0, -200, 170, 100, 25}, // SMALL
    {701, 150, 0, 0, -100, 100, 160}, // BIG
    {702, 50, 160, 0, -50, 0, 95}, // CASTER
};

const struct demonkind_group demonkind_group[] = {
    {40, {DEMONKIND_SMALL, DEMONKIND_SMALL, DEMONKIND_SMALL}},
    {20, {DEMONKIND_BIG, DEMONKIND_NONE, DEMONKIND_NONE}},
    {25, {DEMONKIND_CASTER, DEMONKIND_NONE, DEMONKIND_NONE}},
    {15, {DEMONKIND_SMALL, DEMONKIND_SMALL, DEMONKIND_CASTER}},
};
const int demonkind_groups = sizeof(demonkind_group) / sizeof(demonkind_group[0]);

const struct demonkind_group *demonkind_pick(int roll) {
    int n;

    for (n = 0; n < demonkind_groups - 1; n++) {
        if (roll < demonkind_group[n].weight) break;
        roll -= demonkind_group[n].weight;
    }
    return demonkind_group + n;
}

static int percent(int value, int per) {
    return (value * per + 50) / 100;
}

void demonkind_values(int kind, short *value) {
    const struct demonkind_rule *r;

    if (kind <= DEMONKIND_NONE || kind >= DEMONKINDS) return;
    r = demonkind_rule + kind;

    value[V_HP] = max(3, percent(value[V_HP], r->hp));
    value[V_MANA] = percent(value[V_MANA], r->mana);
    if (!r->mana) value[V_FIRE] = 0;
    value[V_ATTACK] = percent(value[V_ATTACK], r->attack);
    value[V_WEAPON] += r->weapon;
    value[V_SPEED] += r->speed;
    value[V_SPEEDSKILL] = 0;
}

int demonkind_worth(int kind, int score) {
    if (kind <= DEMONKIND_NONE || kind >= DEMONKINDS || score < 1) return score;
    return max(1, percent(score, demonkind_rule[kind].worth));
}

int demonkind_is_sprite(int sprite) {
    int n;

    for (n = 0; n < DEMONKINDS; n++)
        if (demonkind_rule[n].sprite == sprite) return 1;
    return 0;
}

int demonkind_look(int sprite, int knows) {
    return !knows && demonkind_is_sprite(sprite) ? DEMON_SPRITE : sprite;
}

// bodies are 100000 + sprite * 1000 + frame, die_char() in death.c
int demonkind_look_body(int sprite, int knows) {
    int frame;

    if (knows || sprite < 100000) return sprite;
    frame = (sprite - 100000) % 1000;
    return 100000 + demonkind_look((sprite - 100000) / 1000, 0) * 1000 + frame;
}

int demonkind_smash(int blow, int level) {
    return blow * (250 + level * 2) / 100;
}

int demonkind_may_backoff(int *from, int now) {
    if (*from && now - *from < CASTER_BACKOFF) return 1;
    if (*from && now - *from < CASTER_BACKOFF + CASTER_STAND) return 0;
    *from = now;
    return 1;
}
