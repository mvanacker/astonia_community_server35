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

int luck_track(struct luck_track *t, luck_rnd_fn rnd, int num, int den) {
    unsigned int from, to;
    long long way;
    int hit;

    if (num <= 0 || den <= 0) return 0;
    if (num >= den) return 1;

    // a new one starts anywhere in a stretch whose drop may be gone already:
    // the same odds from the first roll on
    if (!t->mark || t->mark > LUCK_UNIT || t->pos >= LUCK_UNIT) {
        t->pos = rnd(LUCK_UNIT);
        t->mark = 1 + rnd(LUCK_UNIT);
    }

    way = (long long)num * LUCK_UNIT;
    from = t->pos;
    to = from + (unsigned int)(way / den) + (rnd(den) < way % den); // what is left over is rolled for, so nothing is rounded away

    hit = t->mark > from && t->mark <= to;
    if (to >= LUCK_UNIT) {
        to -= LUCK_UNIT;
        t->mark = 1 + rnd(LUCK_UNIT);
        if (t->mark <= to) {
            if (hit) t->mark = to + 1; // two at once: the second comes with the next roll
            else hit = 1;
        }
    }
    t->pos = to;
    return hit;
}
