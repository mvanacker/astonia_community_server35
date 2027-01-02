/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Pulse: what the caster is told, see pulse.h. Whom it slays is decided in
 * tool.c, pulse_finishes(), for the spell itself, the fight driver and here.
 */

#include <string.h>
#include <stdlib.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "ext.h"
#include "tool.h"
#include "see.h"
#include "create.h"
#include "talk.h"
#include "demonkind.h"
#include "pulse.h"

int pulse_list(int cn, int range, unsigned char buf[PULSE_LIST_LEN]) {
    int co, strength, reach, len = 1;

    buf[0] = 0;
    if (!ch[cn].value[0][V_PULSE] || (!PULSE_ELSEWHERE && !pents_dense_here())) return len;
    buf[0] = PULSE_WORKS;
    if (!(strength = pulse_cast(cn))) return len;

    for (co = getfirst_char(); co; co = getnext_char(co)) {
        if (abs(ch[co].x - ch[cn].x) > range || abs(ch[co].y - ch[cn].y) > range) continue;
        if (!pulse_finishes(cn, co, strength)) continue;
        reach = pulse_reaches(cn, co);
        if (!reach && !char_see_char(cn, co)) continue; // pulse_finishes() asks for no walls before a demon lord

        if (reach) buf[0] |= PULSE_NOW;
        if (len + 2 > PULSE_LIST_LEN) continue;
        buf[len++] = co & 255;
        buf[len++] = co >> 8;
    }
    return len;
}

int pulse_now(int cn) {
    unsigned char buf[PULSE_LIST_LEN];

    pulse_list(cn, PULSE_RANGE + 2, buf); // a demon lord is reached at the edge of his hitbox, 2 tiles from where he stands
    return (buf[0] & PULSE_NOW) != 0;
}

// EXT_SV_PULSE, when something changed
void pulse_tick(int nr) {
    unsigned char buf[PULSE_LIST_LEN];
    unsigned int sum;
    int cn, len;

    if (!player[nr] || player[nr]->client_version < EXT_PROTOCOL) return;
    if ((ticker + nr) % PULSE_SEND) return;
    if ((cn = player[nr]->cn) < 1 || cn >= MAXCHARS || !ch[cn].flags) return;
    if (!ch[cn].value[0][V_PULSE] && !player[nr]->pulse_sent) return;

    len = pulse_list(cn, DIST(nr), buf);
    sum = crc32(1, buf, len) | 1; // 0: nothing sent yet
    if (sum == player[nr]->pulse_sent) return;

    if (!ext_send(nr, EXT_SV_PULSE, buf, len)) return;
    if (!player[nr]) return; // psend() may drop the player
    player[nr]->pulse_sent = sum;
}

void pulse_nobody(int cn) {
    static int told[TOTAL_MAXCHARS], serial[TOTAL_MAXCHARS];

    if (!(ch[cn].flags & CF_PLAYER)) return;
    if (serial[cn] == ch[cn].serial && ticker - told[cn] < PULSE_TELL) return;

    serial[cn] = ch[cn].serial;
    told[cn] = ticker;
    log_char(cn, LOG_SYSTEM, 0, "Nobody near you is weak enough: your Pulse must take all the life a demon has left.");
}
