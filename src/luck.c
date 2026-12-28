/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Fair randomness, see luck.h.
 */

#include "luck.h"

// A fresh bag holds zeros with next == 0; treat a bag that was never filled
// (all slices zero) like an empty one so a zeroed array works as a start.
static void luck_refill(struct luck_bag *bag, luck_rnd_fn rnd) {
    int i, j;
    unsigned char t;

    for (i = 0; i < LUCK_SLICES; i++) bag->slice[i] = (unsigned char)i;
    for (i = LUCK_SLICES - 1; i > 0; i--) { // Fisher-Yates
        j = rnd(i + 1);
        t = bag->slice[i];
        bag->slice[i] = bag->slice[j];
        bag->slice[j] = t;
    }
    bag->next = 0;
}

int luck_d100(struct luck_bag *bag, luck_rnd_fn rnd) {
    int i, fresh = 1;

    if (bag->next == 0) { // never used: all zero is not a shuffled bag
        for (i = 0; i < LUCK_SLICES; i++) {
            if (bag->slice[i]) fresh = 0;
        }
        if (fresh) bag->next = LUCK_SLICES;
    }
    if (bag->next >= LUCK_SLICES) luck_refill(bag, rnd);

    // slice k covers 10k+1 .. 10k+10; any number in it is equally likely
    return bag->slice[bag->next++] * 10 + rnd(10) + 1;
}

int luck_hit(struct luck_bag *bag, luck_rnd_fn rnd, int chance) {
    return luck_d100(bag, rnd) < chance;
}
