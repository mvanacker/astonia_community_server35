/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * What a player can switch, in one list for the client's settings window
 * (Astonia 4). A later option takes an id here, a line in option_list() and one
 * in option_set(), and no new message. The bytes and what each id means:
 * docs/protocol.md, "Options".
 *
 * options.c holds the rules (tests/unit/options_test.c), options_net.c talks
 * to the client.
 */

#ifndef OPTIONS_H
#define OPTIONS_H

#include "lostcon.h"

// Ids are for good: never change what one means, never use one again.
enum {
    OPT_GIFTS = 1, // starter.h
    OPT_HINTS, // hints.h
    OPT_MAXLAG, // from here on lostcon.h
    OPT_LIFE,
    OPT_MANA,
    OPT_COMBO,
    OPT_RECALL,
    OPT_WARCRY,
    OPT_SHIELD,
    OPT_PULSE,
    OPT_AUTOBLESS,
    OPT_AUTOPULSE,
    OPT_AUTOTURN,
    OPT_FOLLOW, // not CF_NOMOVE
    OPT_MAX // the last + 1
};

enum { OPT_SWITCH,
       OPT_NUMBER };

#define MAXLAG_LOW 3 // seconds
#define MAXLAG_HIGH 20
#define MAXLAG_NORMAL 10 // what check_lag() takes while nothing is set

// kinds of EXT_CL_OPTIONS
#define OPTIONS_ASK 1
#define OPTIONS_SET 2

#define OPTION_SIZE 8 // bytes of one in EXT_SV_OPTIONS

struct option {
    int id, type, value, low, high;
};

// Where the options of a character are kept, as he has them now
struct option_state {
    int gifts_off, hints_off, nomove;
    struct lostcon_ppd lost;
    int warcry, shield, pulse, bless; // has he the skill?
};

int option_list(const struct option_state *s, struct option opt[OPT_MAX]); // those that apply to him, in the order to show, returns how many
int option_set(struct option_state *s, int id, int value); // 1: done. 0: not one of his, or out of bounds
int option_pack(const struct option_state *s, unsigned char buf[1 + OPT_MAX * OPTION_SIZE]); // EXT_SV_OPTIONS, returns the length

// ----- options_net.c -----

void options_receive(int nr, const unsigned char *data, int len); // EXT_CL_OPTIONS
void options_tick(int nr); // tells the client what changed in another way

#endif
