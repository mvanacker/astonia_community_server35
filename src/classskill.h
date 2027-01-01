/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The class skills of Astonia 4 as pure functions: Whirlwind, Charge,
 * Battle Standard, Frostbolt, the new Heal and the resistance after a stun
 * or freeze. Plain numbers in, plain numbers out (tests/unit/
 * classskill_test.c). Every number that balances them is in this file, and
 * tools/meta/fight.c compiles the same functions, so the duel simulator
 * always plays what the server plays. classfight.c ties them to the game.
 *
 * Damage and healing are in POWERSCALE units, before armor and shield.
 */

#ifndef CLASSSKILL_H
#define CLASSSKILL_H

#define CLASS_TICKS 24 // TICKS, which the simulator does not have

// Whirlwind: spins, each as long as one blow, that may hit everybody near
#define WHIRL_RANGE 2 // tiles, all around
#define WHIRL_COST 12 // endurance
#define WHIRL_SPINS 2 // at least, one more for every WHIRL_SPIN_SKILL
#define WHIRL_SPIN_SKILL 45
#define WHIRL_SPINS_MAX 6

// Charge: runs up to somebody and hits him hard, always
#define CHARGE_RANGE 7
#define CHARGE_COST 10 // endurance
#define CHARGE_WAIT (8 * CLASS_TICKS) // before the next one
#define CHARGE_STUN (2 * CLASS_TICKS)

// Battle Standard
#define BANNER_RANGE 3
#define BANNER_COST 15 // endurance
#define BANNER_TIME (20 * CLASS_TICKS)
#define BANNER_WAIT (30 * CLASS_TICKS) // from planting one to planting the next

// Frostbolt, cast with the Freeze skill
#define FROST_RANGE 10
#define FROST_COST 6 // mana
#define FROST_STACKS 3 // so many hits add up
#define FROST_PART 5 // each slows by a fifth of a Freeze
#define FROST_TIME (4 * CLASS_TICKS) // after the last hit
#define FROST_LOW 45 // percent of a fireball's damage on somebody who isn't slowed
#define FROST_HIGH 70 // on somebody frozen
#define FROST_AURA_RANGE 2 // tiles around the bolt on its way
#define FROST_AURA 50 // percent of the damage of a hit, and one step of the slow as well, once a bolt

// Heal: a healer is worth more to his friends than to himself
#define CLASSHEAL_COST 1 // mana for a point
#define CLASSHEAL_COST_SELF 2 // on oneself, as in 3.5
#define CLASSHEAL_PERCENT 50 // points for 100 of the skill
#define CLASSHEAL_TICKS (8 * CLASS_TICKS)
#define CLASSHEAL_STEPS 31 // it comes in so many parts, one every quarter of a second

// a stun or freeze keeps the next one off until so long after its end
#define RESIST_TIME (4 * CLASS_TICKS)

int classskill_power(int skill, int weaponskill); // the warrior's new skills grow with the weapon skill too

int whirl_spins(int power);
int whirl_percent(int power); // of a normal blow's damage
int charge_percent(int power);
int charge_stun(int power, int immunity); // 0: too weak, else as a warcry's strength, negative

int banner_bonus(int power); // on Parry, Immunity and Magic Shield
int banner_hp(int power); // hit points of the standard

int frost_slow(int skill, int immunity, int stacks); // speed, negative, 0: too weak
int frost_damage(int skill, int immunity, int slow); // slow: the speed he has lost to spells already, negative

int classheal_points(int skill, int mana, int self); // with so much mana left
int classheal_mana(int points, int self); // what they cost
// one tick of healing: health first, what is left into the magic shield. Returns what was used
int classheal_give(int points, int *hp, int hp_max, int *shield, int shield_max);

int classskill_resists(int now, int until);
int classskill_resist_until(int now, int duration);

#endif
