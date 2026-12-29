/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Area pre-connect, pure parts. See preconnect_logic.h.
 */

#include <string.h>
#include <strings.h>
#include <stdlib.h>

#include "preconnect_logic.h"

int pc_may_pass(const struct pc_exit *e, const struct pc_who *w) {
    if (e->branonly && !(w->bran && w->arch)) return 0;
    if (e->archonly && !w->arch) return 0;
    if (e->max_level && w->level > e->max_level) return 0;
    if (w->level < e->min_level) return 0;
    return 1;
}

int pc_pick_exit(const struct pc_exit *exits, int count, const struct pc_who *w, int radius) {
    int n, d, best = -1, bestd = radius + 1;

    for (n = 0; n < count; n++) {
        d = abs(exits[n].x - w->x);
        if (abs(exits[n].y - w->y) > d) d = abs(exits[n].y - w->y);
        if (d >= bestd) continue;
        if (!pc_may_pass(exits + n, w)) continue;
        best = n;
        bestd = d;
    }
    return best;
}

int pc_pass_wellformed(const char *pass, int len) {
    int n;

    if (len != PC_PASS_LEN) return 0;
    for (n = 0; n < len; n++) {
        if (!((pass[n] >= 'a' && pass[n] <= 'z') || (pass[n] >= '0' && pass[n] <= '9'))) return 0;
    }
    return 1;
}

void pc_make_pass(const unsigned char *rnd, char *out) {
    static const char set[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    int n;

    for (n = 0; n < PC_PASS_LEN; n++) out[n] = set[rnd[n] % 36];
    out[PC_PASS_LEN] = 0;
}

int pc_check_pass(const struct pc_pass *row, const char *name, unsigned int ip, int area, int mirror, int now) {
    if (!row) return PC_BAD_UNKNOWN;
    if (row->used) return PC_BAD_USED;
    if (now > row->expires) return PC_BAD_EXPIRED;
    if (row->to_area != area || row->to_mirror != mirror) return PC_BAD_AREA;
    if (strcasecmp(row->name, name)) return PC_BAD_NAME;
    if (row->ip != ip) return PC_BAD_IP;
    return PC_OK;
}

const char *pc_reason(int code) {
    switch (code) {
    case PC_OK:
        return "ok";
    case PC_BAD_UNKNOWN:
        return "unknown pass";
    case PC_BAD_USED:
        return "pass already used";
    case PC_BAD_EXPIRED:
        return "pass expired";
    case PC_BAD_AREA:
        return "pass is for another area";
    case PC_BAD_NAME:
        return "pass is for another character";
    case PC_BAD_IP:
        return "pass used from another address";
    case PC_BAD_FORMAT:
        return "malformed pass";
    default:
        return "?";
    }
}

static int put16(unsigned char *p, int v) {
    p[0] = v & 255;
    p[1] = (v >> 8) & 255;
    return 2;
}

static int put32(unsigned char *p, unsigned int v) {
    p[0] = v & 255;
    p[1] = (v >> 8) & 255;
    p[2] = (v >> 16) & 255;
    p[3] = (v >> 24) & 255;
    return 4;
}

int pc_encode_hint(unsigned char *buf, unsigned int id, int area, int mirror, unsigned int server, int port, int x, int y, const char *pass, int ex, int ey) {
    int p = 0;

    buf[p++] = PC_KIND_HINT;
    p += put32(buf + p, id);
    p += put16(buf + p, area);
    p += put16(buf + p, mirror);
    p += put32(buf + p, server);
    p += put16(buf + p, port);
    p += put16(buf + p, x);
    p += put16(buf + p, y);
    memcpy(buf + p, pass, PC_PASS_LEN);
    p += PC_PASS_LEN;
    p += put16(buf + p, ex); // the exit itself: the client lines the next area up with it
    p += put16(buf + p, ey);

    return p;
}

int pc_encode_id(unsigned char *buf, int kind, unsigned int id) {
    buf[0] = kind;
    put32(buf + 1, id);
    return 5;
}

int pc_encode_viewer(unsigned char *buf, int x, int y) {
    buf[0] = PC_KIND_VIEWER;
    put16(buf + 1, x);
    put16(buf + 3, y);
    return 5;
}
