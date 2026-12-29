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

void pc_group_exits(struct pc_exit *exits, int count) {
    int n, m;

    for (n = 0; n < count; n++) {
        exits[n].group = n;
        for (m = 0; m < n; m++) {
            if (exits[m].area == exits[n].area && exits[m].tx == exits[n].tx && exits[m].ty == exits[n].ty) {
                exits[n].group = exits[m].group;
                break;
            }
        }
    }
}

// a passage: the bounding box of its exits, and the border it lies on
#define SIDE_NONE 0
#define SIDE_W 1
#define SIDE_E 2
#define SIDE_N 3
#define SIDE_S 4

struct box {
    int x0, y0, x1, y1;
};

static void box_add(struct box *b, int x, int y, int first) {
    if (first || x < b->x0) b->x0 = x;
    if (first || x > b->x1) b->x1 = x;
    if (first || y < b->y0) b->y0 = y;
    if (first || y > b->y1) b->y1 = y;
}

static int box_side(const struct box *b) {
    int d[5], s, best = SIDE_NONE;

    d[SIDE_W] = b->x0 - PC_MAP_MIN;
    d[SIDE_E] = PC_MAP_MAX - b->x1;
    d[SIDE_N] = b->y0 - PC_MAP_MIN;
    d[SIDE_S] = PC_MAP_MAX - b->y1;
    for (s = SIDE_W; s <= SIDE_S; s++) {
        if (d[s] > PC_PAIR_BORDER) continue;
        if (best == SIDE_NONE || d[s] < d[best]) best = s;
    }
    return best;
}

// Chebyshev distance from a spot to a box (0 inside)
static int box_dist(const struct box *b, int x, int y) {
    int dx = 0, dy = 0;

    if (x < b->x0) dx = b->x0 - x;
    else if (x > b->x1) dx = x - b->x1;
    if (y < b->y0) dy = b->y0 - y;
    else if (y > b->y1) dy = y - b->y1;
    return dx > dy ? dx : dy;
}

static int opposite(int a, int b) {
    return (a == SIDE_W && b == SIDE_E) || (a == SIDE_E && b == SIDE_W) || (a == SIDE_N && b == SIDE_S) || (a == SIDE_S && b == SIDE_N);
}

// the edge of a passage that faces away from its border
static int inner(const struct box *b, int side) {
    switch (side) {
    case SIDE_W:
        return b->x1;
    case SIDE_E:
        return b->x0;
    case SIDE_N:
        return b->y1;
    default:
        return b->y0;
    }
}

// floor of the middle, the same on both sides (coordinates are positive)
static int middle(int lo, int hi) {
    return (lo + hi) / 2;
}

int pc_pair_exits(struct pc_exit *exits, int count, int own_area, const struct pc_link *links, int nlinks) {
    int n, m, k, g, cnt = 0, sa, sb, d, bestd, bdx, bdy, found;
    struct box a = {0, 0, 0, 0}, b = {0, 0, 0, 0};

    for (n = 0; n < count; n++) exits[n].paired = exits[n].dx = exits[n].dy = 0;

    for (g = 0; g < count; g++) {
        if (exits[g].group != g) continue; // once per passage

        for (n = g, k = 0; n < count; n++)
            if (exits[n].group == g) box_add(&a, exits[n].x, exits[n].y, !k++);
        if ((sa = box_side(&a)) == SIDE_NONE) continue;

        found = 0;
        bestd = bdx = bdy = 0;
        for (m = 0; m < nlinks; m++) { // each passage of the other area that leads here
            const struct pc_link *l = links + m;
            if (l->to_area != own_area || l->area != exits[g].area) continue;
            for (k = 0; k < m; k++) // seen this passage already
                if (links[k].to_area == own_area && links[k].area == l->area && links[k].tx == l->tx && links[k].ty == l->ty) break;
            if (k < m) continue;

            for (k = m, n = 0; k < nlinks; k++)
                if (links[k].to_area == own_area && links[k].area == l->area && links[k].tx == l->tx && links[k].ty == l->ty) box_add(&b, links[k].x, links[k].y, !n++);
            sb = box_side(&b);
            if (!opposite(sa, sb)) continue;
            if (box_dist(&b, exits[g].tx, exits[g].ty) > PC_PAIR_REACH) continue; // we arrive near their exits
            if (box_dist(&a, l->tx, l->ty) > PC_PAIR_REACH) continue; // and they arrive near ours
            d = box_dist(&b, exits[g].tx, exits[g].ty) + box_dist(&a, l->tx, l->ty);
            if (found && d >= bestd) continue;
            found = 1;
            bestd = d;
            if (sa == SIDE_W || sa == SIDE_E) {
                bdx = inner(&b, sb) - inner(&a, sa);
                bdy = middle(b.y0, b.y1) - middle(a.y0, a.y1);
            } else {
                bdy = inner(&b, sb) - inner(&a, sa);
                bdx = middle(b.x0, b.x1) - middle(a.x0, a.x1);
            }
        }
        if (!found) continue;

        for (n = g; n < count; n++) {
            if (exits[n].group != g) continue;
            exits[n].paired = 1;
            exits[n].dx = bdx;
            exits[n].dy = bdy;
            cnt++;
        }
    }
    return cnt;
}

void pc_arrival(const struct pc_exit *e, int *x, int *y) {
    int ax = e->x + e->dx, ay = e->y + e->dy;

    if (e->paired && ax >= PC_MAP_MIN && ax <= PC_MAP_MAX && ay >= PC_MAP_MIN && ay <= PC_MAP_MAX) {
        *x = ax;
        *y = ay;
    } else {
        *x = e->tx;
        *y = e->ty;
    }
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

int pc_encode_hint(unsigned char *buf, unsigned int id, int area, int mirror, unsigned int server, int port, int x, int y, const char *pass, int ex, int ey, int dx, int dy, int flags) {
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
    p += put16(buf + p, dx); // seam offset, signed: next area minus this one
    p += put16(buf + p, dy);
    buf[p++] = flags;

    return p;
}

int pc_encode_depart(unsigned char *buf, unsigned int id, int x, int y, int dir) {
    int p = 0;

    buf[p++] = PC_KIND_DEPART;
    p += put32(buf + p, id);
    p += put16(buf + p, x); // where the player will stand in the new area
    p += put16(buf + p, y);
    buf[p++] = dir;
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
