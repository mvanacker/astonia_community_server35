/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#ifndef INTENT_HOOK_H
#define INTENT_HOOK_H

// Call on the first tick of a character's new action: telegraphs it to the
// players who can see the character if it is an attack on a player.
void intent_check(int cn);

struct lord_mark;

// Announce a marked attack of a demon lord (lordattack.h): to everybody who
// sees him, and to the one he hunts, who may stand around a corner.
void intent_send_marks(int cn, int co, int x, int y, const struct lord_mark *m, int cnt);

#endif
