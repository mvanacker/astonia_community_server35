/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * What a use (right click) of an item in the backpack really does, for the
 * words a client shows (Astonia 4). IF_USE alone doesn't tell: many keys have
 * it and do nothing, an orb wants another item on the cursor. Goes out in
 * spare bits of the item flags of SV_SETITEM and SV_SETCITEM, which 3.5's
 * client ignores. docs/protocol.md, "Item flags"; tests/unit/usehint_test.c
 */

#ifndef USEHINT_H
#define USEHINT_H

struct item;

#define USE_SHIFT 18 // three bits from here on
#define USE_PLAIN 0 // has IF_USE: it does something by itself. What servers before this one send, too
#define USE_NOTHING 1 // has IF_USE, but is only looked at
#define USE_ONTO 2 // only together with another item on the cursor
#define USE_SPLIT 3 // takes some off the stack
#define USE_ORB 4 // adds the magic stones of the backpack, or goes onto the item on the cursor

int use_hint(const struct item *in, int nolimit); // USE_*, 0 for an item without IF_USE

#endif
