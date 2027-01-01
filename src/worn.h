/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * What other players wear, Astonia 4 protocol 4, EXT_SV_WORN. The old
 * protocol only sends a body sprite for a character; a 3D client needs the
 * worn items to dress it. Sent when a player character comes into view and
 * again when its gear changes (docs/protocol.md).
 *
 * worn.c has the pure parts (tests/unit/worn_test.c), worn_net.c sends.
 */

#ifndef WORN_H
#define WORN_H

#define WORN_SLOTS 12 // WN_NECK .. WN_LRING, server.h

// slots others can see: no neck, no earrings and no rings
#define WORN_VISIBLE ((1 << 1) | (1 << 3) | (1 << 4) | (1 << 5) | (1 << 6) | (1 << 7) | (1 << 8) | (1 << 10))

#define WORN_WIRE_MAX (4 + WORN_SLOTS * 5)

// A fingerprint of the visible sprites and powers, never 0 (0 means "not sent yet").
unsigned int worn_signature(const unsigned int *sprite, const unsigned char *power);

// How strong an item is enchanted, 0 to 255: its highest modifier, not counting
// armor, weapon, speed, demon, light and cold (as set_item_requirements_sub()).
int worn_power(const short *mod_index, const short *mod_value, int mods);

// Write the payload for character co to buf (WORN_WIRE_MAX bytes), returns its length.
int worn_encode(unsigned char *buf, int co, const unsigned int *sprite, const unsigned char *power);

// Tell player nr about the gear of the player characters its map shows, its own included.
void worn_send(int nr);

#endif
