/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Weapon rules (Astonia 4): weapon values and skill requirements as in
 * Astonia 3. No world state, so tests/unit/weaponrule_test.c can check them.
 *
 * Weapon value is 10 points per tier: iron 2 less, steel 0, mithril 4 more;
 * a dagger 3 less, a staff 2 less, a two-handed weapon 3 more. Tier 1 needs
 * the weapon skill at 1, tier 2 at 10, tier 10 at 90 (raised value). Items
 * store 20 per point in V_WEAPON. The tables are in zones/generic/weapons.itm.
 */

#ifndef WEAPONRULE_H
#define WEAPONRULE_H

struct item;

#define WEAPON_POINT 20 // V_WEAPON units per displayed point

// The weapon skill an item is used with (V_DAGGER ... V_TWOHAND), 0: it is no weapon
int weaponrule_skill(const struct item *in);

// The weapon skill it needs, 0: none. place gets the modifier slot.
int weaponrule_need(const struct item *in, int *place);

// V_WEAPON of a player without a weapon, from his unarmed_skill()
int weaponrule_fists(int hand);

// Outside the dense pentagrams (demonkind.h) monsters and players have the
// life and armor of 3.5, made for weapons of 20 to 25 points. So there a
// weapon counts as much as in 3.5, plus this share of the difference, in
// percent. 0: fights there are 3.5's, 100: Astonia 3's weapons in full.
#define WEAPON_ELSEWHERE 0

// What held (V_WEAPON units of the weapon in the hand) counts there. fists:
// it is what bare hands do, which in 3.5 was nothing.
int weaponrule_elsewhere(int held, int fists);

// Give a weapon made under the 3.5 rules its Astonia 3 value and requirement.
// Only the weapon value and the Defense penalty change. Calling it again
// does nothing. Returns 1 if the item was changed.
int weaponrule_convert(struct item *in);

// Hand to Hand is no skill of players any more (docs/no-hand-to-hand.md).
// Gloves for the weapon hand become a steel dagger of the best tier whose
// skill isn't above the level they ask for, with their stats. Hand to Hand on
// anything worn becomes its own weapon skill on a weapon, else Attack.
// Calling it again does nothing. Returns 1 if the item was changed.
int weaponrule_handless(struct item *in);

#endif
