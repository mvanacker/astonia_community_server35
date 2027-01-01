/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Gear caps, see gearcap.h. The cap of a character is remembered and not
 * looked up in update_char(), because itemimpact.c calls that for a player
 * who is taken off the map.
 */

#include <string.h>

#include "server.h"
#include "area.h"
#include "client.h"
#include "create.h"
#include "gearcap.h"
#include "gearrule.h"
#include "log.h"
#include "talk.h"

static struct {
    unsigned int serial;
    int cap;
} known[TOTAL_MAXCHARS];

#define DUNGEONS 64 // most of them in area 14

static int dungeon_depth[DUNGEONS], dungeon_cols = 4, dungeon_size = 61; // random.c's, until somebody says otherwise

void gearcap_grid(int cols, int size) {
    if (cols < 1 || cols * cols > DUNGEONS) return;
    bzero(dungeon_depth, sizeof(dungeon_depth));
    dungeon_cols = cols;
    dungeon_size = size;
}

void gearcap_dungeon(int nr, int depth) {
    if (nr >= 0 && nr < DUNGEONS) dungeon_depth[nr] = depth;
}

int gearcap(int cn) {
    return known[cn].serial == ch[cn].serial ? known[cn].cap : 0;
}

static int cap_here(int cn) {
    int x = ch[cn].x - 2, y = ch[cn].y - 2, nr, level;

    switch (areaID) {
    case 14: // random dungeons
        if (x < 0 || y < 0 || x >= dungeon_cols * dungeon_size || y >= dungeon_cols * dungeon_size) return 0;
        nr = x / dungeon_size + y / dungeon_size * dungeon_cols;
        return dungeon_depth[nr] ? cap_in_dungeon(dungeon_depth[nr]) : 0;
    case 22: // labyrinth
        if ((level = get_section_level(ch[cn].x, ch[cn].y))) return cap_in_lab(level);
        return gearcap(cn); // a corridor that belongs to no part
    }
    return 0;
}

static int loses(int cn, int cap) {
    int n, in;

    for (n = 0; n < 12; n++) {
        if ((in = ch[cn].item[n]) && gear_highest(it + in) > cap) return 1;
    }
    return 0;
}

void gearcap_tick(int cn) {
    int cap;

    if (cn < 1 || cn >= MAXCHARS || !ch[cn].x || !(ch[cn].flags & CF_PLAYER)) return;

    cap = cap_here(cn);
    if (cap == gearcap(cn)) return;

    known[cn].serial = ch[cn].serial;
    known[cn].cap = cap;
    update_char(cn);
    if (cap && loses(cn, cap)) log_char(cn, LOG_SYSTEM, 0, "\260c3The magic of this place holds your gear back: no item gives more than +%d to a stat here.", cap);
}
