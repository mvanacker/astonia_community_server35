/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Fair randomness (Astonia 4): hit rolls drawn from a shuffled bag of ten
 * slices of the 1-100 range, so long streaks of misses (or hits) can't
 * happen while every single roll keeps exactly the odds it had before.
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

#endif
