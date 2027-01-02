/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Fair randomness for rare drops (Astonia 4): which rolls draw from a
 * player's own luck (struct luck_track, luck.h) instead of plain dice.
 * docs/fair-randomness.md has the rules and why they can't be played.
 */

#ifndef RARELUCK_H
#define RARELUCK_H

#include "luck.h"

// One track for all drops that are worth the same, whatever monster they
// come from, and never one for drops that are not: else luck saved up on weak
// monsters would pay out on strong ones. Saved with the character: add new
// ones at the end, never move or reuse one.
#define RARE_GEAR 0 // 3.5's ring, earrings, belt, amulet or boots with a stat
#define RARE_ROLLED 1 // gear with a stat from a monster's "ritem" lines: the Ring of Light
#define RARE_ARMOR 2 // demon armor of strength 1 to 3
#define RARE_ARMORS 3
#define RARE_ANYSLOT (RARE_ARMOR + RARE_ARMORS) // dense pents' magic items of any slot, tier 1 to 10
#define RARE_TIERS 10
#define RARE_SKILLORB (RARE_ANYSLOT + RARE_TIERS) // orbs of one skill, from demon lords
#define RARE_TRACKS (RARE_SKILLORB + 1)

struct rareluck_ppd {
    struct luck_track track[RARE_TRACKS];
};

// Does player cn get it, with a chance of num in den?
int rare_roll(int cn, int track, int num, int den);
int rare_dice(int cn, int num, int den); // the same with plain dice

#endif
