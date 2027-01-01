/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Gear caps (Astonia 4): in the random dungeons and the labyrinth a worn item
 * can't give more to a stat than what is reasonable for the place. The
 * numbers are in gearrule.h, see docs/binding.md.
 */

#ifndef GEARCAP_H
#define GEARCAP_H

int gearcap(int cn); // most a worn item gives to one stat now, 0: no cap
void gearcap_tick(int cn); // once a tick for every player: notices where he is
void gearcap_grid(int cols, int size); // random dungeons lie in so many columns and rows, so many tiles apart
void gearcap_dungeon(int nr, int depth); // random dungeon nr was built, or collapsed: 0

#endif
