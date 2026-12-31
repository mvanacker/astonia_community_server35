/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The class skills of Astonia 4 in the game, see classskill.h for their
 * rules and docs/classes.md. Nothing here does anything while the switch
 * (classpick_on()) is off.
 */

#ifndef CLASSFIGHT_H
#define CLASSFIGHT_H

// EXT_SV_CLASS 3: the numbers beside the skills' own (docs/protocol.md)
#define CLASS_SEES_RESIST 1 // no stun or freeze takes hold of him
#define CLASS_SEES_CHILL 2 // slowed by frostbolts

// orders of a player, from player_driver.c: start the action or set error
int do_whirlwind(int cn);
int do_charge(int cn, int co, int serial);
int do_banner(int cn);
int do_frostbolt(int cn, int co, int serial);

// the end of these actions, from act()
int act_whirlwind(int cn);
int act_charge(int cn);
int act_banner(int cn);
int act_frostbolt(int cn);

void ef_frostbolt(int fn); // one tick of a bolt in the air, from tick_effect()

int classfight_action(int action); // what clients are told: they don't know the new actions

// May a stun or freeze of so many ticks take hold of co? If so, he resists
// the next ones until a while after it. Always yes with the switch off.
int classfight_stun(int co, int duration);

int classfight_heals(int cn); // the new Heal instead of 3.5's
int classfight_heal_cast(int cn, int co); // takes the mana, returns the points
void classfight_heal(int co, int points); // starts it on co
void classfight_heal_tick(int cn, int in, int pos, int cserial, int iserial); // timer

int classfight_bonus(int cn); // of the standard he stands near, for update_char()
int classfight_banner_owner(int cn); // cn is a standard: whose, 0: nobody's (any more)
void classfight_banner_driver(int cn);
void classfight_tick(int cn); // once a tick for every player

int classfight_command(int cn, char *ptr); // -1: not one of ours
void classfight_cast(int cn, int v, int co); // an order from EXT_CL_CLASS
void classfight_send(int cn); // the waiting times and the bonus, to his client

#endif
