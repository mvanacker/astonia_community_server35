/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Pulse, the mage spell of Astonia 3 (Astonia 4 brings it back): it finishes
 * weakened enemies around the caster and turns the life they had left into
 * mana. All numbers are Astonia 3's. The rules here know no world state, so
 * tests/unit/pulse_test.c can check them; the spell itself is act_pulse().
 *
 * - It reaches everybody within PULSE_RANGE tiles (a square) the caster sees.
 * - An enemy with more than PULSE_WEAK percent of his life and magic shield
 *   left, or more than the spell takes, isn't touched at all.
 * - Whoever is touched dies, and what he had left becomes the caster's mana.
 * - Strength is the caster's Pulse, or what his mana pays for: an eighth of a
 *   point of mana per point.
 *
 * In Astonia 4 it works like Astonia 3's weapons (weaponrule.h) only against
 * the demons of dense pentagrams (demonkind.h), demon lords too.
 */

#ifndef PULSE_H
#define PULSE_H

#define PULSE_RANGE 2 // tiles
#define PULSE_WEAK 75 // percent of life and shield
#define PULSE_WEAK_DRIVER 72 // the fight driver leaves a bit of room
#define PULSE_COST 8 // strength per point of mana

// Whom it works on outside dense pentagrams. 0: nobody, 1: other monsters
// too, 2: players too, as in Astonia 3
#define PULSE_ELSEWHERE 0

// dense_demon: one of dense pentagrams, player: a player
int pulse_works_on(int dense_demon, int player);

// Strength of a spell cast with this Pulse and mana
int pulse_strength(int skill, int mana);

// Mana it costs
int pulse_cost(int strength);

// What it takes from somebody with this Immunity
int pulse_power(int skill, int strength, int immunity);

// Does it kill somebody with has of total left? weak: PULSE_WEAK or less
int pulse_kills(int power, int has, int total, int weak);

// ---- what the caster is told (pulse_hook.c) ----

#define PULSE_SEND 4 // ticks between two looks whether the list has changed
#define PULSE_TELL (TICKS * 5) // at least so long between two lines about a Pulse that found nobody
#define PULSE_LIST_LEN (1 + 64 * 2) // bytes of EXT_SV_PULSE, docs/protocol.md
#define PULSE_WORKS 1 // its first byte: Pulse works where he is
#define PULSE_NOW 2 // and would slay somebody now

int pulse_list(int cn, int range, unsigned char buf[PULSE_LIST_LEN]); // whom cn's Pulse would slay if it reached so far, returns the length
int pulse_now(int cn); // would it slay anybody now? /autopulse casts then, and the client lights the button
void pulse_tick(int nr);
void pulse_nobody(int cn); // his Pulse slew nobody

#endif
