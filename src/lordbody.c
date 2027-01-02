/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * How big a demon lord is for spells, see lordbody.h.
 */

#include <stdlib.h>

#include "server.h"
#include "log.h"
#include "los.h"
#include "see.h"
#include "lordbody.h"

#define MAXLORD 128 // alive in one area at once, each hunts another player

static struct {
    int cn, serial;
} lords[MAXLORD];
static int used;

static int alive(int n) {
    int cn = lords[n].cn;

    return ch[cn].flags && ch[cn].serial == lords[n].serial && !(ch[cn].flags & CF_DEAD) && ch[cn].x;
}

void lordbody_add(int cn) {
    int n, m;

    for (n = m = 0; n < used; n++) {
        if (lords[n].cn != cn && ch[lords[n].cn].flags && ch[lords[n].cn].serial == lords[n].serial) lords[m++] = lords[n];
    }
    used = m;
    if (used == MAXLORD) {
        elog("lordbody_add: more than %d lords, %d is one tile big", MAXLORD, cn);
        return;
    }
    lords[used].cn = cn;
    lords[used++].serial = ch[cn].serial;
}

int lordbody_next(int *n) {
    while (*n < used) {
        if (alive((*n)++)) return lords[*n - 1].cn;
    }
    return 0;
}

int lordbody_is(int cn) {
    int n;

    for (n = 0; n < used; n++) {
        if (lords[n].cn == cn) return alive(n);
    }
    return 0;
}

static int dist(int x1, int y1, int x2, int y2) {
    return max(abs(x1 - x2), abs(y1 - y2));
}

static int open(int x, int y) {
    return x > 0 && x < MAXMAP - 1 && y > 0 && y < MAXMAP - 1 && !(map[x + y * MAXMAP].flags & (MF_SIGHTBLOCK | MF_TSIGHTBLOCK));
}

// from x,y inwards, ring by ring as in los.c, but not through the gap between two walls that meet at a corner
int lordbody_has(int co, int x, int y, int size) {
    int d = dist(x, y, ch[co].x, ch[co].y), ox, oy;

    if (d > size) return 0;
    if (!d) return 1;
    if (!open(x, y)) return 0;

    for (oy = -1; oy <= 1; oy++) {
        for (ox = -1; ox <= 1; ox++) {
            if (dist(x + ox, y + oy, ch[co].x, ch[co].y) != d - 1) continue;
            if (ox && oy && !open(x + ox, y) && !open(x, y + oy)) continue;
            if (lordbody_has(co, x + ox, y + oy, size)) return 1;
        }
    }
    return 0;
}

int lordbody_crossed(int cn, int co, int frx, int fry, int x, int y) {
    if (co == cn || dist(frx, fry, ch[co].x, ch[co].y) <= LORD_BODY) return 0; // his own, or from within him

    return lordbody_has(co, x, y, LORD_BODY);
}

int lordbody_stops(int cn, int frx, int fry, int x, int y) {
    int n = 0, co;

    if (dist(x, y, frx, fry) < LORD_ROOM) return 0;

    while ((co = lordbody_next(&n))) {
        if (lordbody_crossed(cn, co, frx, fry, x, y)) return co;
    }
    return 0;
}

// does he have a tile within range of x,y that is seen from fromx,fromy? sight as los_can_see() counts it
static int touches(int co, int size, int x, int y, int range, int fromx, int fromy, int sight) {
    int tx, ty;

    if (dist(x, y, ch[co].x, ch[co].y) > range + size) return 0;

    for (ty = max(y - range, ch[co].y - size); ty <= min(y + range, ch[co].y + size); ty++) {
        for (tx = max(x - range, ch[co].x - size); tx <= min(x + range, ch[co].x + size); tx++) {
            if (!lordbody_has(co, tx, ty, size)) continue;
            if ((tx == x && ty == y) || los_can_see(0, fromx, fromy, tx, ty, sight)) return 1;
        }
    }
    return 0;
}

int lordbody_blast(int co, int x, int y, int fromx, int fromy) {
    return touches(co, LORD_BODY, x, y, 1, fromx, fromy, 5);
}

int lordbody_reached(int co, int x, int y, int range) {
    return touches(co, LORD_HITBOX, x, y, range, x, y, range + 2); // it says yes to less than its distance minus one
}

int lordbody_seen(int cn, int co) {
    return lordbody_is(co) ? char_see_char_nolos(cn, co) : char_see_char(cn, co);
}
