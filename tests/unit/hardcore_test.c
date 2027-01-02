/*
 * Unit test for src/hardcore.c: what a death costs a hardcore character, what
 * exp and rare finds are for him, who may become one, and the two questions. With the real
 * death_loss() of src/combat.c.
 */

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "server.h"
#include "combat.h"
#include "hardcore.h"

static struct character chars[2];
struct character *ch = chars;

static int failures, checks;

static void expect(const char *what, int level, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s (level %d): got %d, want %d\n", what, level, got, want);
    failures++;
}

static int all(int level) { // the exp a level starts with
    return level * level * level * level;
}

static void loss(void) {
    static const int want[][2] = {{9, 0}, {10, 9999}, {14, 38415}, {15, 45000}, {25, 125000}, {50, 500000}, {60, 720000}, {70, 840000}, {75, 840000}, {100, 840000}, {150, 840000}};
    int n, level, exp, used, lost;

    for (n = 0; n < (int)(sizeof(want) / sizeof(want[0])); n++) expect("one death", want[n][0], hardcore_loss(want[n][0], all(want[n][0]), all(want[n][0])), want[n][1]);

    for (level = 1; level <= 200; level++) {
        lost = hardcore_loss(level, all(level), all(level));
        // the multiple, unless he has less than that
        expect("25 times the normal loss", level, lost, min(HARDCORE_DEATH * death_loss(level, 2000000000, 0), all(level) - 1) * (level >= 10));
        expect("unspent exp doesn't make it dearer", level, hardcore_loss(level, all(level), 0), lost);

        // dying on and on: always less than he has, each death no dearer than the first, and it ends at level 1
        used = exp = all(level);
        for (n = 0; n < 2000; n++) {
            lost = hardcore_loss(level, exp, used);
            if (lost < 0 || lost > exp - 1 || lost > hardcore_loss(level, 2000000000, 0)) expect("never below level 1", level, exp - lost, 1);
            exp -= lost;
        }
        if (level >= 10 && level <= 60) expect("all is gone in the end", level, exp, 1);
        checks++;
    }

    expect("nothing to lose", 50, hardcore_loss(50, 0, 1000000), 0);
    expect("the last point stays", 50, hardcore_loss(50, 1, 1000000), 0);
    expect("nearly nothing", 50, hardcore_loss(50, 5, 1000000), 4);
    // as in the normal rule the second death in a row costs three fifths
    expect("second death", 50, hardcore_loss(50, all(50) - 500000, all(50)), 300000);
    expect("the same shape as the normal rule", 50, death_loss(50, all(50) - 20000, all(50)), 12000);
    expect("the highest exp there is", 200, hardcore_loss(200, 1600000000, 1600000000), 840000);
}

static void kills(void) {
    int val, sum = 0;

    expect("100", 0, hardcore_exp(100), 135);
    expect("nothing stays nothing", 0, hardcore_exp(0), 0);
    expect("1", 0, hardcore_exp(1), 1);
    expect("2", 0, hardcore_exp(2), 3);
    expect("much", 0, hardcore_exp(100000000), 135000000);
    for (val = 1; val <= 100; val++) sum += hardcore_exp(val);
    expect("rounding takes and gives the same", 0, sum / 50, 5050 * 135 / 100 / 50);
}

static void who(void) {
    struct character *c = ch + 1;
    int num, n, d;

    c->level = 50;
    c->exp = c->exp_used = all(50);
    c->flags = CF_PLAYER | CF_WARRIOR | CF_HARDCORE;

    hardcore_on = 0;
    expect("switch off: not hardcore", 50, is_hardcore(1), 0);
    expect("switch off: normal loss", 50, player_death_loss(1), death_loss(50, all(50), all(50)));
    expect("switch off: normal exp", 50, player_exp(1, 100), 100);
    hardcore_on = 1;
    expect("switch on", 50, is_hardcore(1), 1);
    expect("his loss", 50, player_death_loss(1), 500000);
    expect("his exp", 50, player_exp(1, 100), 135);
    for (num = 1; num <= 4; num++) { // 35% more of a small number, too
        n = num, d = 300;
        player_odds(1, &n, &d);
        expect("his luck", num, n * 300 * 100 == num * d * 135, 1);
    }
    n = 9000000, d = INT_MAX;
    player_odds(1, &n, &d);
    expect("large numbers", 50, n > 0 && d > 0 && fabs((double)n / d * INT_MAX / 9000000 - 1.35) < 0.0001, 1);
    c->flags &= ~CF_HARDCORE;
    n = 1, d = 300;
    player_odds(1, &n, &d);
    expect("somebody else's luck", 50, n == 1 && d == 300, 1);
    expect("somebody else's loss", 50, player_death_loss(1), 20000);
    expect("somebody else's exp", 50, player_exp(1, 100), 100);
    c->flags = CF_HARDCORE;
    expect("not an NPC", 50, is_hardcore(1), 0);
}

