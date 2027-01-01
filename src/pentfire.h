/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Extra damage of Fireball and Fire Ring against the demons of dense
 * pentagrams (demonkind.h), demon lords too: their Immunity outgrows a mage's
 * fire from about level 75 on. All numbers are here; it knows no world state,
 * so tests/unit/pentfire_test.c can check it. Called by fireball_damage().
 *
 * The extra is a share of what Astonia 3's formula gives above ours. It grows
 * in evenly with the demon's level. PENTFIRE_PERCENT 0 switches it off.
 */

#ifndef PENTFIRE_H
#define PENTFIRE_H

#define PENTFIRE_PERCENT 50 // of the difference to Astonia 3's damage
#define PENTFIRE_FROM 75 // demon level up to which there is nothing extra
#define PENTFIRE_FULL 95 // and from which there is all of it

// Damage of Astonia 3's fireball before armor
int pentfire_v3(int skill, int immunity);

// What a hit of damage (fireball_damage) at this skill does to a demon of dense pentagrams
int pentfire_damage(int damage, int skill, int immunity, int demon_level);

#endif
