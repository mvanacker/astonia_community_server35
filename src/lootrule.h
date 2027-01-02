/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Looting rules (Astonia 4): which items are trash and which tiles are in
 * reach. No world state, so tests/unit/lootrule_test.c can check them.
 */

#ifndef LOOTRULE_H
#define LOOTRULE_H

// What a player switched on, see docs/looting.md. Also the bits on the wire.
#define LOOT_AREA 1 // opening a body opens those close to it, too
#define LOOT_AUTO 2 // pick up by itself
#define LOOT_LOWGEAR 4 // trash: iron and steel gear
#define LOOT_NOSTATS 8 // trash: gear that adds nothing
#define LOOT_FLASKS 16 // trash: empty flasks
#define LOOT_JUNK 32 // trash: other worthless things
#define LOOT_TRASH (LOOT_LOWGEAR | LOOT_NOSTATS | LOOT_FLASKS | LOOT_JUNK)
#define LOOT_DESTROY 64 // trash is destroyed, not left on the body; only while LOOT_AUTO is on
#define LOOT_ALL 127
#define LOOT_CHOSEN 256 // only in the save: the player has set the switches
#define LOOT_START LOOT_AREA // until then

#define LOOT_MAXVALUE (25 * 100) // nothing worth more is trash: looting never destroys it by itself, only the player with the trash bin

#define LOOT_TRIFLE (10 * 100) // and looting destroys nothing worth more than this: it stays on the body

#define LOOT_REACH 4 // steps from the opened body, or from the player

// Which kinds of trash an item is, 0: none, keep it. Anything not known for
// certain is kept. The one judgement for looting and for destroying.
int loot_trash(const struct item *in);

// May looting destroy it for somebody with these switches? The one rule for
// that: trash he named, no gear with stats, worth a trifle at most.
int loot_destroys(const struct item *in, int flags);

// Marks the tiles that can be walked to from the middle of a square with
// 2 * LOOT_REACH + 1 tiles a side, in at most LOOT_REACH steps. blocked and
// reach are [y][x]. A diagonal step needs one of the two tiles beside it.
#define LOOT_SIDE (2 * LOOT_REACH + 1)
void loot_reach(const unsigned char blocked[LOOT_SIDE][LOOT_SIDE], unsigned char reach[LOOT_SIDE][LOOT_SIDE]);

#endif
