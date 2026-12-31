/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Class picks (Astonia 4): warriors and mages pick 2 of 4 defining skills,
 * a Seyan'Du 2 from each side. Experience can only go into chosen ones.
 * Everything is behind one switch, class_picks in the config, which is off
 * by default: then nothing in this file changes a character of today.
 *
 * A pool skill that isn't chosen has a bare value of 0, which the 3.5 rules
 * already read as "does not have this skill". A character without the
 * record below was made before the picks: he keeps all his skills, switch
 * on or off, until he asks the trainer to choose anew.
 *
 * classpick.c holds the rules (tests/unit/classpick_test.c), classchoice.c
 * the commands, the trainer and the messages. docs/classes.md
 */

#ifndef CLASSPICK_H
#define CLASSPICK_H

#define PICKS_EACH 2 // of every pool a character may use
#define PICKS_MAX 4 // a Seyan'Du's
#define PICK_POOL 4 // skills in one pool
#define PICK_LEVEL2 10 // the second pick of a pool opens at this level
#define PICK_FREE_CHANGES 1 // so many changes cost nothing
#define PICK_CHANGE_ESSENCE 1 // demon essences for each one after that, once classpick_pay() can take them

#define POOL_WARRIOR 0
#define POOL_MAGE 1
#define POOLS 2

struct classpick_ppd {
    int version; // 0: made before the picks, 1: this layout
    int changes; // how often he changed a pick
    short pick[PICKS_MAX]; // V_..., in the order they were taken, 0: empty
};

enum {
    PICK_OK,
    PICK_OFF, // the switch is off
    PICK_OLD, // made before the picks, has everything
    PICK_NOT_A_PICK, // no pool skill, or not one of his pools
    PICK_HAVE, // chosen already
    PICK_FULL, // both taken
    PICK_LEVEL, // the second one opens at PICK_LEVEL2
    PICK_NOT_CHOSEN, // to be given up, but he doesn't have it
    PICK_SAME_POOL, // a change stays on its side
    PICK_PRICE // can't pay
};

int classpick_on(void); // the switch

int classpick_skill(int pool, int n); // V_... of the nth skill in a pool
int classpick_pool(int v); // POOL_... or -1
int classpick_is_new(int v); // a skill that 3.5 does not have
int classpick_uses_pool(unsigned long long flags, int pool);
int classpick_find(const char *name, int len); // V_... or -1; any case, blanks and - don't count

int classpick_count(const struct classpick_ppd *p, int pool);
int classpick_has(const struct classpick_ppd *p, int v);
int classpick_open(const struct classpick_ppd *p, int cn, int pool); // picks he can take right now

// The ones below change ch[cn].value[1] and exp_used, never exp. The caller
// calls update_char().
void classpick_start(struct classpick_ppd *p, int cn); // a new character, or an old one who chooses anew: no picks, the exp is his to spend
void classpick_seyan(struct classpick_ppd *p, int cn); // he just became a Seyan'Du: keeps what he chose, starting over at 1
int classpick_fit(struct classpick_ppd *p, int cn); // at login: makes his skills agree with his picks and the switch, 1: changed something
int classpick_choose(struct classpick_ppd *p, int cn, int v);
int classpick_change(struct classpick_ppd *p, int cn, int from, int to); // the exp of from goes into to as far as it fits, the rest is free
int classpick_change_price(const struct classpick_ppd *p); // demon essences for the next change

// ----- classchoice.c -----

struct classpick_ppd *classpick_of(int cn); // his record, 0: none
int classpick_pay(int cn, int essence); // 0: can't
void classchoice_new(int cn);
void classchoice_login(int cn); // before update_char()
void classchoice_enter(int cn); // his client is there
void classchoice_levelup(int cn);
void classchoice_seyan(int cn);
int classchoice_command(int cn, char *ptr); // -1: not one of ours
int classchoice_trainer(int cn, const char *line, char *reply, int size); // 1: reply is the answer
// Messages (docs/protocol.md): EXT_CL_CLASS 1: ask, 2: pick, 3: change,
// 4: use. EXT_SV_CLASS 1: the state, 2: waiting times and standard.
void classchoice_receive(int nr, const unsigned char *data, int len); // EXT_CL_CLASS
void classchoice_send(int cn); // EXT_SV_CLASS

#endif
