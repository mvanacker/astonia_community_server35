/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Item impact (Astonia 4), the server glue: answers EXT_CL_ITEMIMPACT with
 * what equipping an item would do to the player's damage per second dealt
 * and taken, see docs/protocol.md. The math is in impact.c.
 */

#ifndef ITEMIMPACT_H
#define ITEMIMPACT_H

#define ITEMIMPACT_CURSOR 255 // request slot meaning the item on the mouse cursor (ch.citem)

#define ITEMIMPACT_OK 0 // numbers follow
#define ITEMIMPACT_NOREQ 1 // numbers follow, but the player doesn't meet the item's requirements yet
#define ITEMIMPACT_NOWEAR 2 // the item can't be worn (no numbers)
#define ITEMIMPACT_EMPTY 3 // no item there (no numbers)

#define ITEMIMPACT_ONE 1 // situation: one monster of your level
#define ITEMIMPACT_PACK 2 // situation: a pack of monsters of your level
#define ITEMIMPACT_PVP 3 // situation: a player like you

#define ITEMIMPACT_PACKSIZE 3 // monsters in the pack situation

// Handle an EXT_CL_ITEMIMPACT payload from player nr.
void itemimpact_request(int nr, const unsigned char *data, int len);

#endif
