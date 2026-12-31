/*
 * Unit test for src/demonkind.c and demonkind_hook.c: which groups a
 * pentagram calls, what a group pays and has in hit points against one of
 * 3.5's demons at every level, when a death counts for a mission, retreats
 * of casters and what clients are shown. Characters are stubbed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "drdata.h"
#include "demonkind.h"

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

void player_reset_map_cache(int nr) {
}

// the template of a level, about as in zones/4/pents.chr
static void template(int level, short *value) {
    memset(value, 0, sizeof(short) * V_MAX);
    value[V_HP] = 10 + max(0, level - 17) * 20 / 21;
    value[V_MANA] = 10 + max(0, level - 17) * 15 / 21;
    value[V_ATTACK] = value[V_PARRY] = value[V_FIRE] = value[V_IMMUNITY] = 5 + (level - 7) * 45 / 31;
    value[V_SPEEDSKILL] = 2 + (level - 7) * 22 / 31;
}

int main(void) {
    short value[V_MAX], old[V_MAX];
    int roll, n, k, level, from, may, seen[DEMONKINDS] = {0};
    int cn[3] = {1, 2, 3};
    double heads, exp, hp, mana, all = 0;
    const struct demonkind_group *g;

    ch = calloc(16, sizeof(struct character));
    player = calloc(16, sizeof(struct player *));

    // the groups
    for (n = roll = 0; n < demonkind_groups; n++) {
        roll += demonkind_group[n].weight;
        for (k = 0; k < DEMONKIND_GROUP; k++) seen[demonkind_group[n].kind[k]]++;
    }
    expect("weights add up to 100", roll, 100);
    for (k = 1; k < DEMONKINDS; k++) expect("every kind comes", seen[k] > 0, 1);
    expect("first roll", demonkind_pick(0) == demonkind_group, 1);
    expect("last roll", demonkind_pick(99) == demonkind_group + demonkind_groups - 1, 1);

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
                exp += demonkind_worth(g->kind[n], level);
                hp += value[V_HP];
                mana += value[V_MANA];

                expect("has hit points", value[V_HP] >= 3, 1);
                expect("only casters have fire", value[V_FIRE] > 0, g->kind[n] == DEMONKIND_CASTER);
                expect("and mana", value[V_MANA] >= 6, g->kind[n] == DEMONKIND_CASTER);
                expect("Immunity stays", value[V_IMMUNITY], old[V_IMMUNITY]);
            }
        }
        within("exp of a pentagram", exp / 100 / level, 1.2, 1.45); // more than one demon, since a group takes longer; the exp per hour is in tools/builds
        all += exp / 100 / level / 32;
        within("hit points of a pentagram", hp / 100 / old[V_HP], 0.85, 1.25);
        within("mana for fireballs", mana / 100 / old[V_MANA], 0.3, 1.0);
        // 652 pentagrams, 32 from the map, maxchars 1600 for area 4 (server.c)
        within("demons in the earth pentagrams", heads / 100 * 652 + 32, 652, 1500);
    }

    within("exp of a pentagram, average of all levels", all, 1.25, 1.4);

    // the kinds against each other
    expect("the small one is much faster", demonkind_rule[DEMONKIND_SMALL].speed - demonkind_rule[DEMONKIND_BIG].speed > 200, 1);
    expect("the big one is slow", demonkind_rule[DEMONKIND_BIG].speed < 0, 1);
    expect("3.5's demon pays its level", demonkind_worth(DEMONKIND_NONE, 38), 38);
    expect("nothing stays nothing", demonkind_worth(DEMONKIND_BIG, 0), 0);
    expect("a small one pays at least 1", demonkind_worth(DEMONKIND_SMALL, 1), 1);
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
    for (n = 1; n < 5; n++) {
        ch[n].flags = CF_USED;
        ch[n].serial = 100 + n;
        template(20, ch[n].value[1]);
        ch[n].level = 20;
        ch[n].class = 66;
        ch[n].sprite = DEMON_SPRITE;
    }
    expect("3.5's demon counts", demonkind_counts(4), 1);
    expect("and pays its level", demonkind_score(4, 20), 20);
    for (n = 0; n < 3; n++) demonkind_make(cn[n], DEMONKIND_SMALL);
    demonkind_mates(cn, 3);
    expect("sprite", ch[1].sprite, 700);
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

    // what clients are shown
    for (k = 1; k < DEMONKINDS; k++) {
        n = demonkind_rule[k].sprite;
        expect("a client that can't draw it gets the demon", demonkind_look(n, 0), DEMON_SPRITE);
        expect("one that can gets the kind", demonkind_look(n, 1), n);
        expect("body", demonkind_look_body(100000 + n * 1000 + 351, 0), 127351);
        expect("body of the kind", demonkind_look_body(100000 + n * 1000 + 351, 1), 100000 + n * 1000 + 351);
    }
    expect("others keep their sprite", demonkind_look(121, 0), 121);
    expect("items keep theirs", demonkind_look_body(13700, 0), 13700);
    expect("other bodies keep theirs", demonkind_look_body(100000 + 121 * 1000 + 343, 0), 221343);

    printf("demon kinds: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
