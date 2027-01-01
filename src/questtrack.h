/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The quest log a client can draw over the game: each open quest with the step the
 * player is at, where that is, and on request the way there. The rules are in
 * queststep.h and questway.h, docs/questlog.md describes the messages.
 */

#ifndef QUESTTRACK_H
#define QUESTTRACK_H

#define QTRACK_QUESTS 100 // as MAXQUEST

// what EXT_SV_QUESTS starts with
#define QS_START 1 // empty the log; the open quests follow
#define QS_QUEST 2 // one open quest as it is now
#define QS_GONE 3 // no longer open
#define QS_WAY 4 // answer to QC_WAY
#define QS_PARTY 5 // how far the others of the party are with a quest

// what EXT_CL_QUESTS starts with
#define QC_SUBSCRIBE 1
#define QC_HIDE 2
#define QC_GUIDE 3
#define QC_WAY 4

// flags of QS_QUEST
#define QSF_READY 1 // can be handed in or reported
#define QSF_HIDDEN 2
#define QSF_KNOWN 4 // open since before the QS_START: nothing new
#define QSF_MORE 8 // the count has no end: as many as he likes

// flags of a place
#define QPF_ENTRY 1 // the way in
#define QPF_AREA 2 // somewhere in the circle

void questtrack_receive(int nr, const unsigned char *data, int len);
void questtrack_tick(int nr); // every tick for everybody in the game

#endif
