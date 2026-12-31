/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The combinations of stats an item can have (special_item.c).
 */

#ifndef SPECIAL_ITEM_H
#define SPECIAL_ITEM_H

struct special_item {
    char *name;
    int mod_index[3];
    int chance;
    unsigned long long needflag;
    int the;
};

extern struct special_item special_item[];
extern const int special_items; // how many

char *item_strength_text(int strength);

#endif
