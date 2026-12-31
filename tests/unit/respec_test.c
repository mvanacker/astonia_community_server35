/*
 * Unit test for src/respec.c with the real skill table and costs from
 * src/skill.c: what "unlearn <skill>" does to a character's values, exp
 * and gold.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "skill.h"
#include "econ.h"
#include "respec.h"

#undef calloc

// ----- stubs for the parts of the server respec.c and skill.c use -----
void econ_gold(int cn, enum econ_source src, int amount) {}

struct character *ch;
int stats_gold;

void update_char(int cn) {
}
void dlog(int cn, int in, char *format, ...) {
}
void check_levelup(int cn) {
}
void stats_update(int cn, int onl, int gold) {
    stats_gold += gold;
}

// ----- tests -----

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

static void expect_text(const char *what, const char *got, const char *part) {
    checks++;
    if (strstr(got, part)) return;
    printf("FAIL %s: reply \"%s\" lacks \"%s\"\n", what, got, part);
    failures++;
}

int main(void) {
    char reply[256];
    int cn = 1, v, exp_before;

    ch = calloc(4, sizeof(struct character));
    strcpy(ch[cn].name, "Tester");
    ch[cn].level = 10;
    ch[cn].gold = 1000; // 10G
    ch[cn].flags = CF_USED | CF_PLAYER | CF_WARRIOR;

    v = respec_find_value("sword");
    expect("finds Sword by name, any case", v, V_SWORD);
    expect("unknown name", respec_find_value("juggling"), -1);

    // raise Sword three times past its start, as a player would
    ch[cn].value[1][V_SWORD] = skill[V_SWORD].start + 3;
    ch[cn].exp_used = calc_exp(cn);
    ch[cn].exp = ch[cn].exp_used;
    exp_before = ch[cn].exp_used;

    expect("fee at level 10", respec_fee(10), 200);
    expect("fee floor", respec_fee(0), RESPEC_FEE_PER_LEVEL);

    // not an unlearn request: the NPC ignores it
    expect("other talk", respec_unlearn(cn, "Tester says: \"hello Maren\"", reply, sizeof(reply)), 0);
    expect("word that only starts with unlearn", respec_unlearn(cn, "Tester says: \"unlearned\"", reply, sizeof(reply)), 0);

    // a real unlearn: one step down, exactly that step's cost back, fee paid
    expect("unlearn handled", respec_unlearn(cn, "Tester says: \"unlearn Sword\"", reply, sizeof(reply)), 1);
    expect("sword one lower", ch[cn].value[1][V_SWORD], skill[V_SWORD].start + 2);
    expect("refund is the raise cost", exp_before - ch[cn].exp_used, raise_cost(V_SWORD, skill[V_SWORD].start + 2));
    expect("exp_used matches recalculation", ch[cn].exp_used, calc_exp(cn));
    expect("fee taken", ch[cn].gold, 800);
    expect("fee counted as gold out", stats_gold, -200);
    expect_text("reply says done", reply, "Done. Thy Sword is");

    // trailing punctuation and spaces are fine
    expect("unlearn with punctuation", respec_unlearn(cn, "Tester says: \"unlearn  sword!\"", reply, sizeof(reply)), 1);
    expect("sword lower again", ch[cn].value[1][V_SWORD], skill[V_SWORD].start + 1);

    // not enough gold: nothing changes
    ch[cn].gold = 50;
    respec_unlearn(cn, "Tester says: \"unlearn sword\"", reply, sizeof(reply));
    expect("poor: value kept", ch[cn].value[1][V_SWORD], skill[V_SWORD].start + 1);
    expect("poor: gold kept", ch[cn].gold, 50);
    expect_text("poor: reply", reply, "not enough gold");

    // at the start value: nothing to unlearn, no fee
    ch[cn].gold = 1000;
    ch[cn].value[1][V_SWORD] = skill[V_SWORD].start;
    respec_unlearn(cn, "Tester says: \"unlearn sword\"", reply, sizeof(reply));
    expect("floor: gold kept", ch[cn].gold, 1000);
    expect_text("floor: reply", reply, "cannot go any lower");

    // what the dialogue window offers: the most experience back first, nothing at its start value
    {
        int list[2] = {-1, -1};

        expect("nothing to suggest", respec_suggest(cn, list, 2), 0);
        ch[cn].value[1][V_SWORD] = skill[V_SWORD].start + 5;
        ch[cn].value[1][V_PARRY] = skill[V_PARRY].start + 9;
        ch[cn].value[1][V_WARCRY] = skill[V_WARCRY].start + 1;
        expect("two suggestions", respec_suggest(cn, list, 2), 2);
        expect("dearest first", list[0], V_PARRY);
        expect("then the next", list[1], V_SWORD);
        ch[cn].value[1][V_SWORD] = skill[V_SWORD].start;
    }

    // unknown and missing names get an answer, no change
    respec_unlearn(cn, "Tester says: \"unlearn juggling\"", reply, sizeof(reply));
    expect_text("unknown skill", reply, "no skill or attribute called juggling");
    respec_unlearn(cn, "Tester says: \"unlearn\"", reply, sizeof(reply));
    expect_text("no name", reply, "Tell me what to unlearn");
    expect("no fee for answers", ch[cn].gold, 1000);

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
