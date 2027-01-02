/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Hints for newcomers (Astonia 4), in the words of our own client: each once in
 * a character's life, at the moment it is about, and one at a time. What belongs
 * to Aston (orbs, pentagrams, metal) waits until he is strong enough to go there.
 *
 * hints.c has every text and the choice (tests/unit/hints_test.c), hints_hook.c
 * looks at what the player is doing and sends them. docs/starter-gear.md
 */

#ifndef HINTS_H
#define HINTS_H

// What the player is at, any number at once
#define HN_LOGIN (1u << 0) // just came in
#define HN_IDLE (1u << 1) // new, and nobody has given him a quest yet
#define HN_QUEST (1u << 2) // has an open quest
#define HN_DARK_HAND (1u << 3) // in the dark, an unlit torch in the hand
#define HN_DARK_BAG (1u << 4) // the same, the torch is in the backpack
#define HN_DARK_GIVEN (1u << 5) // had none, one was put into his hand
#define HN_PAIR (1u << 6) // two enemies close together in sight
#define HN_WARCRY (1u << 7) // in the woods around Cameron, and has the skill
#define HN_BLESS (1u << 8) // the same
#define HN_FLASH (1u << 9) // the same
#define HN_WOODS (1u << 10) // in the woods
#define HN_KILL (1u << 11) // an enemy of his just died
#define HN_SHOP (1u << 12) // a shop is open
#define HN_CHEST (1u << 13) // beside a chest of the first quests
#define HN_HOLDS (1u << 14) // something on the pointer for half a minute
#define HN_RAISE (1u << 15) // can raise a main skill
#define HN_REDO (1u << 16) // done with Gwendylon's skulls
#define HN_ASTON (1u << 17) // Logain has word from Aston for him
#define HN_QUIET (1u << 18) // no hint for three minutes
#define HN_POTION (1u << 19) // that, and has a potion
#define HN_GIVE (1u << 20) // stands before Lydia or Gwendylon with what she asked for

#define HINT_FIGHTER 1 // warriors and Seyan'Du
#define HINT_MAGE 2 // mages only

#define HINT_LEVEL_TRADE 8 // orbs, pentagrams and metal from here on
#define HINT_LEVEL_PAIR 12 // no more word about two at once above this

struct hint {
    int id;
    unsigned int moment; // HN_
    int hero; // HINT_, 0: everybody
    int from, to; // levels, to 0: any
    char *text; // # opens the help window, $ starts a new line, %s is his name
};

extern const struct hint hint[];
extern const int hints;

struct hints_ppd {
    int off; // /hints off
    unsigned int shown[2]; // a bit for each id
    int last; // when the last one came
    int holds; // since when something is on the pointer
    int torches; // how many he was given
};

// Which hint to show now, -1: none
int hint_pick(const struct hints_ppd *p, int level, int hero, unsigned int moments);
void hint_mark(struct hints_ppd *p, int nr);

// the game's side
void hints_check(int cn); // all the time for every player
void hints_moment(int cn, unsigned int moment); // HN_KILL, HN_GIVE
void hints_cmd(int cn, char *cmd);

#endif
