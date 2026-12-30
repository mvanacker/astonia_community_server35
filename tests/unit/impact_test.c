/*
 * Unit test for src/impact.c, the expected damage per second behind the
 * item-impact tooltip: hand-checked cases straight from the combat rules,
 * and monotonicity (more weapon never lowers damage dealt, more armor never
 * raises damage taken, and so on).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "btrace.h"
#include "combat.h"
#include "impact.h"

static int failed;

void btrace(char *msg) {
    printf("btrace: %s\n", msg);
}

#define CHECK(cond)                                                \
    do {                                                           \
        if (!(cond)) {                                             \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failed++;                                              \
        }                                                          \
    } while (0)

#define CHECK_EQ(want, got)                                                                    \
    do {                                                                                       \
        long long w_ = (want), g_ = (got);                                                     \
        if (w_ != g_) {                                                                        \
            printf("FAIL %s:%d: %s: want %lld, got %lld\n", __FILE__, __LINE__, #got, w_, g_); \
            failed++;                                                                          \
        }                                                                                      \
    } while (0)

static struct impact_fighter base_fighter(void) {
    struct impact_fighter f;

    memset(&f, 0, sizeof(f));
    f.offense = 50;
    f.defense = 50;
    f.weapon = 400; // WV 20
    f.armor = 200; // AV 10
    f.speed = 0;
    f.hp = 100;
    return f;
}

static void test_hand_checked(void) {
    struct impact_fighter a = base_fighter(), b = base_fighter();
    struct impact_result r;

    // no weapon, no armor: a hit is 3d6 * 1000 / 10, on average 10.5 * 100
    CHECK_EQ(1050, (int)(impact_hit_damage(0, 0) + 0.5));
    // WV 20: 20000 + 3d6 * 1000, / 10 = 2000 + 100 * 3d6, average 3050;
    // AV 10 takes a flat 200 * 1000 / 20 / 10 = 1000 off every hit
    CHECK_EQ(3050, (int)(impact_hit_damage(400, 0) + 0.5));
    CHECK_EQ(2050, (int)(impact_hit_damage(400, 200) + 0.5));
    // armor takes at most 75 percent of a hit
    CHECK_EQ(263, (int)(impact_hit_damage(0, 100000) + 0.5)); // 25 percent of 1050

    // equal values: combat_hit_chance(0) is 50, the roll 1..100 must be
    // below it, so 49 percent
    CHECK_EQ(49, impact_hit_percent(50, 0, 50, 0, 0));
    // the side bonus of 4 is diff 4 / 3 = 1: 53, so 52 percent
    CHECK_EQ(52, impact_hit_percent(50, 0, 50, 0, 4));
    // rage adds rage / RAGEMOD / POWERSCALE: 12000 rage is +3 offense, diff 3 / 3 = 1
    CHECK_EQ(52, impact_hit_percent(50, 12000, 50, 0, 0));
    // the hit chance never leaves 10..90 percent
    CHECK_EQ(9, impact_hit_percent(0, 0, 500, 0, 0));
    CHECK_EQ(89, impact_hit_percent(500, 0, 0, 0, 0));

    // speed 0: 12 ticks / 0.75 = 16 ticks per swing, 1.5 swings a second
    CHECK_EQ(16, impact_swing_ticks(0));

    // duel of equals: 0.49 * 2050 * 24 / 16 = 1506.75
    impact_duel(&a, &b, &r);
    CHECK_EQ(1507, r.dealt);
    CHECK_EQ(1507, r.taken);

    // a pack of one is a duel
    impact_pack(&a, &b, 1, &r);
    CHECK_EQ(1507, r.dealt);
    CHECK_EQ(1507, r.taken);

    // a pack of three: one in front (49%), two at my sides (52%), no surround
    // hit: 2050 * 1.5 * (0.49 + 2 * 0.52) = 4704.75
    impact_pack(&a, &b, 3, &r);
    CHECK_EQ(1507, r.dealt);
    CHECK_EQ(4705, r.taken);

    // four: the last one stands behind me, bonus 8 is diff 8 / 3 = 2: 56, so 55 percent
    impact_pack(&a, &b, 4, &r);
    CHECK_EQ((int)(2050 * 1.5 * (0.49 + 2 * 0.52 + 0.55) + 0.5), r.taken);
    // no more than four fit around me
    {
        struct impact_result r5;
        impact_pack(&a, &b, 9, &r5);
        CHECK_EQ(r.taken, r5.taken);
    }

    // surround hit 50 lands on both side foes too: three times the duel
    a.surround = 50;
    impact_pack(&a, &b, 3, &r);
    CHECK_EQ((int)(3 * 0.49 * 2050 * 1.5 + 0.5), r.dealt);
}

// A weapon counts in proportion to the usual one of the target's level.
static void test_weapon_against(void) {
    static const int usual[][2] = {{1, 10}, {6, 10}, {10, 22}, {25, 51}, {50, 94}, {60, 104}, {120, 104}}; // level, points
    int n, level;

    for (n = 0; n < (int)(sizeof(usual) / sizeof(usual[0])); n++) {
        level = usual[n][0];
        CHECK_EQ(500 + 300, combat_weapon_against(usual[n][1] * 20 + 300, usual[n][1] * 20, level)); // the usual weapon: 25 points, and Strength in full
        CHECK_EQ(250, combat_weapon_against(usual[n][1] * 10, usual[n][1] * 10, level)); // half of it
        CHECK_EQ(1000, combat_weapon_against(usual[n][1] * 60, usual[n][1] * 60, level)); // never more than 50 points
        CHECK_EQ(446, combat_weapon_against(446, 0, level)); // a monster's weapon spell
    }
}

static void test_monotonic(void) {
    struct impact_fighter a = base_fighter(), b = base_fighter();
    struct impact_result r;
    int v, last;

    // more weapon never lowers damage dealt
    for (last = -1, v = 0; v <= 2000; v += 7) {
        a = base_fighter();
        a.weapon = v;
        impact_duel(&a, &b, &r);
        CHECK(r.dealt >= last);
        last = r.dealt;
    }

    // more offense never lowers damage dealt
    for (last = -1, v = 0; v <= 400; v++) {
        a = base_fighter();
        a.offense = v;
        impact_duel(&a, &b, &r);
        CHECK(r.dealt >= last);
        last = r.dealt;
    }

    // more speed never lowers damage dealt
    for (last = -1, v = -300; v <= 600; v += 3) {
        a = base_fighter();
        a.speed = v;
        impact_duel(&a, &b, &r);
        CHECK(r.dealt >= last);
        last = r.dealt;
    }

    // more armor never raises damage taken, alone or in a pack
    for (last = 1 << 30, v = 0; v <= 3000; v += 11) {
        a = base_fighter();
        a.armor = v;
        impact_pack(&a, &b, 3, &r);
        CHECK(r.taken <= last);
        last = r.taken;
    }

    // more defense never raises damage taken
    for (last = 1 << 30, v = 0; v <= 400; v++) {
        a = base_fighter();
        a.defense = v;
        impact_duel(&a, &b, &r);
        CHECK(r.taken <= last);
        last = r.taken;
    }

    // a bigger pack never hurts less
    a = base_fighter();
    for (last = -1, v = 1; v <= 4; v++) {
        impact_pack(&a, &b, v, &r);
        CHECK(r.taken > last);
        last = r.taken;
    }
}

int main(void) {
    test_hand_checked();
    test_weapon_against();
    test_monotonic();

    if (failed) {
        printf("%d checks failed\n", failed);
        return 1;
    }
    return 0;
}
