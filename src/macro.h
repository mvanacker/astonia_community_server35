/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Whom the Macro Daemon may ask, and what the first miss costs (Astonia 4).
 * Newcomers are left alone: nobody runs a macro at level 3, and being punished
 * for a cup of coffee drives them off. base.c has the daemon himself.
 */

#ifndef MACRO_H
#define MACRO_H

#define MACRO_LEVEL 15 // not below
#define MACRO_PLAYED (60 * 60 * 5) // nor before so many seconds in the game
#define MACRO_GAP 30 // seconds between two looks at him that still count as played

struct macro_ppd {
    int nextcheck; // realtime
    int karma;
    // Astonia 4
    int played; // seconds in the game, stops counting at MACRO_PLAYED
    int last; // when that was counted
    int missed; // didn't answer once
};

void macro_played(struct macro_ppd *p, int now); // for everybody in the game, all the time
int macro_may_ask(const struct macro_ppd *p, int level, int now);
int macro_miss(struct macro_ppd *p); // he didn't answer: 1 punish him, 0 the first time, he is only logged out

#endif
