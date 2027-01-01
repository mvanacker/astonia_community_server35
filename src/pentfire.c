/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Extra fire damage against pentagram demons, see pentfire.h.
 */

#include "server.h"
#include "nolimit.h"
#include "pentfire.h"

// tool.c immunity_reduction x FIREBALL_DAMAGE 5: one point of a spell for
// equal skill, a twentieth more per point above Immunity, a hundredth more per
// point of skill
int pentfire_v3(int skill, int immunity) {
    return max(0, 100 + skill_difference(skill, immunity) * 5 + skill) * (POWERSCALE / 100) * 5;
}

int pentfire_damage(int damage, int skill, int immunity, int demon_level) {
    int grown = min(PENTFIRE_FULL, max(PENTFIRE_FROM, demon_level)) - PENTFIRE_FROM;
    int extra = max(0, pentfire_v3(skill, immunity) - damage);

    return damage + (int)((long long)extra * PENTFIRE_PERCENT * grown / (100 * (PENTFIRE_FULL - PENTFIRE_FROM)));
}
