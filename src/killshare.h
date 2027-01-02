/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Shared kill exp: every player who did a fair part of the damage to a
 * monster gets a share of its kill exp, not only the one who landed the
 * last hit. In a party (party.h) the members nearby share too, whether they
 * did damage or not; docs/groups.md has the split with examples.
 */

#ifndef KILLSHARE_H
#define KILLSHARE_H

#define KILLSHARE_SLOTS 8 // players remembered per monster
#define KILLSHARE_MIN_PERCENT 10 // share of the players' damage needed to count
#define KILLSHARE_BONUS 25 // percent added to the pool per extra player
#define KILLSHARE_RANGE 16 // char_dist() from the kill, where a straight tile is 2: 8 tiles
#define KILLSHARE_PARTY_RANGE 40 // for members of a party: 20 tiles, beyond the 8 only in sight of it (docs/groups.md says why)
#define KILLSHARE_MEMORY (60 * TICKS) // a hit counts this long
#define KILLSHARE_LIFT 10 // a supporter gets exp as if the monster were at most this many levels above him

int killshare_split(int base, int players); // in combat.c (pure)
int killshare_counts(int dam, int total); // in combat.c (pure)
int killshare_party(int base, int hitters, int own, int extra); // in combat.c (pure)
int killshare_support_level(int victim, int own, int strongest); // in combat.c (pure)

void killshare_record(int victim, int attacker, int dam);
void killshare_award(int victim, int killer);
int killshare_looters(int victim, int killer, int who[]); // who finds loot in the body, the killer first; at most PARTY_MAX
// Credit for a quest: calls credit() for everybody killshare_looters() names, players only. For CDT_DEAD drivers.
void killshare_credit(int victim, int killer, void (*credit)(int victim, int cn));
int killshare_place_near(int x, int y, int cn); // the same for a place instead of a monster
int killshare_party_near(int victim, int cn); // is party member cn near enough to have a part in the kill?
int killshare_helped(int victim, int killer, int cn); // did he do a fair part of the damage, or kill it? Whatever his party and level
int killshare_most(int victim, int killer);
int killshare_mission(int victim, int killer, int (*wants)(int cn, int victim)); // whose mission the kill counts for

// In dense pents it counts for all who fight: the members of the party that did most of the damage who are near and have struck or
// healed within PARTY_FIGHT_SECONDS, whatever their level, and whoever did most of it. Without a party for him alone. Returns how many, at most PARTY_MAX.
int killshare_fighters(int victim, int killer, int who[]);

#endif
