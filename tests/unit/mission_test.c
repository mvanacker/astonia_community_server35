/*
 * Unit test for src/mission.c: the governor's missions pay strictly per
 * demon, however the demons are split over missions, which demon levels a
 * character may ask for, what players can type, and the army ranks.
 */

#include <stdio.h>
#include <string.h>

#include "mission.h"

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

struct purse {
    int points_rest, pay_rest;
    struct mission_reward sum;
};

// Take a mission for count demons, slay done of them, hand it in.
static void play(struct purse *p, int count, int done, int level, int mercenary) {
    struct mission m = {.count = count, .level = level, .points = MISSION_POINTS};
    struct mission_reward r;
    int n;

    for (n = 0; n < done; n++) mission_kill(&m, level);
    mission_pay(&m, mercenary, &p->points_rest, &p->pay_rest, &r);
    p->sum.exp += r.exp;
    p->sum.points += r.points;
    p->sum.pay += r.pay;
}

static void same(const char *what, const struct purse *a, const struct purse *b) {
    char buf[128];

    snprintf(buf, sizeof(buf), "%s: exp", what);
    expect(buf, a->sum.exp, b->sum.exp);
    snprintf(buf, sizeof(buf), "%s: points", what);
    expect(buf, a->sum.points, b->sum.points);
    snprintf(buf, sizeof(buf), "%s: money", what);
    expect(buf, a->sum.pay, b->sum.pay);
    snprintf(buf, sizeof(buf), "%s: fractions kept", what);
    expect(buf, a->points_rest * 1000 + a->pay_rest, b->points_rest * 1000 + b->pay_rest);
}

static void test_linear(void) {
    int level, merc, n;

    // the rewards players are told about, at the table's starting values
    struct purse hundred = {0};
    play(&hundred, 100, 100, 50, 0);
    expect("100 level 50 demons: exp", hundred.sum.exp, 5000);
    expect("100 level 50 demons: points", hundred.sum.points, 8);
    expect("no Mercenary, no money", hundred.sum.pay, 0);
    struct purse paid = {0};
    play(&paid, 100, 100, 50, 25);
    expect("100 level 50 demons, Mercenary 25: silver", paid.sum.pay, 10416);

    for (level = MISSION_MIN_LEVEL; level <= MISSION_MAX_LEVEL; level++) {
        for (merc = 0; merc <= 25; merc++) {
            struct purse one = {0}, two = {0}, eight = {0}, early = {0}, single = {0};

            play(&one, 400, 400, level, merc);
            play(&two, 200, 200, level, merc), play(&two, 200, 200, level, merc);
            for (n = 0; n < 8; n++) play(&eight, 50, 50, level, merc);
            play(&early, 400, 137, level, merc), play(&early, 200, 1, level, merc), play(&early, 400, 262, level, merc);
            for (n = 0; n < 400; n++) play(&single, 50, 1, level, merc);
            same("2 x 200 and 400", &two, &one);
            same("8 x 50 and 400", &eight, &one);
            same("ended early and 400", &early, &one);
            same("400 x one demon and 400", &single, &one);

            struct purse a = {0}, b = {0};
            play(&a, 100, 100, level, merc), play(&a, 100, 100, level, merc);
            play(&b, 200, 200, level, merc);
            same("2 x 100 and 200", &a, &b);
        }
    }
}

static void test_kills(void) {
    struct mission none = {0}, m = {.count = 50, .level = 40, .points = 8};
    struct purse p = {0};
    int n;

    expect("no mission, nothing counts", mission_kill(&none, 0), 0);
    expect("no mission is not solved", mission_solved(&none), 0);
    expect("a level above does not count", mission_kill(&m, 41), 0);
    expect("a level below does not count", mission_kill(&m, 39), 0);
    for (n = 0; n < 49; n++) mission_kill(&m, 40);
    expect("one short", mission_solved(&m), 0);
    expect("the last one counts", mission_kill(&m, 40), 1);
    expect("solved", mission_solved(&m), 1);
    expect("more than agreed do not count", mission_kill(&m, 40), 0);
    expect("nor add up", m.done, 50);

    play(&p, 100, 0, 40, 25);
    expect("ended without a kill: nothing", p.sum.exp + p.sum.points + p.sum.pay + p.points_rest + p.pay_rest, 0);
}

static void test_levels(void) {
    int level, n;

    expect("50 from", mission_low(50), 40);
    expect("50 to", mission_high(50), 60);
    expect("weakest demons", mission_low(9), 7);
    expect("strongest demons", mission_high(97), 102);
    expect("above the last demons only the last ones, from", mission_low(150), 102);
    expect("above the last demons only the last ones, to", mission_high(150), 102);
    expect("far below is lifted to the limit", mission_clamp(7, 90), 80);
    expect("far above too", mission_clamp(102, 20), 30);
    expect("hard is his own level", mission_difficulty(3, 50), 50);
    expect("very easy", mission_difficulty(0, 50), 41);
    expect("insane", mission_difficulty(6, 50), 59);
    for (level = 1; level <= 200; level++) {
        expect("there is always something to offer", mission_low(level) <= mission_high(level), 1);
        for (n = 0; n < 7; n++) expect("the old words stay within the limits", mission_difficulty(n, level), mission_clamp(mission_difficulty(n, level), level));
    }
    for (n = 0; n < MISSION_LENGTH_CNT; n++) expect("length offered", mission_valid_length(mission_length[n]), 1);
    expect("length 0", mission_valid_length(0), 0);
    expect("length 75", mission_valid_length(75), 0);
}

static void words(const char *text, int understood, int count, int level) {
    char word[20][256], buf[256], *tok;
    int cnt = 0, c, l;

    snprintf(buf, sizeof(buf), "%s", text);
    for (tok = strtok(buf, " "); tok; tok = strtok(NULL, " ")) snprintf(word[cnt++], 256, "%s", tok);
    expect(text, mission_words(word, cnt, &c, &l), understood);
    if (!understood) return;
    expect(text, c, count);
    expect(text, l, level);
}

static void test_words(void) {
    words("200", 1, 200, 0);
    words("200 demons", 1, 200, 0);
    words("level 45", 1, 0, 45);
    words("200 level 45", 1, 200, 45);
    words("200 45", 1, 200, 45);
    words("level 45 200 demons", 1, 200, 45);
    words("slay 100 demons of level 100 please", 1, 100, 100);
    words("sell 200 potions", 0, 0, 0);
    words("1 2 3", 0, 0, 0);
    words("-5", 0, 0, 0);
    words("99999999999999", 0, 0, 0);
    words("demons", 0, 0, 0);
    words("level", 0, 0, 0);
    words("50x", 0, 0, 0);
}

static void test_ranks(void) {
    int n;

    for (n = 1; n <= ARMY_RANKS; n++) {
        expect("one point short of a rank", army_rank_for(n * n * n - 1), n - 1);
        expect("exactly the points of a rank", army_rank_for(n * n * n), n);
    }
    expect("Warlord", army_rank_for(13824), ARMY_RANK_RULES);
    expect("the last rank", army_rank_for(97336), 46);
    expect("nothing above it", army_rank_for(2000000000), 46);
    expect("no points", army_rank_for(0), 0);
    expect("negative points", army_rank_for(-1), 0);
}

int main(void) {
    test_linear();
    test_kills();
    test_levels();
    test_words();
    test_ranks();

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
