/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Versioned character saves. The chars table stores struct character and
 * struct item as raw memory (chr and item blobs). save_version says which
 * layout a row was written with; at login save_load_check() upgrades older
 * rows step by step and refuses rows it cannot read, instead of copying
 * bytes of the wrong shape into the game.
 *
 * Changing struct character or struct item (server.h) changes their size,
 * and the build fails on the size checks in save.c until you:
 *   1. bump SAVE_VERSION and set the new SAVE_CHAR_SIZE / SAVE_ITEM_SIZE,
 *   2. add a migration from the old version to the new one in save.c,
 *   3. add a case for it to tests/unit/save_test.c.
 * Persistent player data (ppd) has no size check of its own: a struct
 * whose fields move or change meaning needs the same three steps.
 * See docs/saves.md.
 */

#ifndef SAVE_H
#define SAVE_H

#define SAVE_VERSION 5 // layout written by this server
#define SAVE_ITEM_VERSION 1 // oldest version whose struct item is still today's (graves hold only items)
#define SAVE_CHAR_SIZE 1028 // sizeof(struct character) at SAVE_VERSION, 32-bit build
#define SAVE_ITEM_SIZE 252 // sizeof(struct item) at SAVE_VERSION, 32-bit build

struct save_blobs {
    unsigned char *chr; // struct character (only the flags for a new character)
    int chr_len;
    unsigned char *itm; // one struct item per filled inventory slot, then citem
    int itm_len;
    unsigned char *ppd; // persistent player data: (ID, size, data) records
    int ppd_len;
};

const char *save_load_check(int version, struct save_blobs *b);

// The Long Tunnel (docs/long_tunnel.md) is gone, but characters may still be
// saved in it. They come back in the hut its entrance was in.
#define CLOSED_AREA 33
#define CLOSED_AREA_TO 15
#define CLOSED_AREA_X 225
#define CLOSED_AREA_Y 61

struct character;
int save_open_area(int area); // the area somebody saved in this one belongs to now
void save_leave_closed(struct character *c, int was_in); // was_in: the area his row named

#endif
