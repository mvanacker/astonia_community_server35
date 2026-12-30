/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Item recovery rules (Astonia 4), see docs/recovery.md: which destroyed
 * items are kept, what they are worth, and when they may be taken back. No
 * world state, so tests/unit/recoveryrule_test.c can check them.
 */

#ifndef RECOVERYRULE_H
#define RECOVERYRULE_H

#define RECOVERY_DAY (24 * 60 * 60)
#define RECOVERY_KEEP (30 * RECOVERY_DAY) // seconds a destroyed item can be taken back
#define RECOVERY_PAUSE (30 * RECOVERY_DAY) // seconds between two recoveries
#define RECOVERY_MAX 40 // items kept per character, the most valuable ones
#define RECOVERY_PER_USE RECOVERY_MAX // items one recovery may bring back; 1: a single item

#define RECOVERY_FORMAT 1 // layout of struct recovery_ppd

struct recovery_item {
    int id; // counts up per character, 0: free
    int time; // when it was destroyed
    int worth; // recovery_worth()
    int paid; // silver the trash bin gave for it
    struct item item;
};

// The character's data block DRD_RECOVERY_PPD. It is saved in the same
// database write as the inventory, so an item is always in exactly one of
// the two. Holds struct item: see docs/saves.md before changing either.
struct recovery_ppd {
    int format; // RECOVERY_FORMAT, 0: new
    int last_use; // time of the last recovery, 0: never
    int last_id;
    int dummy;
    struct recovery_item slot[RECOVERY_MAX];
};

#define RECOVERY_OK 0
#define RECOVERY_NOTHING 1 // no items named
#define RECOVERY_WAIT 2 // used less than RECOVERY_PAUSE ago
#define RECOVERY_GONE 3 // one of them isn't there (any more)
#define RECOVERY_TOOMANY 4 // more than RECOVERY_PER_USE
#define RECOVERY_NOROOM 5 // not enough free places in the backpack
#define RECOVERY_NOGOLD 6 // can't return what the bin paid
#define RECOVERY_NOTNOW 7 // dead, or the server can't do it at the moment

// What an item is worth to a player, for the order of the list only
int recovery_worth(const struct item *in);

// Is it kept when a player destroys it?
int recovery_keeps(const struct item *in);

// Forget items older than RECOVERY_KEEP
void recovery_expire(struct recovery_ppd *ppd, int now);

// Keep a destroyed item. 0: it isn't, being worthless or less than all others
int recovery_add(struct recovery_ppd *ppd, const struct item *in, int paid, int now);

// The slots in use, most valuable first. Returns how many.
int recovery_list(const struct recovery_ppd *ppd, int *slots);

// Seconds until the next recovery, 0: now
int recovery_wait(const struct recovery_ppd *ppd, int now);

// May these come back together? All or nothing: RECOVERY_OK and their slots
// and the silver to return, or the reason why not. Changes nothing.
int recovery_check(const struct recovery_ppd *ppd, const int *ids, int cnt, int room, int gold, int now, int *slots, int *price);

// They are back with the player: forget them and start the pause
void recovery_done(struct recovery_ppd *ppd, const int *slots, int cnt, int now);

// Reads "1 3 5-8" or "all" into places of a list with max entries, each
// once. Returns how many, -1: not understood or not in the list.
int recovery_parse(const char *text, int max, int *places);

#endif
