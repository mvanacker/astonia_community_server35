/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Earrings (Astonia 4, docs/earrings.md). What 3.5 wore as a cloak (slot 2,
 * IF_WN bit 14) is a pair of earrings now, with the same stats. A cape is
 * only the look of an arch, which update_char() gives by the body sprite.
 * No world state, so tests/unit/earrings_test.c can check it alone.
 */

#ifndef EARRINGS_H
#define EARRINGS_H

struct item;

#define EARRINGS_SPRITE 10335 // two gold hoops, in every client and never used by 3.5

// Turn a cape or cloak saved by an older server into earrings. Only name,
// description and sprite change. The Leopard Cloak, contraband for a quest,
// stays one but can't be worn any more. Calling it again does nothing.
// Returns 1 if the item was changed.
int earrings_convert(struct item *in);

#endif
