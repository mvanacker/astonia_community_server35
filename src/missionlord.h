/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The demon lord at the end of a governor's mission (docs/pentagram_quest.md).
 * When a player has slain the last demon he was sent for, a lord with that
 * demon's skills and far more health comes to him in the pentagrams. He hunts
 * that player, strikes whoever strikes him, and between his blows marks the
 * ground for attacks one can walk out of (lordattack.h). Numbers: mission.h.
 *
 * He is owed until he is slain or has killed the one he hunts. If the player
 * goes away first the lord goes too, and comes again, unhurt, after the next
 * demon of that level.
 */

#ifndef MISSIONLORD_H
#define MISSIONLORD_H

struct mission;

extern int lord_attacks; // 0: he marks no ground and only strikes. Config lord_attacks, env AS35_LORD_ATTACKS, /lords

void missionlord_owe(int cn, const struct mission *m); // cn has finished this mission in the pentagrams
void missionlord_again(int cn, int level); // cn has slain a demon of this level there
void missionlord_won(int cn); // player cn is about to die or to need a save
int missionlord_looter(int cn, int co); // whose the body of cn is when co killed him: a lord's is the hunted's, if he was paid for it

void missionlord_driver(int cn, int ret, int lastact); // called from pents.c
void missionlord_died(int cn, int co);

#endif
