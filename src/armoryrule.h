/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Clan armories (Astonia 4), the part without world state and database: the
 * numbers, and how an item becomes the clan's and a member's for a while. See
 * docs/armory.md.
 */

#ifndef ARMORYRULE_H
#define ARMORYRULE_H

#define ARMORY_SIZE 40 // items per clan
#define ARMORY_LOANS 3 // items one member can have at a time
#define ARMORY_RANK_BORROW 0 // clan rank (0 to 4) needed to borrow
#define ARMORY_RANK_RECALL 3 // to call an item back from another member
#define ARMORY_RANK_DESTROY 4 // to throw one away for good

struct item;

// May a character of this account give the item to the clan? GEAR_... of gearrule.h
int armory_accepts(const struct item *in, unsigned int account);

void armory_keep(struct item *in); // makes it the clan's: no owner, no place in the world

// Makes a copy for a member out of the clan's item. It can only be worn and
// handed back, and is worth nothing once the loan is over.
void armory_lend(struct item *in, unsigned int nr, unsigned int loan, unsigned int account);

// What the member did to its condition while he had it, within reason
int armory_quality(const struct item *kept, int quality);

#endif
