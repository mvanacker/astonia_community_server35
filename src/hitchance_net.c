/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * EXT_CL_HITCHANCE: the client asks for its melee hit chance against a
 * character it sees; we answer with EXT_SV_HITCHANCE (docs/protocol.md).
 */

#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "see.h"
#include "tool.h"
#include "ext.h"
#include "hitchance.h"

#define HITCHANCE_PER_SECOND 8 // requests answered per player and second; the client sends far fewer

static int window_start[MAXPLAYER], window_count[MAXPLAYER];

void hitchance_receive(int nr, const unsigned char *data, int len) {
    unsigned char buf[HITCHANCE_WIRE_LEN];
    struct hitchance h;
    int cn, co, shown;

    if (len < 2 || nr < 1 || nr >= MAXPLAYER || !player[nr]) return;

    if (ticker - window_start[nr] >= TICKS || ticker < window_start[nr]) {
        window_start[nr] = ticker;
        window_count[nr] = 0;
    }
    if (++window_count[nr] > HITCHANCE_PER_SECOND) return;

    cn = player[nr]->cn;
    co = data[0] | (data[1] << 8);
    if (cn < 1 || cn >= MAXCHARS || co < 1 || co >= MAXCHARS || co == cn) return;

    // only for characters you see and may attack; otherwise say "none"
    shown = char_see_char(cn, co) && can_attack(cn, co);
    if (shown) hitchance_melee(cn, co, &h);

    ext_send(nr, EXT_SV_HITCHANCE, buf, hitchance_encode(buf, co, shown, shown ? &h : NULL));
}
