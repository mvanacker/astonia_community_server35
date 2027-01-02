/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The market (Astonia 4): one for the whole world, with a keeper in every
 * town. Players offer goods at a price for one, buy any number from the
 * cheapest offers, and pick up what they earned. Rules: marketrule.h.
 * How it works, and the messages: docs/marketplace.md.
 */

#ifndef MARKET_H
#define MARKET_H

#define MARKET_CHAT_SOLD 1050 // between areas: "<account> <gold> <units> <name>", something of his was sold

// EXT_CL_MARKET, by the first byte
enum {
    MARKET_CL_HELLO, // this client has the window
    MARKET_CL_LIST,
    MARKET_CL_LADDER,
    MARKET_CL_QUOTE,
    MARKET_CL_MINE,
    MARKET_CL_BUY,
    MARKET_CL_OFFER,
    MARKET_CL_BACK,
    MARKET_CL_TAKE,
    MARKET_CL_CLOSE,
};

// EXT_SV_MARKET, by the first byte
enum {
    MARKET_SV_OPEN,
    MARKET_SV_LIST,
    MARKET_SV_LADDER,
    MARKET_SV_QUOTE,
    MARKET_SV_MINE,
    MARKET_SV_RESULT,
    MARKET_SV_WAITS,
    MARKET_SV_CLOSED,
};

// how something went, in MARKET_SV_RESULT
enum {
    MARKET_DONE_BOUGHT = 1,
    MARKET_DONE_PRICE, // nothing bought, it costs more now: number is the new total
    MARKET_DONE_FEWER, // nothing bought, there aren't that many: number is how many there are
    MARKET_DONE_OFFERED,
    MARKET_DONE_BACK,
    MARKET_DONE_TAKEN, // number: gold in silver
    MARKET_DONE_NOT,
};

// what waits in the table pickup, by where it came from
enum {
    PICKUP_SALE = 1,
    PICKUP_BACK, // an offer taken back, or one that there was no room for
    PICKUP_BOUGHT,
    PICKUP_REFUND,
};

extern const char *const market_tables[]; // how to make them, ends with NULL

// game thread
void market_tick(void);
void market_receive(int cn, const unsigned char *data, int len);
void market_command(int cn);
void market_staff(int cn, const char *ptr, int remove); // /marketoffers <character>, /marketremove <offer>
void market_open(int cn, int keeper); // a player talks to a keeper, whose driver is in base.c
void market_chat(const char *text);

// database thread
void market_db(const char *opt1, const char *opt2);
void market_loaded(int cID); // he comes from the database, not from a game he never left

// Steps of the transaction that saves a character, see run_batch(). A step is
// what the character gives to or gets from the market's tables.
void market_trx_start(void); // also when it starts again
int market_trx_step(const char *step);
int market_trx_saved(int cID); // and what refused saves of his still owe
void market_saved(int cID); // it is written: nothing owed any more
void market_trx_end(int written);
void market_owe(const char *step); // the step was not written

#endif
