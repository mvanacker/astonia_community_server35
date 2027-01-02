/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The market (Astonia 4), the part without world state and database: the
 * numbers, what may be offered, what counts as alike, and the arithmetic of
 * prices. See docs/marketplace.md. Unit test: tests/unit/marketrule_test.c
 *
 * These functions are called from both threads, so they must not use
 * anything shared, bignumber() for instance.
 */

#ifndef MARKETRULE_H
#define MARKETRULE_H

struct item;

// ---- the numbers ----

#define MARKET_CUT 5 // percent of each sale that leave the game
#define MARKET_PLACES 30 // offers of an account, and things waiting for it, together
#define MARKET_MAX_PRICE 1000000000 // silver for one unit
#define MARKET_MAX_UNITS 100000000 // of one thing in one offer, and in one stack
#define MARKET_MAX_PURSE 2000000000 // silver one character can carry
#define MARKET_MAX_PARTS 100 // offers one purchase can be made up of
#define MARKET_RECENT (14 * 24 * 60 * 60) // seconds a sale counts for the suggested price
#define MARKET_SALES 500 // how many of them are looked at
#define MARKET_REAL_SILVER 500 // what a real amount is worth to a merchant, for the suggested price

// ---- the goods ----

enum {
    MARKET_OK,
    MARKET_NOTHING, // no such item
    MARKET_BOUND_ACCOUNT,
    MARKET_BOUND_CHAR,
    MARKET_CLAN,
    MARKET_QUEST,
    MARKET_GIFT,
    MARKET_MONEY,
    MARKET_LIT,
    MARKET_TRADED, // is in the trade window (trade.h)
    MARKET_SPECIAL, // can't be dropped, stored or kept
};
int market_accepts(const struct item *in); // MARKET_OK, or why it can't be offered
const char *market_refusal(int code);

// How many units are in this item: 1, or what the stack says
int market_units(const struct item *in);
int market_stacks(const struct item *in); // are several units one item in the backpack?
int market_stack_most(const struct item *in); // units one item can hold

// One unit of it, without anything that says where it was
void market_unit(struct item *unit, const struct item *in);
// n units out of one, for things that stack
void market_stack(struct item *in, const struct item *unit, int n);

// Sold by the unit, from all sellers together? Else piece by piece.
int market_pooled(const struct item *in);

// Two things are alike if they have the same key: name, text, look, level,
// class, every bonus and requirement, strength and complexity, merchant's
// price, what they do and what is left in them. For gear the strength is
// left out, as its key only finds what was paid for the same piece.
#define MARKET_KEY 16
void market_key(unsigned char *key, const struct item *in);

enum {
    MARKET_ALL,
    MARKET_MATERIALS, // silver, gold, stones, essence
    MARKET_ORBS,
    MARKET_POTIONS,
    MARKET_SCROLLS,
    MARKET_INGREDIENTS,
    MARKET_WEAPONS,
    MARKET_ARMOR,
    MARKET_JEWELRY,
    MARKET_OTHER,
    MARKET_CATEGORIES
};
int market_category(const struct item *in);
// Where it is worn, as bits in the order of IF_WNHEAD to IF_WNRRING, bit 12 for two hands. 0: nowhere
int market_slots(const struct item *in);

// Everything that makes one thing worth more than another that looks alike
#define MARKET_LINES 14
struct market_line {
    unsigned char type; // 1 bonus, 2 requirement, 3 note
    char text[90];
};
int market_lines(struct market_line *line, const struct item *in); // returns how many

// ---- the prices ----

// The cut of all sales of one offer so far. Of a single sale: what it is
// after it minus what it was before, so selling one by one costs the same
// as selling all at once.
long long market_cut(long long gross);

struct market_offer {
    int ID, account;
    unsigned int price; // for one
    int amount;
};

// Takes want units from the front of the list, which is sorted by price and
// age. take[] gets how many of each. Returns how many it could take, *total
// what they cost.
int market_fill(const struct market_offer *offer, int cnt, int want, int *take, long long *total);

struct market_sale { // what an account bought in one day
    int buyer, seller[2]; // from whom: the lowest and the highest ID
    unsigned int price;
    int amount;
};

enum {
    MARKET_FROM_NOTHING, // no suggestion at all
    MARKET_FROM_SALES, // what it really sold for lately
};

// How many units are more than a trifle
int market_real_amount(int merchant_value);

// What the best trader gets for one from a merchant
int market_merchants(int value);

// The suggested price for one unit: what the buyer in the middle paid. Every
// account counts the same, however much it bought, so a ring has to be as many
// as all the others to move it. 0, no suggestion: fewer than MARKET_BUYERS
// bought, only one sold, it was a trifle, or merchants pay more.
#define MARKET_BUYERS 4
unsigned int market_suggest(const struct market_sale *sale, int sales, int merchant_value);

#endif
