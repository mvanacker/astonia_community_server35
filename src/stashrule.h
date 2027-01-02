/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The stash (Astonia 4): the depot and the bank of an account, shared by all
 * its characters. Sizes, what may go in, and how the data looks. No world
 * state, so tests/unit/stashrule_test.c can check it. See docs/stash.md.
 */

#ifndef STASHRULE_H
#define STASHRULE_H

#define STASH_FREE 4 // tabs every account has
#define STASH_TABS 40 // most tabs an account can have, the free ones included (at most 64, see stash.changed)
#define STASH_SIZE 60 // places in a tab
#define STASH_OLD_TABS 2 // what clients without the stash window see, as one depot of 120 places
#define STASH_NAME 20 // letters in the name of a tab
#define STASH_COLORS 12 // colours a tab can have, 0: none
#define STASH_ANY 255 // any tab or place with room

// Format of the tables depot (gold and the like) and stash_tab. Version 1 is
// 3.5's: everything in the column depot.data, a struct depot_ppd.
#define STASH_VERSION 2

// client -> server, the first byte of EXT_CL_STASH; docs/protocol.md has the rest
enum { STASH_CL_KNOWS, // the client has a window for it
       STASH_CL_CURSOR, // a place against the cursor
       STASH_CL_TAKE, // into the backpack
       STASH_CL_PUT, // out of the backpack
       STASH_CL_TAB, // name and colour
       STASH_CL_DEPOSIT,
       STASH_CL_WITHDRAW,
       STASH_CL_LOOK,
       STASH_CL_SORT,
       STASH_CL_CLOSE };

// server -> client, the first byte of EXT_SV_STASH
enum { STASH_SV_HEAD = 1, // state, gold and tabs
       STASH_SV_ITEMS, // places of a tab that changed
       STASH_SV_TEXT }; // why not

// the second byte of STASH_SV_HEAD
enum { STASH_IS_CLOSED, // nothing follows
       STASH_IS_COMING,
       STASH_IS_HERE,
       STASH_IS_AWAY, // another character uses it elsewhere; the next click fetches it back
       STASH_IS_LOCKED }; // can't be had right now, it is tried again

struct stash_tab {
    char name[STASH_NAME + 1];
    unsigned char color;
    struct item itm[STASH_SIZE]; // flags 0: empty
    unsigned int nr[STASH_SIZE]; // what the client calls the item, 0: empty. Not saved
};

struct stash {
    int sID;
    int gold; // the bank account, in silver
    int tokens; // payment tokens
    int graves; // things the grave keeper brought that nobody was told about yet
    unsigned long long grave_tabs; // and where he put them, a bit for each tab. Not saved
    int bought; // tabs beyond the free ones; only read here, whoever sells them writes the column
    struct stash_tab *tab[STASH_TABS]; // NULL: nothing in it and no name

    unsigned long long changed; // tabs since the last save, a bit for each
    int head; // and everything else
};

enum { STASH_YES,
       STASH_NO_ITEM, // this item may not lie in a stash
       STASH_IS_MONEY }; // goes to the gold

int stash_accepts(const struct item *in);

int stash_usable(const struct stash *st); // tabs things can be put into, counted from the first
int stash_shown(const struct stash *st); // the same, and those beyond that still hold something
int stash_used(const struct stash_tab *tab); // places taken

// The tab, made if there is none yet; NULL: no memory, or no such number
struct stash_tab *stash_tab(struct stash *st, int n);

// First empty place in the tabs from first to last. Returns 0 if there is none
int stash_room(const struct stash *st, int first, int last, int *tab, int *place);

// The number the client uses for an item: the same as long as it stays as it
// is, whoever loads it. Never 0 for an item, 0 for an empty place.
unsigned int stash_number(const struct item *in);
void stash_set(struct stash_tab *tab, int place, const struct item *in); // NULL: empty
void stash_sort(struct stash_tab *tab);

// A name as it is kept: printable letters only, no blanks around it
void stash_name(char *to, const char *from, int len); // to: STASH_NAME + 1

struct depot_ppd;
// Puts all of an old depot into the first free places. Returns how many things
// found no room (0 for an empty stash, it has room for all of them).
int stash_from_depot(struct stash *st, const struct depot_ppd *old);

void stash_free(struct stash *st);

#endif
