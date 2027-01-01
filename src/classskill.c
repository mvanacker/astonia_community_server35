/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The class skills of Astonia 4: the rules, see classskill.h. Integers
 * only, so that the simulator gets the very same results.
 */

#include "balance.h"
#include "classskill.h"
#include "nolimit.h"

static int at_most(int a, int b) {
    return a < b ? a : b;
}

int classskill_power(int skill, int weaponskill) {
    return (2 * skill + weaponskill) / 3;
}

int whirl_spins(int power) {
    return at_most(WHIRL_SPINS_MAX, WHIRL_SPINS + power / WHIRL_SPIN_SKILL);
}

int whirl_percent(int power) {
    return at_most(150, 100 + power / 4);
}

int charge_percent(int power) {
    return at_most(250, 150 + power / 2);
}

// balance.c warcry_value()
int charge_stun(int power, int immunity) {
    int p;

    if (skill_difference(power, immunity) < -50) return 0;
    p = skilldiff2percent(skill_difference(power, immunity));

    return -(p * (400 + p) / 400);
}

int banner_bonus(int power) {
    return 5 + power * 15 / 100;
}

int banner_hp(int power) {
    return 20 + power / 2;
}

int frost_slow(int skill, int immunity, int stacks) {
    if (skill_difference(skill, immunity) < -50 || stacks < 1) return 0;

    return -2 * skilldiff2percent(skill_difference(skill, immunity)) * at_most(stacks, FROST_STACKS) / FROST_PART;
}

int frost_damage(int skill, int immunity, int slow) {
    int p = skilldiff2percent(skill_difference(skill, immunity)), frozen, dam;

    frozen = slow < 0 ? at_most(100, -slow * 100 / (2 * p)) : 0; // percent of what this caster's Freeze would do
    dam = p * 10 * FIREBALL_DAMAGE * (400 + skill) / 400;

    return dam * (FROST_LOW + (FROST_HIGH - FROST_LOW) * frozen / 100) / 100;
}

int classheal_points(int skill, int mana, int self) {
    return at_most(skill * 10 * CLASSHEAL_PERCENT, mana / (self ? CLASSHEAL_COST_SELF : CLASSHEAL_COST));
}

int classheal_mana(int points, int self) {
    return points * (self ? CLASSHEAL_COST_SELF : CLASSHEAL_COST);
}

int classheal_give(int points, int *hp, int hp_max, int *shield, int shield_max) {
    int a = at_most(points, hp_max - *hp), b;

    if (a < 0) a = 0;
    *hp += a;
    b = at_most(points - a, shield_max - *shield);
    if (b < 0) b = 0;
    *shield += b;

    return a + b;
}

int classskill_resists(int now, int until) {
    return now < until;
}

int classskill_resist_until(int now, int duration) {
    return now + duration + RESIST_TIME;
}
