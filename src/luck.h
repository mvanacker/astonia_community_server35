/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Fair randomness (Astonia 4): hit rolls drawn from a shuffled bag of ten
 * slices of the 1-100 range, so long streaks of misses (or hits) can't
 * happen while every single roll keeps exactly the odds it had before.
 * For rare things, struct luck_track does the same with one drop instead of
 * ten slices, for chances that differ from roll to roll.
 * Pure: the random source is passed in (tests/unit/luck_test.c).
 */

#ifndef LUCK_H
#define LUCK_H

#define LUCK_SLICES 10

struct luck_bag {
    unsigned char slice[LUCK_SLICES]; // slice order for this round
    unsigned char next; // next slice to use; LUCK_SLICES = refill
};

// rnd(n) returns a number from 0 to n-1.
typedef int (*luck_rnd_fn)(int n);

// A roll from 1 to 100 like die(1, 100), but from the bag: each slice of ten
// numbers comes up once per ten rolls.
int luck_d100(struct luck_bag *bag, luck_rnd_fn rnd);

// Does an attack with this chance hit? Same odds as die(1, 100) < chance.
int luck_hit(struct luck_bag *bag, luck_rnd_fn rnd, int chance);

// Rare drops. Every roll moves a player on by its chance, and each stretch of
// LUCK_UNIT (chances that add up to one drop) holds exactly one drop, at a
// place picked at random. So each roll has the chance it always had, the
// number of drops is never more than one off from what the chances add up to,
// and there are less than two such stretches between one drop and the next.
#define LUCK_UNIT (1 << 24)

struct luck_track {
    unsigned int pos; // how far into this stretch, 0 to LUCK_UNIT - 1
    unsigned int mark; // 1 + where its drop is; 0: never used, starts anywhere
};

// A roll with a chance of num in den. 1: it drops.
int luck_track(struct luck_track *t, luck_rnd_fn rnd, int num, int den);

#endif
