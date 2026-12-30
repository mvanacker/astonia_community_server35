/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * What other players wear: sending it (EXT_SV_WORN), see worn.h.
 *
 * Worn items change in dozens of places, and player_map() skips sectors
 * where nothing moved, so this doesn't hook either: right after the map it
 * compares every player character the client is shown with what the client
 * was told last. That also catches a torch being lit.
 */

#include <stdlib.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "create.h"
#include "ext.h"
#include "worn.h"

void worn_send(int nr) {
    unsigned char buf[WORN_WIRE_MAX];
    unsigned char power[WORN_SLOTS];
    unsigned int sprite[WORN_SLOTS], sig;
    int cn, co, x, y, n, in;

    if (!player[nr] || player[nr]->client_version < EXT_PROTOCOL) return;
    if (!(cn = player[nr]->cn)) return;

    for (co = getfirst_char(); co; co = getnext_char(co)) {
        if (!(ch[co].flags & CF_PLAYER)) continue;

        x = ch[co].x - ch[cn].x + DIST(nr);
        y = ch[co].y - ch[cn].y + DIST(nr);
        if (x < 0 || y < 0 || x > DIST(nr) * 2 || y > DIST(nr) * 2) continue;
        // only what the map already shows: line of sight, light and invisibility are settled there
        if (player[nr]->cmap[x + y * (DIST(nr) * 2 + 1)].cn != co) continue;

        for (n = 0; n < WORN_SLOTS; n++) {
            in = ch[co].item[n];
            sprite[n] = in ? it[in].sprite : 0;
            power[n] = in ? worn_power(it[in].mod_index, it[in].mod_value, MAXMOD) : 0;
        }

        sig = worn_signature(sprite, power);
        if (player[nr]->wornsig[co] == sig) continue;

        if (!ext_send(nr, EXT_SV_WORN, buf, worn_encode(buf, co, sprite, power))) return;
        if (!player[nr]) return; // psend() may drop the player
        player[nr]->wornsig[co] = sig;
    }
}
