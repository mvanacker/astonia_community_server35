/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#define ATTACK_DIV 10 // turns an average of 50 weapon value into an average of 5 damage (before armor)

#define FIREBALL_DAMAGE (85 / ATTACK_DIV) // makes it the same as weapon damage
#define STRIKE_DAMAGE (56 / ATTACK_DIV) // ...

#define RAGEMOD 4 // rage skill is divided by this before being used

int skilldiff2percent(int diff);
int tactics2skill(int val);
// Staves (docs/crafts.md): a mage with one does more damage with Fire, Lightning,
// Freeze and Pulse. The staff for level 50 has tier 6 (Staff 50), each tier
// below that costs STAFF_BEHIND. tools/builds/combat.py has the same.
#define STAFF_BONUS 10 // percent
#define STAFF_BEHIND 2
#define STAFF_PVP 0 // percent of that against players: at 25 a staff would already decide duels between mages
#define STAFF_TIERS 10
int staff_percent(int tier, int level);
int staff_damage(int cn, int co, int dam);

int unarmed_skill(int cn);
