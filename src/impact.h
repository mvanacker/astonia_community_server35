/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Item impact (Astonia 4): expected melee damage per second dealt and taken
 * between two fighters, computed from the pure combat rules in combat.c, so
 * the numbers always follow the live rules. No world state: the caller
 * (itemimpact.c) fills in the fighters. Tested by tests/unit/impact_test.c.
 *
 * Damage is in POWERSCALE units (1000 = 1 hitpoint). Results per second
 * are rounded to whole units, so 1000 means 1.0 HP per second.
 */

#ifndef IMPACT_H
#define IMPACT_H

// A fighter's numbers as the combat code uses them (ch.value[0][...]).
struct impact_fighter {
    int offense; // V_OFFENSE: attack value of the main swing
    int defense; // V_DEFENSE
    int surround; // surround-hit attack value (get_surround_attack_skill), 0 = no surround hits
    int weapon; // V_WEAPON
    int held; // the part of it that is in the hand (held_weapon_value)
    int level;
    int armor; // V_ARMOR
    int speed; // V_SPEED
    int rage; // ch.rage during a sustained fight (POWERSCALE units), 0 without rage
    int hp; // V_HP, whole hitpoints (not used by the rates, sent for reference)
};

struct impact_result {
    int dealt; // damage per second dealt, POWERSCALE units
    int taken; // damage per second taken (after armor, before magic shield), POWERSCALE units
};

// Ticks one melee swing takes (do_attack: speed(V_SPEED, SM_NORMAL, 12)).
int impact_swing_ticks(int speed);

// Chance in percent (0..100) that one swing with this attack value hits a
// defender with this defense value, given the defender's rage and the
// position bonus (combat_position_bonus) of the attacker.
int impact_hit_percent(int attack, int attack_rage, int defense, int defense_rage, int position_bonus);

// Expected damage of one hit (POWERSCALE units, after armor), averaged
// exactly over every 3d6 roll.
double impact_hit_damage(int weapon, int armor);

// Expected damage per second of attacker against defender with one kind of
// swing: attack is the attack value used (offense or surround).
double impact_dps(const struct impact_fighter *att, int attack, const struct impact_fighter *def, int position_bonus);

// One against one, facing each other.
void impact_duel(const struct impact_fighter *me, const struct impact_fighter *foe, struct impact_result *res);

// Me against n copies of foe standing around me: I hit the one in front,
// surround hits reach up to three more, and every foe swings at me, those at
// my sides and back with their position bonus.
void impact_pack(const struct impact_fighter *me, const struct impact_fighter *foe, int n, struct impact_result *res);

#endif
