/*
 * Unit test for src/demonkind.c and demonkind_hook.c: which groups a
 * pentagram calls, what a group pays and has in hit points against one of
 * 3.5's demons at every level, the kill exp of Astonia 3, the switch, when a death counts for a mission, retreats
 * of casters and what clients are shown. Characters are stubbed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "drdata.h"
#include "demonkind.h"
#include "drvlib.h"
#include "death.h"
#include "tool.h"

#undef calloc

static int failures = 0, checks = 0;

static void expect(const char *what, long got, long want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %ld, want %ld\n", what, got, want);
    failures++;
}

static void within(const char *what, double got, double lo, double hi) {
    checks++;
    if (got >= lo && got <= hi) return;
    printf("FAIL %s: got %.3f, want %.2f to %.2f\n", what, got, lo, hi);
    failures++;
}

// the world
struct character *ch;
struct player **player;
int ticker;
int areaID = 4, online;

void tel(const char *event, const char *format, ...) {
}

int kill_score(int cn, int cc) {
    return demonkind_score(cn, ch[cn].level, ch[cc].level);
}
static struct demonkind_data data[16];
static int has[16];

void *set_data(int cn, int ID, int size) {
    has[cn] = 1;
    return data + cn;
}

void *get_data(int cn, int ID, int size) {
    return has[cn] ? data + cn : NULL;
}

void update_char(int cn) {
    int n;

    for (n = 0; n < V_MAX; n++) ch[cn].value[0][n] = ch[cn].value[1][n];
}

void set_sector(int x, int y) {
}

int create_item(char *name) {
    return 0;
}

int create_special_item_any(int tier, int maxchance, int level) {
    return 0;
}

void player_reset_map_cache(int nr) {
}

// the template of a level, about as in zones/4/pents.chr
static void template(int level, short *value) {
    memset(value, 0, sizeof(short) * V_MAX);
    value[V_HP] = 10 + max(0, level - 17) * 20 / 21;
    value[V_MANA] = 10 + max(0, level - 17) * 15 / 21;
    value[V_ATTACK] = value[V_PARRY] = value[V_FIRE] = value[V_IMMUNITY] = 5 + (level - 7) * 45 / 31;
    value[V_ARMOR] = 0; // plus 440 of the armor spell they all wear
    value[V_SPEEDSKILL] = 2 + (level - 7) * 22 / 31;
}

int main(void) {
    short value[V_MAX], old[V_MAX];
    int roll, n, k, level, from, may, seen[DEMONKINDS] = {0};
    int cn[DEMONKIND_GROUP] = {1, 2, 3, 4, 5};
    double heads, exp, hp, mana;
    const struct demonkind_group *g;
    static const int v3[][2] = {{1, 50}, {45, 50}, {46, 48}, {49, 40}, {50, 38}, {53, 30}, {54, 20}, {55, 10}, {56, 0}, {90, 0}};

    ch = calloc(16, sizeof(struct character));
    player = calloc(16, sizeof(struct player *));

    // the groups
    for (n = roll = 0; n < demonkind_groups; n++) {
        roll += demonkind_group[n].weight;
        for (k = 0; k < DEMONKIND_GROUP; k++) seen[demonkind_group[n].kind[k]]++;
    }
    expect("weights add up to 100", roll, 100);
    expect("no pentagram calls a lord", seen[DEMONKIND_LORD], 0);
    for (k = 1; k < DEMONKIND_ICE; k++) expect("every kind comes", seen[k] > 0, 1);
    expect("first roll", demonkind_pick(0) == demonkind_group, 1);
    expect("last roll", demonkind_pick(99) == demonkind_group + demonkind_groups - 1, 1);

    // "/pents group": off until a god uses it, and off again with 0
    expect("no group is chosen", demonkind_chosen() == NULL, 1);
    expect("nor a level", demonkind_chosen_template(7), -1);
    for (n = 1; n <= demonkind_groups; n++) expect("a chosen group", demonkind_choose(n, 0) && demonkind_chosen() == demonkind_group + n - 1, 1);
    expect("without a level that is rolled", demonkind_chosen_template(7), -1);
    expect("no group after the last", demonkind_choose(demonkind_groups + 1, 0), 0);
    expect("none before the first", demonkind_choose(-1, 0), 0);
    expect("and the choice stays", demonkind_chosen() == demonkind_group + demonkind_groups - 1, 1);
    demonkind_choose(1, 20);
    expect("level 20 is penter15 at a pentagram of level 7", demonkind_chosen_template(7), 15);
    demonkind_choose(1, 19);
    expect("level 19 is penter14", demonkind_chosen_template(7), 14);
    expect("another pentagram has no such demons", demonkind_chosen_template(6), -1);
    demonkind_choose(0, 20);
    expect("0 is as rolled", demonkind_chosen() == NULL && demonkind_chosen_template(7) == -1, 1);

    // more for a party
    expect("nobody brings more alone", demonkind_more(1, 0) + demonkind_more(0, 0), 0);
    for (n = 2; n <= 6; n++) {
        static const int more[] = PARTY_MORE;
        int total = 0;

        for (roll = 0; roll < 100; roll++) total += demonkind_more(n, roll);
        expect("groups on top in a hundred touches", total, more[n - 2]);
        if (n > 2) expect("more members, more demons", more[n - 2] >= more[n - 3], 1);
    }
    expect("more than six count as six", demonkind_more(9, 0), demonkind_more(6, 0));

    // what a pentagram calls on average, against one demon of 3.5
    for (level = 7; level <= 38; level++) {
        template(level, old);
        heads = exp = hp = mana = 0;
        for (roll = 0; roll < 100; roll++) {
            g = demonkind_pick(roll);
            for (n = 0; n < DEMONKIND_GROUP; n++) {
                if (g->kind[n] == DEMONKIND_NONE) continue;
                template(level, value);
                demonkind_values(g->kind[n], value);
                heads++;
                exp += demonkind_exp(g->kind[n], level, level);
                hp += value[V_HP];
                mana += value[V_MANA];

                expect("no armor under the armor spell", value[V_ARMOR], -440);
                expect("has hit points", value[V_HP] >= 3, 1);
                expect("only casters have fire", value[V_FIRE] > 0, g->kind[n] == DEMONKIND_CASTER);
                expect("and mana", value[V_MANA] >= 6, g->kind[n] == DEMONKIND_CASTER);
                expect("Immunity stays", value[V_IMMUNITY], old[V_IMMUNITY]);
            }
        }
        within("exp of a pentagram", exp / 100 / level, 2.5, 3.0); // the exp per hour is in tools/builds
        within("hit points of a pentagram", hp / 100 / old[V_HP], 1.3, 1.6);
        within("mana for fireballs", mana / 100 / old[V_MANA], 0.3, 1.0);
        // pentagrams, 32 demons from the map, maxchars (server.c), those kept for players. In fire and ice there is room for what parties call, in earth
        // one pentagram in ten or so waits for a touch (MORE_IDLE)
        within("characters in the earth pentagrams", heads / 100 * 652 + 32, 1900, TOTAL_MAXCHARS - DENSE_RESERVE);
        within("characters in the fire pentagrams", heads / 100 * 535 + 32, 1500, 2016 - DENSE_RESERVE - 256);
        within("characters in the ice pentagrams", heads / 100 * 486 + 32, 1400, 1856 - DENSE_RESERVE - 256);
        within("characters in Hell, 8 bosses on the map", heads / 100 * 202 + 8, 500, 1024 - DENSE_RESERVE - 256);
    }

    // kill exp of Astonia 3 by the killer's level, death.c there
    for (n = 0; n < (int)ARRAYSIZE(v3); n++) expect("kill exp of a level 50 demon", demonkind_exp(DEMONKIND_SMALL, 50, v3[n][0]), v3[n][1]);
    expect("the big one pays for three", demonkind_exp(DEMONKIND_BIG, 50, 50), 114);
    expect("nothing for nobody", demonkind_exp(DEMONKIND_BIG, 50, 0), 0);
    expect("tiers of Astonia 3", demonkind_tier(7) == 1 && demonkind_tier(10) == 2 && demonkind_tier(16) == 2 && demonkind_tier(17) == 3 && demonkind_tier(65) == 9 && demonkind_tier(66) == 10 && demonkind_tier(102) == 10, 1);
    expect("demon armor by area", demonkind_gear(38) * 100 + demonkind_gear(70) * 10 + demonkind_gear(71), 123);

    // the kinds against each other
    expect("the small one is much faster", demonkind_rule[DEMONKIND_SMALL].speed - demonkind_rule[DEMONKIND_BIG].speed > 200, 1);
    expect("the big one is slow", demonkind_rule[DEMONKIND_BIG].speed < 0, 1);
    template(20, value);
    template(20, old);
    demonkind_values(DEMONKIND_NONE, value);
    expect("3.5's demon is not changed", memcmp(value, old, sizeof(value)), 0);

    // the heavy blow, 3.4 hp for an ordinary one at level 7, 3.9 at 38
    within("a heavy blow at level 7", demonkind_smash(3430, 7) / 1000.0, 7, 11);
    within("a heavy blow at level 38", demonkind_smash(3940, 38) / 1000.0, 11, 17);
    expect("time for two steps of a heavy warrior, 14 ticks each, and half a second to see it", SMASH_TICKS >= 2 * 14 + 12, 1);
    expect("it ends before the next", SMASH_PAUSE > SMASH_TICKS, 1);

    // a caster backs off for a while, then he can be caught
    for (n = may = from = 0; n < 10 * (CASTER_BACKOFF + CASTER_STAND); n++) may += demonkind_may_backoff(&from, 1000 + n);
    expect("backs off part of the time", may, 10 * CASTER_BACKOFF);

    // on characters: a group counts once, with its last
    for (n = 1; n < 8; n++) {
        ch[n].flags = CF_USED;
        ch[n].driver = CDR_PENTER;
        ch[n].serial = 100 + n;
        template(20, ch[n].value[1]);
        ch[n].level = 20;
        ch[n].class = 66;
        ch[n].sprite = DEMON_SPRITE;
    }
    expect("3.5's demon counts", demonkind_counts(6), 1);
    expect("and pays its level", demonkind_score(6, 20, 30), 20);
    for (n = 0; n < 5; n++) demonkind_make(cn[n], DEMONKIND_SMALL);
    demonkind_mates(cn, 5);
    ch[4].flags = ch[5].flags = 0; // two are dead already
    expect("sprite", ch[1].sprite, 700);
    expect("pays as in Astonia 3", demonkind_score(1, 20, 20), 15);
    expect("level and class stay, for missions and first kills", ch[1].level * 1000 + ch[1].class, 20066);
    expect("full hit points", ch[1].hp, ch[1].value[1][V_HP] * POWERSCALE);
    n = ch[1].value[1][V_HP];
    demonkind_make(1, DEMONKIND_SMALL);
    expect("made only once", ch[1].value[1][V_HP], n);
    ch[2].flags |= CF_DEAD;
    expect("the first doesn't count", demonkind_counts(2), 0);
    ch[2].flags = 0;
    ch[1].flags |= CF_DEAD;
    expect("the second doesn't either", demonkind_counts(1), 0);
    ch[1].serial = 999; // somebody else by now
    ch[1].flags = CF_USED;
    ch[3].flags |= CF_DEAD;
    expect("the last one does", demonkind_counts(3), 1);

    // the caster of the ice: no fire, so he keeps his spells and his looks
    ch[7].sprite = 39;
    ch[7].value[1][V_FIRE] = 0;
    ch[7].value[1][V_FREEZE] = 20;
    demonkind_make(7, DEMONKIND_CASTER);
    expect("ice caster", demonkind_of(7), DEMONKIND_ICE);
    expect("looks like it", ch[7].sprite, 708);
    expect("keeps his spells", ch[7].value[1][V_FREEZE], 20);

    // Hell: fire and ice, so a caster casts both; the boss is a big one with more health
    ch[6].sprite = HELL_DEMON_SPRITE;
    ch[6].value[1][V_HP] = 110;
    ch[6].value[1][V_FREEZE] = 20;
    has[6] = 0;
    memset(data + 6, 0, sizeof(data[6]));
    demonkind_boss(6);
    expect("a boss is a big one", demonkind_of(6) * 1000 + ch[6].sprite, DEMONKIND_BIG * 1000 + 713);
    expect("with three times the health", ch[6].value[1][V_HP], (110 * 147 + 50) / 100 * 3);
    expect("all of it", ch[6].hp, ch[6].value[0][V_HP] * POWERSCALE);
    ch[7].sprite = HELL_DEMON_SPRITE;
    ch[7].value[1][V_FIRE] = ch[7].value[1][V_FREEZE] = 20;
    memset(data + 7, 0, sizeof(data[7]));
    demonkind_make(7, DEMONKIND_CASTER);
    expect("Hell's caster is the common one", demonkind_of(7) * 1000 + ch[7].sprite, DEMONKIND_CASTER * 1000 + 714);
    expect("with both", ch[7].value[1][V_FIRE] && ch[7].value[1][V_FREEZE], 1);

    // the switch
    expect("on in the earth pentagrams", pents_dense_here(), 1);
    areaID = 3;
    expect("not in Aston", pents_dense_here(), 0);
    areaID = HELL_AREA;
    expect("on in Hell", pents_dense_here(), 1);
    for (n = k = 0; n < 60; n++) k += pent_area(n);
    expect("four pentagram areas", k, 4);
    areaID = 9;
    pents_dense = 0;
    expect("off", pents_dense_here(), 0);

    // what clients are shown
    for (k = 0; k < 9; k++) {
        static const int classic[] = {27, 157, 39};
        int old = classic[k / 3];

        n = demonkind_sprite(old, k % 3 + 1);
        expect("sprite of the kind", n, 700 + k);
        if (k < 3) expect("as in the table", demonkind_rule[k + 1].sprite, n);
        expect("a client that can't draw it gets the demon", demonkind_look(n, 0), old);
        expect("one that can gets the kind", demonkind_look(n, 1), n);
        expect("body", demonkind_look_body(100000 + n * 1000 + 351, 0), 100000 + old * 1000 + 351);
        expect("body of the kind", demonkind_look_body(100000 + n * 1000 + 351, 1), 100000 + n * 1000 + 351);
    }
    expect("3.5's demon keeps its sprite", demonkind_sprite(157, DEMONKIND_NONE), 157);
    expect("others have no kinds", demonkind_sprite(121, DEMONKIND_BIG), 121);
    // the lords have a sprite of their own, for clients that know them
    for (k = 0; k < 3; k++) {
        static const int classic[] = {27, 157, 39};
        int old = classic[k], body = 100000 + (709 + k) * 1000 + 351;

        n = demonkind_sprite(old, DEMONKIND_LORD);
        expect("sprite of the lord", n, 709 + k);
        expect("a client without kinds gets the demon", demonkind_look(n, 0), old);
        expect("so does one that knows the kinds only", demonkind_look(n, KNOWS_KINDS), old);
        expect("one that knows the lords gets him", demonkind_look(n, KNOWS_LORDS), n);
        expect("and still the kinds", demonkind_look(700 + k * 3, KNOWS_LORDS), 700 + k * 3);
        expect("his body without kinds", demonkind_look_body(body, 0), 100000 + old * 1000 + 351);
        expect("his body with the kinds only", demonkind_look_body(body, KNOWS_KINDS), 100000 + old * 1000 + 351);
        expect("his body with the lords", demonkind_look_body(body, KNOWS_LORDS), body);
        expect("he is a demon of the pentagrams", demonkind_is_sprite(n), 1);
    }
    // Hell: who doesn't know it, but the kinds, is shown those of fire; 3.5's clients have Astonia 3's demon
    for (k = 0; k < 4; k++) {
        static const int kind[] = {DEMONKIND_SMALL, DEMONKIND_BIG, DEMONKIND_CASTER, DEMONKIND_LORD};

        n = demonkind_sprite(HELL_DEMON_SPRITE, kind[k]);
        expect("sprite in Hell", n, 712 + k);
        expect("without kinds", demonkind_look(n, 0), 361);
        expect("with kinds only", demonkind_look(n, KNOWS_KINDS), k < 3 ? 703 + k : 157);
        expect("with lords", demonkind_look(n, KNOWS_LORDS), k < 3 ? 703 + k : 710);
        expect("with Hell", demonkind_look(n, KNOWS_HELL), n);
        expect("body", demonkind_look_body(100000 + n * 1000 + 351, KNOWS_LORDS), 100000 + (k < 3 ? 703 + k : 710) * 1000 + 351);
        expect("a demon of the pentagrams", demonkind_is_sprite(n), 1);
    }
    expect("without dense pents", demonkind_look(361, 0) * 1000000 + demonkind_look(361, KNOWS_LORDS) * 1000 + demonkind_look(361, KNOWS_HELL), 361157361);
    expect("who knows Hell knows the others", demonkind_look(705, KNOWS_HELL) * 1000 + demonkind_look(711, KNOWS_HELL), 705711);
    expect("the next number is nobody's", demonkind_look(716, 0) + demonkind_is_sprite(716), 716);
    for (n = 726; n <= 732; n++) { // of the mine
        expect("the crypt's are not enough", demonkind_look(n, KNOWS_ELITES_2) < 500, 1);
        expect("the mine's", demonkind_look(n, KNOWS_MINE), n);
        expect("no demon", demonkind_is_sprite(n), 0);
    }
    for (n = 733; n <= 741; n++) { // of the robbers' den
        expect("the mine's are not enough", demonkind_look(n, KNOWS_MINE) < 500, 1);
        expect("the den's", demonkind_look(n, KNOWS_DEN), n);
        expect("no demon", demonkind_is_sprite(n), 0);
    }
    expect("the next number is free", demonkind_look(742, 0), 742);
    for (n = ELITE_SPRITE; n < ELITE_SPRITE + 6; n++) { // the crypt's elites
        expect("an old client sees a skeleton", demonkind_look(n, KNOWS_LORDS) == 299 || demonkind_look(n, KNOWS_LORDS) == 8, 1);
        expect("knight and mages first", demonkind_look(n, KNOWS_ELITES) == n, n < ELITE_SPRITE + 4);
        expect("then all of them", demonkind_look(n, KNOWS_ELITES_2), n);
    }
    expect("others keep their sprite", demonkind_look(121, 0), 121);
    expect("items keep theirs", demonkind_look_body(13700, 0), 13700);
    expect("other bodies keep theirs", demonkind_look_body(100000 + 121 * 1000 + 343, 0), 221343);

    printf("demon kinds: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
