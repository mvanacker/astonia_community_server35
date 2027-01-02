/*
 * Unit test for src/mission.c: the governor's missions pay strictly per
 * demon and per unit of silver, however the work is split over missions, the
 * exp by rank and where it ends, which
 * levels a character may ask for, what players can type, and the army ranks.
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "mission.h"
#include "nolimit.h"

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

struct purse {
    int have; // military points he starts with
    struct mission_rest rest;
    struct mission_reward sum;
};

static void hand_in(struct purse *p, const struct mission *m, int mercenary) {
    struct mission_reward r;

    mission_pay(m, p->have + p->sum.points, mercenary, &p->rest, &r);
    p->sum.exp += r.exp;
    p->sum.points += r.points;
    p->sum.pay += r.pay;
}

// Take a mission for count demons, slay done of them, hand it in.
static void play(struct purse *p, int count, int done, int level, int mercenary) {
    struct mission m = {.count = count, .level = level, .points = mission_points_for(level)};
    int n;

    for (n = 0; n < done; n++) mission_kill(&m, level);
    hand_in(p, &m, mercenary);
}

// The same for silver, dug in one go.
static void dig(struct purse *p, int count, int done, int depth, int mercenary) {
    struct mission m = {.count = count, .level = depth, .points = mission_points_for(depth), .type = MISSION_DIG, .per = mission_silver[depth / 10 - 1]};

    expect("everything dug counts", mission_dig(&m, depth, done), done);
    hand_in(p, &m, mercenary);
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
    expect(buf, memcmp(&a->rest, &b->rest, sizeof(a->rest)), 0);
}

static void test_linear(void) {
    int level, merc, n;

    struct purse hundred = {0};
    play(&hundred, 100, 100, 50, 0);
    expect("100 level 50 demons, no rank: exp", hundred.sum.exp, 5000);
    expect("100 level 50 demons: points", hundred.sum.points, 16);
    expect("no Mercenary, no money", hundred.sum.pay, 0);
    struct purse paid = {0};
    play(&paid, 100, 100, 50, 25);
    expect("100 level 50 demons, Mercenary 25: silver", paid.sum.pay, 10416);

    for (level = MISSION_MIN_LEVEL; level <= MISSION_MAX_LEVEL; level++) {
        for (merc = 0; merc <= 25; merc++) {
            int have = merc * 550; // from nothing to Warlord; most gain ranks on the way
            struct purse one = {have}, two = {have}, eight = {have}, early = {have}, single = {have};

            play(&one, 400, 400, level, merc);
            play(&two, 200, 200, level, merc), play(&two, 200, 200, level, merc);
            for (n = 0; n < 8; n++) play(&eight, 50, 50, level, merc);
            play(&early, 400, 137, level, merc), play(&early, 200, 1, level, merc), play(&early, 400, 262, level, merc);
            for (n = 0; n < 400; n++) play(&single, 50, 1, level, merc);
            same("2 x 200 and 400", &two, &one);
            same("8 x 50 and 400", &eight, &one);
            same("ended early and 400", &early, &one);
            same("400 x one demon and 400", &single, &one);

            struct purse a = {have}, b = {have};
            play(&a, 100, 100, level, merc), play(&a, 100, 100, level, merc);
            play(&b, 200, 200, level, merc);
            same("2 x 100 and 200", &a, &b);
        }
    }
}

static void test_silver(void) {
    struct mission m = {.count = 400, .level = 40, .points = 8, .type = MISSION_DIG, .per = 8}, any = {.count = 100, .type = MISSION_DIG_ANYWHERE, .per = 2};
    struct mission demons = {.count = 50, .level = 40, .points = 8, .per = 1};
    int depth, merc, n;

    for (depth = 10; depth <= MISSION_DEPTHS * 10; depth += 10) {
        int per = mission_silver[depth / 10 - 1];

        expect("MISSION_SILVER divides MISSION_PARTS", MISSION_PARTS % per, 0);
        expect("half the shortest mission is a length nobody offers", mission_valid_length(mission_length[0] * per / 2, per), 0);
        for (merc = 0; merc <= 25; merc += 5) {
            int have = merc * 550;
            struct purse demon = {have}, one = {have}, eight = {have}, early = {have}, single = {have};

            play(&demon, 400, 400, depth, merc);
            dig(&one, 400 * per, 400 * per, depth, merc);
            for (n = 0; n < 8; n++) dig(&eight, 50 * per, 50 * per, depth, merc);
            dig(&early, 400 * per, 133, depth, merc), dig(&early, 100 * per, 7, depth, merc), dig(&early, 400 * per, 400 * per - 140, depth, merc);
            for (n = 0; n < 400 * per; n++) dig(&single, 50 * per, 1, depth, merc);
            same("silver worth 400 demons and 400 demons", &one, &demon);
            same("silver, 8 short ones and a long one", &eight, &one);
            same("silver, ended early and one go", &early, &one);
            same("silver, unit by unit and one go", &single, &one);
        }
    }

    expect("silver from another part does not count", mission_dig(&m, 50, 10) + mission_dig(&m, 30, 10), 0);
    expect("demons do not count for silver", mission_kill(&m, 40), 0);
    expect("silver does not count for demons", mission_dig(&demons, 40, 10), 0);
    expect("dug", mission_dig(&m, 40, 390), 390);
    expect("no more than agreed counts", mission_dig(&m, 40, 25), 10);
    expect("solved", mission_solved(&m), 1);
    expect("nothing after that", mission_dig(&m, 40, 25), 0);
    expect("a 3.5 mission takes silver from everywhere", mission_dig(&any, 10, 5) + mission_dig(&any, 80, 5), 10);

    expect("first silver golem", mission_mine_depth(1), 10);
    expect("last silver golem", mission_mine_depth(8), 80);
    expect("first gold golem", mission_mine_depth(9), 10);
    expect("last gold golem", mission_mine_depth(16), 80);

    expect("45 from", mission_depth_low(45), 40);
    expect("45 to", mission_depth_high(45), 50);
    expect("40 from", mission_depth_low(40), 30);
    expect("40 to", mission_depth_high(40), 50);
    expect("a beginner digs in the first part", mission_depth_low(7) == 10 && mission_depth_high(7) == 10, 1);
    expect("above the last golems the last part", mission_depth_low(120) == 80 && mission_depth_high(120) == 80, 1);
    expect("level 45 is no part of the Mine", mission_depth_clamp(45, 45) == 45, 0);
    for (n = 1; n <= 200; n++) {
        expect("there is always a part to offer", mission_depth_low(n) <= mission_depth_high(n), 1);
        expect("and the default one is a part", mission_depth_clamp(n / 10 * 10, n) % 10, 0);
    }
}

// What Astonia 3 paid for a point's worth of work, in exp per 100 demons here
static double by_rank(double rank) {
    return (nolimit_on ? MISSION_EXP_WORTH_NOLIMIT : MISSION_EXP_WORTH) * pow(rank + 5, 4) / 16;
}

static void test_rank(void) {
    int demon, have, rank, exp, last;

    expect("no rank: the demon's level", mission_exp_for(50, 0), 5000);
    expect("rank 9 at level 50", mission_exp_for(50, 9 * 9 * 9), by_rank(9));
    expect("rank 13 at 70", mission_exp_for(70, 13 * 13 * 13), by_rank(13));
    expect("rank 19 at 100", mission_exp_for(100, 19 * 19 * 19), by_rank(19));
    expect("rank 22.6 at 118, the strongest there are", mission_exp_for(118, 13824), by_rank(22.6));
    expect("a Warlord gets no more for level 30 than rank 5", mission_exp_for(30, 13824), mission_exp_for(30, 125));
    expect("and that is what rank 5 is paid", mission_exp_for(30, 125), by_rank(5));
    expect("nor do titles count", mission_exp_for(200, 97336), by_rank(ARMY_RANK_RULES));
    expect("the weakest demons", mission_exp_for(7, 13824) >= 700, 1);
    expect("negative points are none", mission_exp_for(50, -5), 5000);

    for (demon = MISSION_MIN_LEVEL; demon <= 118; demon++) {
        double most = by_rank((demon - 5) / 5.0);

        last = 0;
        for (have = 0; have <= 16000; have += 7) {
            double want = by_rank(fmin(fmin(cbrt(have), ARMY_RANK_RULES), (demon - 5) / 5.0));

            exp = mission_exp_for(demon, have);
            if (want < demon * 100) want = demon * 100;
            expect("Astonia 3's curve", fabs(exp - want) <= want * 0.01 + 1, 1);
            expect("never less than before ranks counted", exp >= demon * 100, 1);
            expect("never more than the rank that goes with the demons", exp <= fmax(most + 1, demon * 100), 1);
            expect("never less for more points", exp >= last, 1);
            if (demon > MISSION_MIN_LEVEL) expect("nor for stronger demons", exp >= mission_exp_for(demon - 1, have), 1);
            last = exp;
        }
        expect("more points for stronger demons", mission_points_for(demon) >= mission_points_for(demon - 1), 1);
        expect("never fewer than before", mission_points_for(demon) >= MISSION_POINTS_MIN, 1);
    }

    // a rank gained half way counts from the demon on that earned it
    for (rank = 1; rank < 12; rank++) {
        struct purse one = {rank * rank * rank - 1}, r = {rank * rank * rank};

        play(&one, 400, 400, 60, 0);
        play(&r, 400, 400, 60, 0);
        expect("more than at the rank he started with", one.sum.exp >= 400LL * mission_exp_for(60, one.have) / 100, 1);
        expect("no more than at the rank he ended with", one.sum.exp <= 400LL * mission_exp_for(60, one.have + one.sum.points) / 100, 1);
        expect("and a point more at the start is never worse", r.sum.exp >= one.sum.exp, 1);
    }
}

static void test_kills(void) {
    struct mission none = {0}, m = {.count = 50, .level = 40, .points = 8};
    struct purse p = {0};
    int n;

    expect("no mission, nothing counts", mission_kill(&none, 0), 0);
    expect("no mission is not solved", mission_solved(&none), 0);
    expect("wants its own level", mission_wants(&m, 40), 1);
    expect("does not want another", mission_wants(&m, 41), 0);
    expect("a level above does not count", mission_kill(&m, 41), 0);
    expect("a level below does not count", mission_kill(&m, 39), 0);
    for (n = 0; n < 49; n++) mission_kill(&m, 40);
    expect("one short", mission_solved(&m), 0);
    expect("the last one counts", mission_kill(&m, 40), 1);
    expect("solved", mission_solved(&m), 1);
    expect("more than agreed do not count", mission_kill(&m, 40), 0);
    expect("nor add up", m.done, 50);

    play(&p, 100, 0, 40, 25);
    expect("ended without a kill: nothing", p.sum.exp + p.sum.points + p.sum.pay + p.rest.exp + p.rest.points + p.rest.pay, 0);
}

static void test_levels(void) {
    int level, n;

    expect("Hell is shut unless the config opens it", hell_open, 0);
    expect("and then the ice has the strongest demons", mission_high(113), 102);
    expect("for the highest levels too", mission_low(150), 102);
    hell_open = 1;
    expect("50 from", mission_low(50), 40);
    expect("50 to", mission_high(50), 60);
    expect("weakest demons", mission_low(9), 7);
    expect("strongest demons", mission_high(113), 118);
    expect("above the last demons only the last ones, from", mission_low(150), 118);
    expect("above the last demons only the last ones, to", mission_high(150), 118);
    expect("far below is lifted to the limit", mission_clamp(7, 90), 80);
    expect("far above too", mission_clamp(102, 20), 30);
    expect("hard is his own level", mission_difficulty(3, 50), 50);
    expect("very easy", mission_difficulty(0, 50), 41);
    expect("insane", mission_difficulty(6, 50), 59);
    for (level = 1; level <= 200; level++) {
        expect("there is always something to offer", mission_low(level) <= mission_high(level), 1);
        for (n = 0; n < 7; n++) expect("the old words stay within the limits", mission_difficulty(n, level), mission_clamp(mission_difficulty(n, level), level));
    }
    for (n = 0; n < MISSION_LENGTH_CNT; n++) expect("length offered", mission_valid_length(mission_length[n], 1), 1);
    expect("length 0", mission_valid_length(0, 1), 0);
    expect("length 75", mission_valid_length(75, 1), 0);
}

static void words(const char *text, int understood, int count, int level, int type) {
    char word[20][256], buf[256], *tok;
    int cnt = 0, c, l, t;

    snprintf(buf, sizeof(buf), "%s", text);
    for (tok = strtok(buf, " "); tok; tok = strtok(NULL, " ")) snprintf(word[cnt++], 256, "%s", tok);
    expect(text, mission_words(word, cnt, &c, &l, &t), understood);
    if (!understood) return;
    expect(text, c, count);
    expect(text, l, level);
    expect(text, t, type);
}

static void test_words(void) {
    words("200", 1, 200, 0, -1);
    words("200 demons", 1, 200, 0, MISSION_DEMONS);
    words("level 45", 1, 0, 45, -1);
    words("200 level 45", 1, 200, 45, -1);
    words("200 45", 1, 200, 45, -1);
    words("level 45 200 demons", 1, 200, 45, MISSION_DEMONS);
    words("slay 100 demons of level 100 please", 1, 100, 100, MISSION_DEMONS);
    words("sell 200 potions", 0, 0, 0, -1);
    words("1 2 3", 0, 0, 0, -1);
    words("-5", 0, 0, 0, -1);
    words("99999999999999", 0, 0, 0, -1);
    words("demons", 1, 0, 0, MISSION_DEMONS);
    words("silver", 1, 0, 0, MISSION_DIG);
    words("400 silver", 1, 400, 0, MISSION_DIG);
    words("400 units of silver level 40", 1, 400, 40, MISSION_DIG);
    words("dig 800 silver in the level 40 mine", 1, 800, 40, MISSION_DIG);
    words("sell silver", 0, 0, 0, MISSION_DIG);
    words("level", 0, 0, 0, -1);
    words("50x", 0, 0, 0, -1);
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

// Every rank has a name of its own that fits the line of a look.
static void test_rank_names(void) {
    int n, m;

    for (n = 0; n <= ARMY_RANKS; n++) {
        expect("a name", army_rank_name(n) && army_rank_name(n)[0], 1);
        expect("that fits", strlen(army_rank_name(n)) < 40, 1);
        for (m = 0; m < n; m++) expect(army_rank_name(n), !strcmp(army_rank_name(n), army_rank_name(m)), 0);
    }
    expect("above the last", army_rank_name(ARMY_RANKS + 5) == army_rank_name(ARMY_RANKS), 1);
    expect("below the first", army_rank_name(-1) == army_rank_name(0), 1);
}

static int dense = 0, have = 0;

static void lords(int times, int count, int demon, int level, struct mission_reward *sum) {
    struct mission_rest rest = {0, 0, 0};
    struct mission_reward r;

    memset(sum, 0, sizeof(*sum));
    while (times--) {
        mission_lord_pay(count, demon, mission_points_for(demon), have, level, 30, dense, &rest, &r);
        sum->exp += r.exp;
        sum->points += r.points;
        sum->pay += r.pay;
    }
}

static void test_lord(void) {
    struct mission_reward a, b;
    int n, level, demon, hp;

    for (level = 10; level <= 120; level += 5) {
        have = level * 110;
        for (demon = mission_low(level); demon <= mission_high(level); demon++) {
            for (n = 1; n < MISSION_LENGTH_CNT; n++) {
                // the same demons in shorter missions
                lords(mission_length[n] / mission_length[n - 1], mission_length[n - 1], demon, level, &a);
                lords(1, mission_length[n], demon, level, &b);
                expect("one long mission's lord pays more exp than several short ones", b.exp > a.exp, 1);
                expect("and no fewer points", b.points >= a.points, 1);
                expect("nor less money", b.pay >= a.pay, 1);
            }
            lords(10, 50, demon, level, &a);
            lords(1, 500, demon, level, &b);
            expect("ten missions of 50 pay less than one of 500", a.exp < b.exp, 1);
            if (demon > mission_low(level)) {
                lords(1, 200, demon - 1, level, &a);
                lords(1, 200, demon, level, &b);
                expect("stronger demons, better lord", b.exp > a.exp, 1);
                // per level of the demons, which is what he is worth
                expect("never less for what he is", (long long)b.exp * (demon - 1) >= (long long)a.exp * demon - 2 * demon, 1);
            }
        }
    }
    have = 0;
    // nothing is rounded away: a lord of 50 pays 62 permille of 50 * 33 = 102.3 exp and of 50 * 0.11 = 0.341 points
    lords(1000, 50, 33, 40, &a);
    expect("exp of 1000 lords", a.exp, 102300);
    expect("points of 1000 lords", a.points, 341);

    dense = 1;
    lords(1000, 50, 33, 40, &b);
    expect("exp in dense pents", b.exp, 102300 * LORD_EXP_DENSE / 100);
    expect("points are the same there", b.points, a.points);
    expect("and money", b.pay, a.pay);
    have = 13824;
    lords(100, 400, 90, 90, &b);
    expect("his share of what the mission pays by rank", b.exp, 100 * 400 * 0.15 * mission_exp_for(90, have) / 100);
    have = 0;
    dense = 0;
    expect("more health there", mission_lord_health(100, 400, 1), LORD_HEALTH_DENSE * 400);

    expect("share", mission_lord_share(400, 45, 40), 50 + 100 + 75);
    expect("none less for weaker demons", mission_lord_share(400, 30, 40), 150);

    for (hp = 0, n = 50; n <= 500; n += 50) {
        expect("health grows with the mission", mission_lord_health(100, n, 0) > hp, 1);
        hp = mission_lord_health(100, n, 0);
    }
    expect("the health of 12 demons after 400", mission_lord_health(100, 400, 0), 1200);
    expect("never weaker than a demon", mission_lord_health(100, 10, 0), 100);
    expect("fits a character", mission_lord_health(5000, 400, 0), 30000);

    expect("attacks after 50", mission_lord_attacks(50), 1);
    expect("attacks after 100", mission_lord_attacks(100), 2);
    expect("attacks after 199", mission_lord_attacks(199), 2);
    expect("attacks after 200", mission_lord_attacks(200), 3);
    expect("attacks after 400", mission_lord_attacks(400), 4);
    expect("attacks of an old, odd length", mission_lord_attacks(33), 1);

    expect("essence after 50", mission_lord_essence(50), 100);
    expect("essence after 500", mission_lord_essence(500), 1000);
    expect("never more than sure", mission_lord_essence(5000), 1000);
    expect("orb after 400 of level 90", mission_lord_orb(400, 90, 90), 400 * (1800 + 9 * 90));
    expect("eight short missions are one long one", mission_lord_orb(50, 90, 90) * 8, mission_lord_orb(400, 90, 90));
    expect("higher lords more often", mission_lord_orb(400, 90, 90) > mission_lord_orb(400, 20, 20), 1);
    expect("a fifth less 10 levels below the player", mission_lord_orb(400, 50, 60) * 5, mission_lord_orb(400, 50, 50) * 4);
    expect("as often above him", mission_lord_orb(400, 50, 40), mission_lord_orb(400, 50, 50));
    expect("never below nothing", mission_lord_orb(400, 7, 120), 0);
    expect("orbs never more than sure", mission_lord_orb(5000000, 102, 102), LORD_ORB_PARTS);
    expect("always a stone", mission_lord_stones(5), 1);
    expect("stones after 50", mission_lord_stones(50), 1);
    expect("stones after 400", mission_lord_stones(400), 8);
}

// A party's demons count in parts for everybody, and nothing is lost by it.
static void test_party(void) {
    static const int parts[] = {400, 400, 250, 200, 175, 160, 150};
    int n, k, rest;

    for (n = 1; n <= 6; n++) {
        struct mission m = {.count = 400, .level = 50, .type = MISSION_DEMONS, .per = 1};

        expect("parts of a demon", mission_party_parts(n), parts[n]);
        expect("grow as the exp does", mission_party_parts(n) * n, 400 + 100 * (n - 1));
        for (k = rest = 0; k < 400; k++) mission_kill_parts(&m, 50, mission_party_parts(n), &rest);
        expect("400 groups", m.done, parts[n]);
        expect("whole ones", rest, 0);
    }
    {
        struct mission m = {.count = 50, .done = 49, .level = 50, .type = MISSION_DEMONS, .per = 1};

        rest = 300;
        expect("another level counts nothing", mission_kill_parts(&m, 51, 250, &rest), 0);
        expect("and nothing is kept of it", rest, 300);
        expect("the last one", mission_kill_parts(&m, 50, 250, &rest), 1);
        expect("done", mission_solved(&m), 1);
        expect("the rest is for the next mission", rest, 150);
        expect("nothing more for this one", mission_kill_parts(&m, 50, 400, &rest) * 1000 + rest, 150);
    }
}

int main(void) {
    test_linear();
    test_rank();
    nolimit_on = 1;
    test_rank();
    nolimit_on = 0;
    test_silver();
    test_kills();
    test_party();
    test_levels();
    test_words();
    test_ranks();
    test_rank_names();
    test_lord();

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
