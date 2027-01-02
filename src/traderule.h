/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Trade between two players (Astonia 4), the part without world state: what
 * is on offer, who accepted what, and when. See docs/trade.md. trade.c ties it
 * to the game.
 */

#ifndef TRADERULE_H
#define TRADERULE_H

#define TRADE_PLACES 12 // items per side
#define TRADE_TILES 3 // no further apart, on either axis
#define TRADE_INVITE (30 * TICKS) // an invitation lasts so long
#define TRADE_ASK_WAIT (5 * TICKS) // between two invitations of the same player
#define TRADE_NO_WAIT (30 * TICKS) // after a no, until the same player may ask him again
#define TRADE_LOCK (3 * TICKS) // nobody can accept so soon after a change
#define TRADE_MARK (10 * TICKS) // a change is marked for so long
#define TRADE_MAXGOLD 2000000000u // silver: no purse gets more than this in a trade

enum { TRADE_OFFER = 1,
       TRADE_SURE = 2 }; // the two screens

// flags for one side, as in the message
#define TRADE_F_GETS_NOTHING 1
#define TRADE_F_GIVES_NOTHING 2
#define TRADE_F_TOOK_BACK 4 // the other took something back, exchanged it or lowered his gold
#define TRADE_F_CHANGED 8 // the other's offer changed since the second screen was shown last

struct trade_place {
    int in; // item number, 0: empty
    int slot; // where it is in the owner's backpack
    int marked; // tick until which it counts as changed
    struct item copy; // what it was when he offered it (trade_item_copy())
};

struct trade_side {
    struct trade_place place[TRADE_PLACES];
    unsigned int gold; // silver
    int gold_marked;
    int ok; // accepted, or confirmed on the second screen
    int took_back; // he took something back, exchanged it or lowered his gold
    int changed; // since the second screen was shown last
};

struct trade {
    int stage;
    unsigned int rev; // goes up with every change and every new screen
    int locked; // tick until which nobody can accept
    int shown; // the second screen was shown at least once
    struct trade_side side[2];
};

void trade_begin(struct trade *t, int now);

// Why may this item not be offered? A sentence with %s for its name, NULL: it may.
const char *trade_item_refused(const struct item *in);

// What is compared: everything but where the client's copy and the free list stand
void trade_item_copy(struct item *to, const struct item *in);
int trade_item_same(const struct item *copy, const struct item *in);

enum { TRADE_DONE,
       TRADE_NOTHING,
       TRADE_NOT_NOW,
       TRADE_FULL,
       TRADE_TOO_MUCH };
int trade_put(struct trade *t, int side, int slot, int in, const struct item *item, int now);
int trade_take(struct trade *t, int side, int slot, int now);
int trade_gold(struct trade *t, int side, unsigned int amount, unsigned int purse, int now);

// The owner's backpack says otherwise: item is what is at the place's slot now
// (in: its number, 0 nothing). Returns 1 if something changed. Works on both screens.
int trade_look(struct trade *t, int side, int place, int in, const struct item *item, int now);
int trade_look_gold(struct trade *t, int side, unsigned int purse, int now);

int trade_find(const struct trade *t, int side, int in); // his place with this item, -1: none
int trade_count(const struct trade *t, int side);
int trade_empty(const struct trade *t, int side); // neither items nor gold

// May this side accept (stage TRADE_OFFER) or confirm (TRADE_SURE) now? rev: what he looked at
int trade_may(const struct trade *t, int side, int stage, unsigned int rev, int now);
// He does. Returns 1 if both have now: the second screen is shown, or the exchange is due
int trade_yes(struct trade *t, int side, int now);
void trade_back(struct trade *t, int now); // to the first screen

int trade_flags(const struct trade *t, int side);

int trade_room(int spare, int gives, int gets); // places in his backpack
int trade_gold_fits(unsigned int purse, unsigned int gives, unsigned int gets);

#endif
