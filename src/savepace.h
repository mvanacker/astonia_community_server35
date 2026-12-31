/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * When the next player is saved (docs/saves.md, "How often").
 */

#ifndef SAVEPACE_H
#define SAVEPACE_H

// No player in the game, connected or not, goes longer than this without a save: the most a crash can
// cost. The one number to change.
#define SAVE_INTERVAL (TICKS * 60 * 2)

// Whoever loses his connection is saved at once, unless his last save is newer than this
#define SAVE_FRESH (TICKS * 5)

// Is it time to save the one who waits longest? left: ticks until the save of
// each player is due, sorted, below 0 if late. since: ticks since the last
// player was saved this way. Asked every tick, saves come evenly spread and
// everybody gets his in time.
int save_due(const int *left, int cnt, int since);

#endif
