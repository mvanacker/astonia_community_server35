/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The stash (Astonia 4): the depot and the bank of an account, for all its
 * characters at once, also in different areas. See docs/stash.md.
 *
 * One area server holds the stash of an account at a time, and everybody of
 * the account who is there uses the same one. stash_get() fetches it from
 * wherever it is, which takes a moment: ask again a tick later, or let
 * stash_when() call back.
 *
 * Changed something in it? stash_changed(), or the change is lost.
 */

#ifndef STASH_H
#define STASH_H

#include "stashrule.h"

// The stash of cn's account if it is here now; asks for it if it isn't.
struct stash *stash_get(int cn);
// The same without asking
struct stash *stash_peek(int cn);
// It isn't here yet, but it has been asked for. 0 after a few seconds without success.
int stash_coming(int cn);

// Calls back when it is here, at once if it is already; st is NULL if it can't
// be had. Not at all if cn is gone by then. data: up to STASH_ASKED bytes, copied.
#define STASH_ASKED 32
typedef void stash_fn(int cn, struct stash *st, const unsigned char *data, int len);
void stash_when(int cn, stash_fn *fn, const void *data, int len);

// cn changed it: tab, or -1 for anything else. They are saved together from now on.
void stash_changed(struct stash *st, int tab, int cn);

// Silver from cn's purse into the bank, or back if it is negative. Returns 0
// if there isn't so much, then nothing happens.
int stash_gold(int cn, struct stash *st, int amount);
// cn pays so much out of the bank (not into his purse)
int stash_pay(int cn, struct stash *st, int amount);
// Payment tokens for an account, whether its stash is here or not
void stash_give_tokens(int sID, int cnt);

// A click in the old depot window, which shows the first two tabs. flag: 1
// take, drop or swap with the cursor, 0 look; fast: from or to the backpack
void stash_container(int cn, int nr, int flag, int fast);
// cn's depot is open. Returns 1 if his client has a window for the stash, and
// keeps that up to date. Call it every tick, stash_window_closed() otherwise
int stash_window(int cn);
void stash_window_closed(int cn);
void stash_receive(int cn, const unsigned char *data, int len); // EXT_CL_STASH

void stash_sort_command(int cn, int tab); // tab: counted from 1, 0: all
void stash_tabs_command(int cn, char *name, int bought); // staff; bought: -1 only tells

void stash_expect(int cn); // he logs in, and the grave keeper has something for him
void stash_login(int cn); // a client is connected to cn

void stash_tick(void);
void stash_chat(char *text); // STASH_CHAT_RELEASE
#define STASH_CHAT_RELEASE 1039 // message between areas: "<sID>:<area>:<mirror>", who wants it. Area 0: nobody, but read it again
void stash_shutdown(void);

// ----- for exchange.c and database.c -----

#define MAXSTASH 512 // accounts with characters in one area

int stash_leaves_with(int cn); // the number of the stash if cn is the last of his account here, else 0; it goes with his next save
void stash_save(int nr); // part of a save: batch_stash(), and the end of it if it leaves
// Database thread: a save with this stash in it was refused. Whatever its
// account did since the last one is undone: the stash is read again, and its
// characters here are sent out without being saved.
void stash_lost(int sID);
int stash_is_lost(int sID); // until it is read again
void stash_db(char *opt1, char *opt2); // DT_STASH

#endif
