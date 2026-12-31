/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Combat math as pure functions: plain numbers in, plain numbers out, no
 * world state. The game code (act.c, death.c, tool.c) gathers the values
 * and calls these, so the rules can be tested on their own
 * (tests/unit/combat_test.c) and reused, e.g. by item-impact tooltips.
 */

#ifndef COMBAT_H
#define COMBAT_H

#define COMBAT_DARK_PENALTY 8 // offense/defense lost fighting someone in the dark

int combat_value(int skill, int rage);
int combat_position_bonus(int defender_faces_attacker, int attacker_behind);
int combat_hit_chance(int diff);
int combat_hit_damage(int weapon, int roll3d6);
int combat_after_armor(int dam, int armor, int armordiv, int armorper);
int combat_shield_absorb(int dam, int lifeshield, int shieldper);

int skilldiff2percent(int diff);
int speed(int speedy, int mode, int ticks);
int speed2(int speedy, int mode, int ticks);
int death_loss(int level, int exp, int exp_used);
double death_minutes(int level, int loss);

#endif
