/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Area looting, auto looting and trash (Astonia 4), see docs/looting.md.
 */

#ifndef LOOTING_H
#define LOOTING_H

// client -> server, the first byte of EXT_CL_LOOT
#define LOOT_CL_FLAGS 0 // ask for or set what is switched on
#define LOOT_CL_NEAR 1 // which bodies would open together with this one?
#define LOOT_CL_TAKE 2 // one item of an open body
#define LOOT_CL_TAKEALL 3 // everything but trash
#define LOOT_CL_LOOK 4 // describe an item of an open body

// server -> client, the first byte of EXT_SV_LOOT
#define LOOT_SV_FLAGS 0
#define LOOT_SV_NEAR 1
#define LOOT_SV_CONTENTS 2 // the bodies open besides the one that was clicked
#define LOOT_SV_LOOTED 3 // auto looting emptied this one

// Handle an EXT_CL_LOOT payload from player nr.
void loot_receive(int nr, const unsigned char *data, int len);

// Call once a tick for each player in the game: auto looting, and what the
// bodies around the opened one hold.
void loot_tick(int nr);

// The body cn opened on x,y is gone: which one does the window show now? The
// one it shows already, while there is something in it, else the nearest in
// reach of x,y that cn may open. 0: none, close it.
int loot_next_body(int cn, int x, int y);

// An item went from container ct straight into cn's backpack: destroys it if
// loot_destroys() says so.
void loot_picked(int cn, int in, int ct);

#endif
