/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Combat math as pure functions: plain numbers in, plain numbers out, no
 * world state. The game code (act.c, death.c, tool.c) gathers the values
 * and calls these, so the rules can be tested on their own
 * (tests/unit/combat_test.c) and reused, e.g. by item-impact tooltips.
 */

#include <math.h>

#include "server.h"
#include "balance.h"
#include "btrace.h"
#include "combat.h"
#include "killshare.h"

// Offense or defense value including the rage bonus.
int combat_value(int skill, int rage) {
    return skill + (rage / RAGEMOD / POWERSCALE);
}

// How much an attack from the side or back lowers the defender's value.
int combat_position_bonus(int defender_faces_attacker, int attacker_behind) {
    int bonus = 0;

    if (!defender_faces_attacker) bonus += 4; // attacking someone from the side or back gets a bonus
    if (attacker_behind) bonus += 4; // attacking someone from the back gets an additional bonus

    return bonus;
}

// Chance in percent that an attack with this offense-defense difference hits.
int combat_hit_chance(int diff) {
    return skilldiff2percent(diff / 3);
}

// Damage of a hit before armor, in POWERSCALE units, given the 3d6 roll.
int combat_hit_damage(int weapon, int roll3d6) {
    int dam = weapon * POWERSCALE / 20 + roll3d6 * POWERSCALE;

    if (dam < 0) dam = 0;
    return dam;
}

// Damage left after armor: armor removes a flat amount, but at most
// armorper percent of the hit.
int combat_after_armor(int dam, int armor, int armordiv, int armorper) {
    int str = dam * armorper / 100;
    int flat = armor * POWERSCALE / 20 / armordiv;

    if (str > flat) dam -= flat;
    else dam -= str;
    if (dam < 0) dam = 0;

    return dam;
}

// How much of a hit the magic shield absorbs: shieldper percent of it, at
// most what the shield has left.
int combat_shield_absorb(int dam, int lifeshield, int shieldper) {
    int str = dam * shieldper / 100;

    if (lifeshield >= str) return str;
    return lifeshield;
}

int skilldiff2percent(int diff) {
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

// translate character speed into ticks
int speed(int speedy, int mode, int ticks) {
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

int speed2(int speedy, int mode, int ticks) {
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

// Exp lost by dying (Astonia 4, docs/economy.md "Death penalty"). 3.5 took 4% of everything. It is meant to cost
// playing time instead: DEATH_FACTOR is the one number to tune, the rest gives it the shape of exp per hour by level.
// Whoever is still behind from earlier deaths loses less, as in 3.5. Never more than somebody has.
#define DEATH_FACTOR 8
#define DEATH_FIRST_LEVEL 10 // nothing below

int death_loss(int level, int exp, int exp_used) {
    int loss, behind = exp_used - exp;

    if (level < DEATH_FIRST_LEVEL || exp <= 0) return 0;

    loss = DEATH_FACTOR * min(level, 70) * min(level, 60);
    if (behind > 0) loss = loss * 3 / (behind / loss + 4);

    return min(loss, exp);
}

// Minutes a normal player with typical gear needs to earn that much alone, for the telemetry: dense pentagrams and
// missions, from tools/builds/exprate.py (the "dense" of exprate.json)
double death_minutes(int level, int loss) {
    static const int per_hour[] = {17200, 17200, 28800, 45000, 65000, 102100, 133700, 186100, 249100, 273000, 336400}; // at level 0, 10, 20...
    int n = max(level, 0) / 10, last = sizeof(per_hour) / sizeof(per_hour[0]) - 1;
    double exp;

    if (n >= last) exp = per_hour[last];
    else exp = per_hour[n] + (per_hour[n + 1] - per_hour[n]) * (level - n * 10) / 10.0;

    return loss * 60 / exp;
}

// Exp each of n players gets from a kill worth base exp alone. The pool
// grows by KILLSHARE_BONUS percent per extra player, so grouping pays a
// little, then is split evenly.
int killshare_split(int base, int players) {
    int each;

    if (base <= 0) return 0;
    if (players <= 1) return base;

    each = base * (100 + KILLSHARE_BONUS * (players - 1)) / (100 * players);
    if (each < 1) each = 1;

    return each;
}

// Whether a player who did dam of the total player damage gets a share.
int killshare_counts(int dam, int total) {
    if (dam <= 0) return 0;
    return (long long)dam * 100 >= (long long)total * KILLSHARE_MIN_PERCENT;
}

// Exp for one member of a party: hitters players did the damage, own of them
// are in this party, extra more of its members are near and support. The
// party pools the shares of its own hitters plus the bonus its supporters
// add, and splits that evenly. Everybody together gets exactly the pool of
// killshare_split() for hitters + extra players, and players outside the
// party get what they would without the supporters.
int killshare_party(int base, int hitters, int own, int extra) {
    int each;

    if (base <= 0 || own <= 0) return 0;

    each = base * (own * (100 + KILLSHARE_BONUS * (hitters - 1)) + KILLSHARE_BONUS * extra * hitters) / (100 * hitters * (own + extra));
    if (each < 1) each = 1;

    return each;
}

// The monster level that counts for a party member who did no real damage,
// 0: no exp. The 10-level rule goes by the strongest member who did the
// killing, and a monster far above the supporter counts as a weaker one:
// being near a strong friend is no way to level.
int killshare_support_level(int victim, int own, int strongest) {
    if (own > victim + 10 || strongest > victim + 10) return 0;

    return victim < own + KILLSHARE_LIFT ? victim : own + KILLSHARE_LIFT;
}
