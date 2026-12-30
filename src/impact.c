/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Item impact (Astonia 4), the pure part: expected melee damage per second,
 * see impact.h. Every number comes from the functions in combat.c, the
 * same ones act.c uses for a real swing:
 *
 *   a swing hits if a roll of 1..100 is below combat_hit_chance(diff), so it
 *   hits (chance - 1) percent of the time; a hit does combat_hit_damage(
 *   weapon, 3d6) / ATTACK_DIV, then hurt() takes off armor with
 *   combat_after_armor(dam, armor, ATTACK_DIV, 75). A swing takes
 *   speed(V_SPEED, SM_NORMAL, 12) ticks and fighters swing back to back.
 *
 * Expected values are exact here (every 3d6 roll weighted by its odds), and
 * a rate is linear in them, so no simulation is needed.
 */

#include "server.h"
#include "balance.h"
#include "combat.h"
#include "impact.h"

#define IMPACT_SWING_TICKS 12 // DUR_COMBAT_ACTION in do.c
#define IMPACT_ARMORPER 75 // armorper act.c passes to hurt() for a melee hit
#define IMPACT_MAX_AROUND 4 // combat is orthogonal: at most four foes stand next to you

int impact_swing_ticks(int speedy) {
    return speed(speedy, SM_NORMAL, IMPACT_SWING_TICKS);
}

int impact_hit_percent(int attack, int attack_rage, int defense, int defense_rage, int position_bonus) {
    int diff, chance;

    diff = combat_value(attack, attack_rage) - (combat_value(defense, defense_rage) - position_bonus);
    chance = combat_hit_chance(diff);

    // luck_d100() rolls 1..100 and the swing hits when the roll is below chance
    if (chance < 1) return 0;
    if (chance > 101) return 100;
    return chance - 1;
}

double impact_hit_damage(int weapon, int armor) {
    static int ways[19]; // number of 3d6 rolls giving each sum
    int a, b, c, s;
    double sum = 0;

    if (!ways[3]) {
        for (a = 1; a <= 6; a++)
            for (b = 1; b <= 6; b++)
                for (c = 1; c <= 6; c++) ways[a + b + c]++;
    }

    for (s = 3; s <= 18; s++) {
        int dam = combat_hit_damage(weapon, s) / ATTACK_DIV;
        dam = combat_after_armor(dam, armor, ATTACK_DIV, IMPACT_ARMORPER);
        sum += (double)ways[s] * dam;
    }

    return sum / 216.0;
}

double impact_dps(const struct impact_fighter *att, int attack, const struct impact_fighter *def, int position_bonus) {
    double per_swing;

    per_swing = impact_hit_percent(attack, att->rage, def->defense, def->rage, position_bonus) / 100.0 *
        impact_hit_damage(combat_weapon_against(att->weapon, att->held, def->level), def->armor);

    return per_swing * TICKS / impact_swing_ticks(att->speed);
}

static int round_rate(double v) {
    if (v < 0) return 0;
    return (int)(v + 0.5);
}

void impact_duel(const struct impact_fighter *me, const struct impact_fighter *foe, struct impact_result *res) {
    res->dealt = round_rate(impact_dps(me, me->offense, foe, 0));
    res->taken = round_rate(impact_dps(foe, foe->offense, me, 0));
}

void impact_pack(const struct impact_fighter *me, const struct impact_fighter *foe, int n, struct impact_result *res) {
    double dealt, taken = 0;
    int i, extra;

    if (n < 1) n = 1;
    if (n > IMPACT_MAX_AROUND) n = IMPACT_MAX_AROUND;

    // the main swing goes to the foe in front; every swing also lands a
    // surround hit on each other neighbour if the build has surround hit
    dealt = impact_dps(me, me->offense, foe, 0);
    extra = n - 1;
    if (me->surround > 0 && extra > 0) dealt += extra * impact_dps(me, me->surround, foe, 0);

    // foes stand in front, then at both sides (I don't face them), then behind
    for (i = 0; i < n; i++) {
        int bonus;

        if (i == 0) bonus = combat_position_bonus(1, 0);
        else if (i < 3) bonus = combat_position_bonus(0, 0);
        else bonus = combat_position_bonus(0, 1);
        taken += impact_dps(foe, foe->offense, me, bonus);
    }

    res->dealt = round_rate(dealt);
    res->taken = round_rate(taken);
}
