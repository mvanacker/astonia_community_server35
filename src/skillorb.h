/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Orbs of a single skill (Astonia 4, after version 3's): an Orb of Parry puts
 * Parry +1 on an item that has none. Rare, and only demon lords have them.
 * How often: LORD_ORB_* in mission.h. What they may do to an item: orb_check()
 * in gearrule.c. See docs/skillorbs.md.
 */

#ifndef SKILLORB_H
#define SKILLORB_H

#define SKILLORB_TIME 30 // seconds in which the player has to use the orb again
#define SKILLORB_VALUE 100 // silver; selling one is a mistake, not an income

extern const short skillorb_stats[]; // what orbs there are, all equally likely
extern const int skillorb_cnt;

int skillorb_stat(int in); // the V_... of this orb, -1 if it is none
int skillorb_create(int stat); // a new orb, 0: failed

// For the body of the dying monster cn, like essence_drop(): an orb of a
// random skill. co gets it. Returns the orb, 0 if there was no room or no item.
int skillorb_drop(int cn, int co);

void skillorb_driver(int in, int cn);

#endif
