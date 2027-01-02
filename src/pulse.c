/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Rules of the Pulse spell, see pulse.h.
 */

#include "server.h"
#include "nolimit.h"
#include "pulse.h"

int pulse_works_on(int dense_demon, int player) {
    if (dense_demon) return 1;
    return PULSE_ELSEWHERE > (player ? 1 : 0);
}

int pulse_strength(int skill, int mana) {
    return max(0, min(skill, mana * PULSE_COST / POWERSCALE));
}

int pulse_cost(int strength) {
    return strength * POWERSCALE / PULSE_COST;
}

// Astonia 3: a tenth of the strength against somebody with as much Immunity as
// the caster has Pulse, as much again for every 25 points more, never less
// than a tenth of it.
int pulse_power(int skill, int strength, int immunity) {
    int percent = max(10, 100 + skill_difference(skill, immunity) * 4);

    return strength * (percent * (POWERSCALE / 100)) / 10;
}

int pulse_kills(int power, int has, int total, int weak) {
    if (has * 100LL / (total + 1) > weak) return 0;
    return power >= has;
}