static void choose(void) {
    struct hardcore_ppd fresh = {0}, left = {100, 200};
    int level;

    hardcore_on = 1;
    for (level = 1; level < 5; level++) expect("a new character", level, hardcore_may_join(CF_PLAYER | CF_MAGE, level, &fresh), HC_MAY);
    expect("level 5 is too late", 5, hardcore_may_join(CF_PLAYER | CF_MAGE, 5, &fresh), HC_TOO_HIGH);
    expect("never twice", 1, hardcore_may_join(CF_PLAYER | CF_MAGE, 1, &left), HC_LEFT);
    expect("is one", 1, hardcore_may_join(CF_PLAYER | CF_MAGE | CF_HARDCORE, 1, &fresh), HC_IS);
    expect("a Seyan'Du at level 1 isn't new", 1, hardcore_may_join(CF_PLAYER | CF_MAGE | CF_WARRIOR, 1, &fresh), HC_SEYAN);
    hardcore_on = 0;
    expect("the switch", 1, hardcore_may_join(CF_PLAYER | CF_MAGE, 1, &fresh), HC_OFF);
}

static void leaving(void) {
    expect("calm, on a blue square", 0, hardcore_may_leave(0, 1), HC_MAY);
    expect("in combat on a blue square", 0, hardcore_may_leave(1, 1), HC_FIGHT);
    expect("calm elsewhere", 0, hardcore_may_leave(0, 0), HC_PLACE);
    expect("in combat elsewhere", 0, hardcore_may_leave(1, 0), HC_FIGHT);
}

static void questions(void) {
    struct hardcore_ask a = {0};

    expect("sure alone", 0, hardcore_answer(&a, "sure", 1000), HC_NOTHING);
    expect("yes alone", 0, hardcore_answer(&a, "yes", 1000), HC_NOTHING);

    expect("join", 0, hardcore_answer(&a, "join", 1000), HC_ASK1);
    expect("join again asks the same", 0, hardcore_answer(&a, "join", 1001), HC_ASK1);
    expect("sure is too early", 0, hardcore_answer(&a, "sure", 1002), HC_NOTHING);
    expect("and takes it back", 0, hardcore_answer(&a, "yes", 1003), HC_NOTHING);

    expect("join", 0, hardcore_answer(&a, "join", 1000), HC_ASK1);
    expect("yes", 0, hardcore_answer(&a, "Yes", 1060), HC_ASK2);
    expect("sure", 0, hardcore_answer(&a, "sure", 1120), HC_DONE);
    expect("he said join", 0, a.want, HC_JOIN);

    expect("leave", 0, hardcore_answer(&a, "leave", 1000), HC_ASK1);
    expect("yes", 0, hardcore_answer(&a, "yes", 1001), HC_ASK2);
    expect("yes twice isn't enough", 0, hardcore_answer(&a, "yes", 1002), HC_NOTHING);

    expect("leave", 0, hardcore_answer(&a, "leave", 1000), HC_ASK1);
    expect("too late", 0, hardcore_answer(&a, "yes", 1061), HC_NOTHING);

    expect("leave", 0, hardcore_answer(&a, "leave", 1000), HC_ASK1);
    expect("yes", 0, hardcore_answer(&a, "yes", 1001), HC_ASK2);
    expect("join starts from the beginning", 0, hardcore_answer(&a, "join", 1002), HC_ASK1);
    expect("and sure isn't for the old one", 0, hardcore_answer(&a, "sure", 1003), HC_NOTHING);
}

int main(void) {
    loss();
    kills();
    who();
    choose();
    leaving();
    questions();
    printf("hardcore: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
