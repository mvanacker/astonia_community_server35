/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Demon Essence (Astonia 4): the rare thing demon lords leave behind, which
 * pays for force welds. One item holds any number of them, like gold and
 * silver units. See docs/forceweld.md.
 */

#ifndef ESSENCE_H
#define ESSENCE_H

#define ESSENCE_MOST 1000000 // in one stack

// For whoever hands out loot: n essences for the body of the dying monster
// cn (call it from the monster's CDT_DEAD driver, before the body is made).
// co killed it, for the telemetry; 0 if nobody did. Returns 0 if there was no
// room or no item.
int essence_drop(int cn, int co, int n);

int essence_create(int n); // a new item with n essences, 0: failed
int essence_in(int in); // how many are in this item, 0 if it holds none
int essence_count(int cn); // in the backpack and on the cursor
int essence_pay(int cn, int n); // takes n of them, or nothing and returns 0

void essence_driver(int in, int cn);

#endif
