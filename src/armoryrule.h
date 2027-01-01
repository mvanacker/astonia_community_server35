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

// client -> server, the first byte of EXT_CL_ARMORY; docs/armory.md has the rest
#define ARMORY_CL_LIST 0
#define ARMORY_CL_GIVE 1 // the item on the cursor; then 1: he was asked and is sure
#define ARMORY_CL_BORROW 2
#define ARMORY_CL_RETURN 3
#define ARMORY_CL_RECALL 4
#define ARMORY_CL_DESTROY 5
#define ARMORY_CL_LOOK 6 // describe one

// server -> client, the first byte of EXT_SV_ARMORY
#define ARMORY_SV_LIST 0
#define ARMORY_SV_TEXT 1 // what came of it, or why not, for the player to read
#define ARMORY_SV_SURE 2 // he may give what he has on the cursor: ask him

// the second byte of a list
#define ARMORY_OK 0
#define ARMORY_NO_CLAN 1
#define ARMORY_UNREACHABLE 2

// the third: what his rank allows
#define ARMORY_MAY_BORROW 1
#define ARMORY_MAY_RECALL 2
#define ARMORY_MAY_DESTROY 4

// who has an item
#define ARMORY_FREE 0
#define ARMORY_YOURS 1
#define ARMORY_LENT 2

struct item;

// One item of a list
struct armory_entry {
    unsigned int nr, sprite;
    int level, who; // needed to wear it; ARMORY_FREE ...
    int since; // seconds since it was lent
    char name[41], stats[121], borrower[41];
};
#define ARMORY_LIST_HEAD 6
#define ARMORY_ENTRY_MAX (14 + 3 + 40 + 120 + 40)

int armory_rights(int rank); // ARMORY_MAY_...
int armory_pack(unsigned char *buf, const struct armory_entry *e); // returns the bytes written

// May a character of this account give the item to the clan? GEAR_... of gearrule.h
int armory_accepts(const struct item *in, unsigned int account);

const char *armory_refusal(int code); // why not, for the player

void armory_keep(struct item *in); // makes it the clan's: no owner, no place in the world

// Makes a copy for a member out of the clan's item. It can only be worn and
// handed back, and is worth nothing once the loan is over.
void armory_lend(struct item *in, unsigned int nr, unsigned int loan, unsigned int account);

// What the member did to its condition while he had it, within reason
int armory_quality(const struct item *kept, int quality);

#endif
