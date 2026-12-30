/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Shared kill exp: every player who did a fair part of the damage to a
 * monster gets a share of its kill exp, not only the one who landed the
 * last hit.
 */

#ifndef KILLSHARE_H
#define KILLSHARE_H

#define KILLSHARE_SLOTS 8 // players remembered per monster
#define KILLSHARE_MIN_PERCENT 10 // share of the players' damage needed to count
#define KILLSHARE_BONUS 25 // percent added to the pool per extra player
#define KILLSHARE_RANGE 16 // tiles from the kill
#define KILLSHARE_MEMORY (60 * TICKS) // a hit counts this long

int killshare_split(int base, int players); // in combat.c (pure)
int killshare_counts(int dam, int total); // in combat.c (pure)

void killshare_record(int victim, int attacker, int dam);
void killshare_award(int victim, int killer);
int killshare_most(int victim, int killer);

#endif
