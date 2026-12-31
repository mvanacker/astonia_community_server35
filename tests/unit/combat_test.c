/*
 * Characterization test for src/combat.c.
 *
 * 1. Each combat function must give exactly what the original inline code
 *    in act.c/death.c (copied below as oracle_*, taken verbatim from the
 *    code before the extraction) gives, over a grid of inputs.
 * 2. It prints every result; tests/unit/run.sh compares that with
 *    combat_golden.txt, so any later change to a combat rule shows up as a
 *    diff. After an intended rule change, regenerate the golden file with
 *    tests/unit/run.sh --update and commit it with the change.
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#include "server.h"
#include "balance.h"
#include "combat.h"
#include "terrain.h"
#include "killshare.h"
#include "btrace.h"
#include "log.h"

// the game's backtrace logger, only reached on "impossible" inputs
void btrace(char *msg) {
    printf("btrace: %s\n", msg);
}

// the game's logger, only used by terrain_init_map
void xlog(char *format, ...) {
    (void)format;
}

static int failures = 0;

// Snapshot: per rule, a hash of every result plus every 50th line, so the
// golden file stays small but any change to any result shows up.
static const char *cur_rule;
static unsigned int cur_hash, cur_count;

static void rule_end(void) {
    if (cur_rule) printf("%s: %u results, hash %08x\n", cur_rule, cur_count, cur_hash);
    cur_rule = NULL;
}

static void rec(const char *rule, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void rec(const char *rule, const char *format, ...) {
    char buf[256];
    va_list args;
    const char *p;

    if (!cur_rule || strcmp(cur_rule, rule)) {
        rule_end();
        cur_rule = rule;
        cur_hash = 2166136261u;
        cur_count = 0;
    }
    va_start(args, format);
    vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    for (p = buf; *p; p++) cur_hash = (cur_hash ^ (unsigned char)*p) * 16777619u;
    if (cur_count % 50 == 0) printf("  %s %s\n", rule, buf);
    cur_count++;
}

#define SAME(what, got, want, ...)                                                                      \
    do {                                                                                                \
        if ((got) != (want)) {                                                                          \
            if (failures < 20) printf("MISMATCH %s: got %d, want %d (", what, (int)(got), (int)(want)); \
            if (failures < 20) printf(__VA_ARGS__);                                                     \
            if (failures < 20) printf(")\n");                                                           \
            failures++;                                                                                 \
        }                                                                                               \
    } while (0)

// ----- oracles: the original code, verbatim apart from names and ch[] -----

int oracle_skilldiff2percent(int diff) {
    if (diff < -62) return 10;
    if (diff < -60) return 11;
    if (diff < -58) return 12;
    if (diff < -56) return 13;
    if (diff < -54) return 14;
    if (diff < -52) return 15;
    if (diff < -50) return 16;
    if (diff < -48) return 17;
    if (diff < -46) return 18;
    if (diff < -44) return 19;
    if (diff < -42) return 20;
    if (diff < -40) return 21;
    if (diff < -38) return 22;
    if (diff < -36) return 23;
    if (diff < -34) return 24;
    if (diff < -32) return 25;
    if (diff < -30) return 26;
    if (diff < -28) return 27;
    if (diff < -26) return 28;
    if (diff < -24) return 29;
    if (diff < -22) return 30;

    if (diff > 62) return 90;
    if (diff > 60) return 89;
    if (diff > 58) return 88;
    if (diff > 56) return 87;
    if (diff > 54) return 86;
    if (diff > 52) return 85;
    if (diff > 50) return 84;
    if (diff > 48) return 83;
    if (diff > 46) return 82;
    if (diff > 44) return 81;
    if (diff > 42) return 80;
    if (diff > 40) return 79;
    if (diff > 38) return 78;
    if (diff > 36) return 77;
    if (diff > 34) return 76;
    if (diff > 32) return 75;
    if (diff > 30) return 74;
    if (diff > 28) return 73;
    if (diff > 26) return 72;
    if (diff > 24) return 71;
    if (diff > 22) return 70;

    switch (diff) {
    case -22:
        return 31;
    case -21:
        return 31;
    case -20:
        return 32;
    case -19:
        return 32;
    case -18:
        return 33;
    case -17:
        return 33;
    case -16:
        return 34;
    case -15:
        return 34;
    case -14:
        return 35;
    case -13:
        return 35;
    case -12:
        return 36;
    case -11:
        return 36;
    case -10:
        return 37;
    case -9:
        return 37;
    case -8:
        return 38;
    case -7:
        return 38;
    case -6:
        return 39;
    case -5:
        return 39;
    case -4:
        return 40;
    case -3:
        return 42;
    case -2:
        return 44;
    case -1:
        return 47;
    case 0:
        return 50;
    case 1:
        return 53;
    case 2:
        return 56;
    case 3:
        return 59;
    case 4:
        return 60;
    case 5:
        return 61;
    case 6:
        return 61;
    case 7:
        return 62;
    case 8:
        return 62;
    case 9:
        return 63;
    case 10:
        return 63;
    case 11:
        return 64;
    case 12:
        return 64;
    case 13:
        return 65;
    case 14:
        return 65;
    case 15:
        return 66;
    case 16:
        return 66;
    case 17:
        return 67;
    case 18:
        return 67;
    case 19:
        return 68;
    case 20:
        return 68;
    case 21:
        return 69;
    case 22:
        return 69;
    default:
        btrace("impossible in skilldiff2percent");
        return 50;
    }
}

int oracle_speed(int speedy, int mode, int ticks) {
    double f;

    if (speedy > 0) speedy /= 2;
    else speedy = speedy * 0.75;

    if (mode == SM_FAST) speedy += 40;
    if (mode == SM_STEALTH) speedy -= 40;

    f = 0.75 + speedy / 288.0;

    if (f < 0.2) f = 0.2;
    if (f > 2.0) f = 2.0;

    ticks /= f;

    if (ticks < 2) return 2;
    if (ticks > 255) return 255;

    return ticks;
}

int oracle_speed2(int speedy, int mode, int ticks) {
    double f;

    if (speedy > 0) speedy /= 2;
    else speedy = speedy * 0.75;

    if (mode == SM_FAST) speedy += 40;
    if (mode == SM_STEALTH) speedy -= 40;

    f = 0.75 + speedy / 288.0;

    if (f < 0.2) f = 0.2;
    if (f > 2.0) f = 2.0;

    ticks = ceil(ticks * f);

    if (ticks < 2) return 2;
    if (ticks > 255) return 255;

    return ticks;
}

// act.c sub_surround/act_attack: value + (rage / RAGEMOD / POWERSCALE)
static int oracle_value(int skill, int rage) {
    return skill + (rage / RAGEMOD / POWERSCALE);
}

// act.c act_attack
static int oracle_position(int facing, int back) {
    int vco = 0;
    if (!facing) { // attacking someone from the side or back gets a bonus
        vco -= 4;
    }
    if (back) { // attacking someone from the back gets an additional bonus
        vco -= 4;
    }
    return -vco;
}

// the map and area the terrain table reads (terrain_init_map is not tested here)
struct map *map;
int areaID;

// act.c sub_attack (note: no & 0xffff, see the terrain section in main)
static int oracle_swamp(unsigned int gsprite) {
    int vcn = 0;
    if (gsprite >= 59405 && gsprite <= 59413) vcn -= 6;
    if (gsprite >= 59414 && gsprite <= 59422) vcn -= 12;
    if (gsprite >= 59423 && gsprite <= 59431) vcn -= 18;
    return -vcn;
}

// do.c do_walk: walk cost on a tile for a player, before speed
static int oracle_walk(unsigned int gsprite, int area) {
    int cost = 8, sprite;

    sprite = gsprite & 0xffff;
    if (sprite >= 59405 && sprite <= 59413) cost = 12;
    if (sprite >= 59414 && sprite <= 59422) cost = 16;
    if (sprite >= 59423 && sprite <= 59431) cost = 24;
    if (sprite >= 20815 && sprite <= 20823) cost = 36;
    if (sprite >= 59706 && sprite <= 59709 && area == 29) cost = 48;
    return cost;
}

// act.c sub_attack
static int oracle_damage(int weapon, int roll) {
    int dam;
    dam = weapon * POWERSCALE / 20 + roll * POWERSCALE;
    if (dam < 0) dam = 0;
    return dam;
}

// death.c hurt
static int oracle_armor(int dam, int armor, int armordiv, int armorper) {
    int str;
    str = dam * armorper / 100;
    if (str > armor * POWERSCALE / 20 / armordiv) dam -= armor * POWERSCALE / 20 / armordiv;
    else dam -= str;
    if (dam < 0) dam = 0;
    return dam;
}

// death.c hurt: returns the damage absorbed
static int oracle_shield(int dam, int lifeshield, int shieldper) {
    int str;
    str = dam * shieldper / 100;
    if (lifeshield >= str) lifeshield -= str;
    else {
        str = lifeshield;
        lifeshield = 0;
    }
    return str;
}

int main(void) {
    int a, b, c, d, n = 0;

    for (a = -100; a <= 300; a += 7)
        for (b = 0; b <= 400 * RAGEMOD * POWERSCALE; b += 37 * RAGEMOD * POWERSCALE / 3) {
            SAME("value", combat_value(a, b), oracle_value(a, b), "%d,%d", a, b);
            rec("value", "%d %d %d", a, b, combat_value(a, b));
            n++;
        }
    for (a = 0; a <= 1; a++)
        for (b = 0; b <= 1; b++) {
            SAME("position", combat_position_bonus(a, b), oracle_position(a, b), "%d,%d", a, b);
            rec("position", "%d %d %d", a, b, combat_position_bonus(a, b));
            n++;
        }
    // Terrain. Walking: same as the old do.c code for every sprite, overlay
    // or not. Fighting: same as the old act.c code on plain sprites; on a
    // sprite with an overlay the old code missed the swamp (it did not mask
    // off the overlay), now it counts like it does for walking.
    for (b = 0; b <= 30; b++) {
        for (a = 20800; a <= 59720; a++) {
            unsigned int s = a, so = a | (14240u << 16);
            int t = terrain_of_sprite(s, b), to = terrain_of_sprite(so, b);

            if (a == 20830) a = 59400;
            if (a == 59440) a = 59700;
            SAME("walk", terrain_walk_cost(t), oracle_walk(s, b), "%u,%d", s, b);
            SAME("walk overlay", terrain_walk_cost(to), oracle_walk(so, b), "%u,%d", so, b);
            SAME("fight", terrain_fight_penalty(t), oracle_swamp(s), "%u", s);
            SAME("fight overlay", terrain_fight_penalty(to), oracle_swamp(s), "%u", so);
            if (b == 15 || b == 29) rec("terrain", "%u %d %s %d %d", s, b, terrain_name(t), terrain_walk_cost(t), terrain_fight_penalty(t));
            n += 4;
        }
    }
    for (a = -300; a <= 300; a++) {
        SAME("hit_chance", combat_hit_chance(a), oracle_skilldiff2percent(a / 3), "%d", a);
        SAME("skilldiff2percent", skilldiff2percent(a), oracle_skilldiff2percent(a), "%d", a);
        rec("hit_chance", "%d %d", a, combat_hit_chance(a));
        n += 2;
    }
    for (a = -50; a <= 400; a += 5)
        for (b = 3; b <= 18; b++) {
            SAME("damage", combat_hit_damage(a, b), oracle_damage(a, b), "%d,%d", a, b);
            rec("damage", "%d %d %d", a, b, combat_hit_damage(a, b));
            n++;
        }
    for (a = 0; a <= 60000; a += 1733)
        for (b = 0; b <= 600; b += 23)
            for (c = 1; c <= 20; c += 9)
                for (d = 0; d <= 100; d += 25) {
                    SAME("after_armor", combat_after_armor(a, b, c, d), oracle_armor(a, b, c, d), "%d,%d,%d,%d", a, b, c, d);
                    rec("after_armor", "%d %d %d %d %d", a, b, c, d, combat_after_armor(a, b, c, d));
                    n++;
                }
    for (a = 0; a <= 60000; a += 1733)
        for (b = 0; b <= 60000; b += 2111)
            for (c = 0; c <= 100; c += 30) {
                SAME("shield_absorb", combat_shield_absorb(a, b, c), oracle_shield(a, b, c), "%d,%d,%d", a, b, c);
                rec("shield_absorb", "%d %d %d %d", a, b, c, combat_shield_absorb(a, b, c));
                n++;
            }
    for (a = -300; a <= 300; a += 3)
        for (b = 0; b <= 2; b++)
            for (c = 1; c <= 60; c += 3) {
                SAME("speed", speed(a, b, c), oracle_speed(a, b, c), "%d,%d,%d", a, b, c);
                SAME("speed2", speed2(a, b, c), oracle_speed2(a, b, c), "%d,%d,%d", a, b, c);
                rec("speed", "%d %d %d %d %d", a, b, c, speed(a, b, c), speed2(a, b, c));
                n += 2;
            }
    // changed on purpose, 3.5 took 4%: the table of docs/economy.md, then every level with and without debt
    {
        static const int want[][2] = {{1, 0}, {9, 0}, {10, 800}, {25, 5000}, {50, 20000}, {60, 28800}, {70, 33600}, {75, 33600}, {100, 33600}, {200, 33600}};

        for (a = 0; a < (int)(sizeof(want) / sizeof(want[0])); a++) SAME("death_loss", death_loss(want[a][0], 1 << 30, 1 << 30), want[a][1], "level %d", want[a][0]);
        SAME("death_loss", death_loss(70, 100, 100), 100, "%s", "never more than he has");
        SAME("death_loss", death_loss(70, 0, 5000), 0, "%s", "nothing left");
        SAME("death_loss", death_loss(50, 1000000, 1020000), 20000 * 3 / 5, "%s", "one death behind");
    }
    for (a = 1; a <= 120; a++)
        for (b = 0; b <= 10; b++) {
            int exp = a * a * a * a;

            rec("death_loss", "%d %d %d", a, b * 7000, death_loss(a, exp, exp + b * 7000));
            n++;
        }

    // shared kill exp: one player keeps everything, a group splits a
    // slightly bigger pool, nobody who counts gets zero
    SAME("split alone", killshare_split(40, 1), 40, "40,1");
    SAME("split two", killshare_split(40, 2), 25, "40,2");
    SAME("split four", killshare_split(40, 4), 17, "40,4");
    SAME("split tiny", killshare_split(1, 8), 1, "1,8");
    SAME("split nothing", killshare_split(0, 3), 0, "0,3");
    SAME("counts 10%", killshare_counts(10, 100), 1, "10,100");
    SAME("counts 9%", killshare_counts(9, 100), 0, "9,100");
    SAME("counts none", killshare_counts(0, 0), 0, "0,0");
    SAME("counts big", killshare_counts(400000000, 2000000000), 1, "big");
    for (a = 0; a <= 120; a += 3)
        for (b = 1; b <= 9; b++) {
            rec("killshare", "%d %d %d", a, b, killshare_split(a, b));
            n++;
        }
    n += 9;

    rule_end();
    fprintf(stderr, "%d checks, %d mismatches\n", n, failures);
    return failures ? 1 : 0;
}
