/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Kinds of pentagram demons: the numbers and rules, see demonkind.h. Pure
 * functions, no world state.
 */

#include "server.h"
#include "demonkind.h"
#include "party.h"

// tools/builds/demons.py reads this table and the next: one line per entry
const struct demonkind_rule demonkind_rule[DEMONKINDS] = {
    // sprite, hp, mana, armor, weapon, speed, attack, worth; armor -440: none, they all have armor_spell_med
    {DEMON_SPRITE, 100, 100, 0, 0, 0, 100, 100}, // NONE
    {700, 40, 0, -440, -200, 170, 100, 100}, // SMALL
    {701, 147, 0, -440, 0, -100, 100, 300}, // BIG
    {702, 40, 160, -440, 0, -50, 0, 100}, // CASTER
    {0, 40, 100, -440, 0, 0, 100, 100}, // ICE
    {0, 100, 100, -440, 0, 0, 100, 100}, // LORD, his health comes on top: mission.h
};

const struct demonkind_group demonkind_group[] = {
    {40, {DEMONKIND_SMALL, DEMONKIND_SMALL, DEMONKIND_SMALL, DEMONKIND_NONE, DEMONKIND_NONE}},
    {25, {DEMONKIND_SMALL, DEMONKIND_SMALL, DEMONKIND_CASTER, DEMONKIND_NONE, DEMONKIND_NONE}},
    {25, {DEMONKIND_BIG, DEMONKIND_SMALL, DEMONKIND_NONE, DEMONKIND_NONE, DEMONKIND_NONE}},
    {10, {DEMONKIND_SMALL, DEMONKIND_SMALL, DEMONKIND_SMALL, DEMONKIND_SMALL, DEMONKIND_SMALL}},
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

int demonkind_more(int members, int roll) {
    static const int more[PARTY_MAX - 1] = PARTY_MORE;
    int percent;

    if (members < 2) return 0;
    percent = more[min(members, PARTY_MAX) - 2];
    return percent / 100 + (roll < percent % 100);
}

static int chosen_group = 0, chosen_level = 0;

int demonkind_choose(int group, int level) {
    if (group < 0 || group > demonkind_groups || level < 0) return 0;

    chosen_group = group;
    chosen_level = group ? level : 0;
    return 1;
}

const struct demonkind_group *demonkind_chosen(void) {
    return chosen_group ? demonkind_group + chosen_group - 1 : NULL;
}

int demonkind_chosen_template(int pentagram) {
    int nr = chosen_level - PENTER_LEVEL;

    return chosen_level && nr / 2 == pentagram ? nr : -1;
}

int pent_area(int area) {
    return area == 4 || area == 7 || area == 9 || area == HELL_AREA;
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
    value[V_ARMOR] += r->armor;
    value[V_WEAPON] += r->weapon;
    value[V_SPEED] += r->speed;
    if (kind != DEMONKIND_ICE) value[V_SPEEDSKILL] = 0;
}

// percent of the level for a killer 4 levels below the demon to 5 above him, from death.c of Astonia 3
static const int exp_percent[] = {95, 90, 85, 80, 75, 70, 65, 60, 40, 20};

int demonkind_exp(int kind, int level, int killer) {
    int diff = killer - level, per;

    if (level < 1 || killer < 1 || diff > 5) return 0;
    per = diff < -4 ? 100 : exp_percent[diff + 4];
    if (kind <= DEMONKIND_NONE || kind >= DEMONKINDS) kind = DEMONKIND_NONE;
    return max(1, percent((level * per + 99) / 100, demonkind_rule[kind].worth));
}

int demonkind_tier(int level) {
    return level < 10 ? 1 : min(10, (level - 10) / 7 + 2);
}

int demonkind_gear(int level) {
    return 1 + (level > 38) + (level > 70);
}

// 3.5's demons, in the order of the kinds' sprites: three for earth, three for fire, three for ice
// Hell's came later: its kinds and its lord have their numbers after those
static const int classic[] = {DEMON_SPRITE, FIRE_DEMON_SPRITE, ICE_DEMON_SPRITE};
#define FIRE 1 // place in classic[], whose looks stand in for Hell's

int demonkind_sprite(int sprite, int kind) {
    int n;

    if (kind == DEMONKIND_ICE) kind = DEMONKIND_CASTER;
    if (kind < DEMONKIND_SMALL || (kind > DEMONKIND_CASTER && kind != DEMONKIND_LORD)) return sprite;
    if (sprite == HELL_DEMON_SPRITE) return kind == DEMONKIND_LORD ? HELLLORD_SPRITE : HELLKIND_SPRITE + kind - DEMONKIND_SMALL;
    for (n = 0; n < 3; n++) {
        if (sprite != classic[n]) continue;
        return kind == DEMONKIND_LORD ? DEMONLORD_SPRITE + n : DEMONKIND_SPRITE + n * 3 + kind - DEMONKIND_SMALL;
    }
    return sprite;
}

int demonkind_is_sprite(int sprite) {
    return sprite == DEMON_SPRITE || (sprite >= DEMONKIND_SPRITE && sprite <= HELLLORD_SPRITE);
}

// What clients have to know for the elites and bosses of the random dungeons, and what the others
// get: 3.5's skeletons, its golems and a spider, its robbers
static const struct {
    int sprite, knows;
} elite[ELITE_SPRITES] = {
    {299, KNOWS_ELITES},
    {8, KNOWS_ELITES},
    {8, KNOWS_ELITES},
    {8, KNOWS_ELITES},
    {299, KNOWS_ELITES_2},
    {299, KNOWS_ELITES_2}, // 720
    {250, KNOWS_MINE},
    {190, KNOWS_MINE},
    {258, KNOWS_MINE},
    {226, KNOWS_MINE},
    {21, KNOWS_MINE},
    {247, KNOWS_MINE},
    {412, KNOWS_MINE}, // 726
    {212, KNOWS_DEN},
    {311, KNOWS_DEN},
    {324, KNOWS_DEN},
    {312, KNOWS_DEN},
    {211, KNOWS_DEN},
    {320, KNOWS_DEN},
    {321, KNOWS_DEN},
    {320, KNOWS_DEN},
    {10, KNOWS_DEN}, // 733
};

int demonkind_look(int sprite, int knows) {
    if (sprite == HELL_DEMON_SPRITE) return knows && knows < KNOWS_HELL ? FIRE_DEMON_SPRITE : sprite;
    if (sprite >= HELLKIND_SPRITE && sprite <= HELLLORD_SPRITE) {
        if (knows >= KNOWS_HELL) return sprite;
        if (!knows) return HELL_DEMON_SPRITE; // the community client has it
        return demonkind_look(sprite == HELLLORD_SPRITE ? DEMONLORD_SPRITE + FIRE : DEMONKIND_SPRITE + FIRE * 3 + sprite - HELLKIND_SPRITE, knows);
    }
    if (sprite >= ELITE_SPRITE && sprite < ELITE_SPRITE + ELITE_SPRITES)
        return knows >= elite[sprite - ELITE_SPRITE].knows ? sprite : elite[sprite - ELITE_SPRITE].sprite;
    if (sprite < DEMONKIND_SPRITE || sprite >= DEMONLORD_SPRITE + 3) return sprite;
    if (sprite >= DEMONLORD_SPRITE) return knows >= KNOWS_LORDS ? sprite : classic[sprite - DEMONLORD_SPRITE];
    return knows ? sprite : classic[(sprite - DEMONKIND_SPRITE) / 3];
}

// bodies are 100000 + sprite * 1000 + frame, die_char() in death.c
int demonkind_look_body(int sprite, int knows) {
    int frame;

    if (sprite < 100000) return sprite;
    frame = (sprite - 100000) % 1000;
    return 100000 + demonkind_look((sprite - 100000) / 1000, knows) * 1000 + frame;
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
