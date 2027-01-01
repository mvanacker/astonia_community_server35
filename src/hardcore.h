/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Hardcore characters (Astonia 4): a death costs many times the normal loss,
 * there are no saves, and everything gives more exp and rare things drop more often. Chosen with /hardcore by a new
 * character; leaving is possible out of combat on a blue square, coming back
 * never.
 *
 * Everything is behind one switch, hardcore in the config, off by default:
 * then nobody can choose it, and a character who has the mark is treated like
 * everybody else.
 *
 * hardcore.c holds the rules and every number (tests/unit/hardcore_test.c),
 * hardcore_hook.c the command and the texts. docs/hardcore.md
 */

#ifndef HARDCORE_H
#define HARDCORE_H

#define HARDCORE_DEATH 25 // times the normal loss of a death (death_loss() in combat.c)
#define HARDCORE_EXP 35 // percent more exp, from everything there is
#define HARDCORE_LOOT 35 // percent better chance of the rare things he rolls for himself (rareluck.h, essence of his lords)
#define HARDCORE_LEVEL 5 // chosen below this level only
#define HARDCORE_ASK 60 // seconds to answer a question

struct hardcore_ppd {
    int since; // when he chose it, 0: never
    int left; // when he gave it up, 0: never. He can't come back
};

// What he was asked. Each of the two questions has its own word as the
// answer, so that sending the same line again never goes on.
struct hardcore_ask {
    int want; // HC_JOIN or HC_LEAVE, 0: nothing asked
    int step; // 1: the first question is open, 2: the second one
    int time;
};

enum {
    HC_JOIN = 1,
    HC_LEAVE
};

enum {
    HC_NOTHING, // no such question open, or too late
    HC_ASK1, // ask him the first time
    HC_ASK2, // and the second time
    HC_DONE // he means it
};

enum {
    HC_MAY,
    HC_OFF, // the switch is off
    HC_IS, // is one already
    HC_LEFT, // was one
    HC_SEYAN, // started over as a Seyan'Du: level 1, but not a new character
    HC_TOO_HIGH,
    HC_FIGHT, // leaving: he is in combat
    HC_PLACE // leaving: not on a blue square
};

extern int hardcore_on; // the switch

int is_hardcore(int cn); // has the mark, and the switch is on
int hardcore_loss(int level, int exp, int exp_used); // what a death costs him
int hardcore_exp(int val); // what val exp are for him
int hardcore_chance(int num); // and what num in so many are
int hardcore_may_join(unsigned long long flags, int level, const struct hardcore_ppd *p); // HC_MAY or why not
int hardcore_may_leave(int in_combat, int on_blue); // HC_MAY or why not
int hardcore_answer(struct hardcore_ask *a, const char *word, int now); // word: join, leave, yes, sure

// for everybody, hardcore or not
int player_death_loss(int cn);
int player_exp(int cn, int val); // give_exp() does this, others only to tell him how much it was
int player_chance(int cn, int num);

// ----- hardcore_hook.c -----

int hardcore_no_save(int cn); // 1: no save for him, and he was told why
void hardcore_enter(int cn); // his client is there
int hardcore_command(int cn, char *ptr); // what follows /hardcore

#endif
