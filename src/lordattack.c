/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The big attacks of demon lords, see lordattack.h.
 */

#include <math.h>
#include <stdlib.h>

#include "intent.h"
#include "lordattack.h"

static int larger(int a, int b) {
    return a > b ? a : b;
}

int lord_line_length(const struct lord_mark *m) {
    return larger(abs(m->x2 - m->x1), abs(m->y2 - m->y1));
}

// n / d rounded to the nearest, halves up, d > 0
static int rounded(int n, int d) {
    n = 2 * n + d;
    d *= 2;
    return n >= 0 ? n / d : -((-n + d - 1) / d);
}

void lord_line_tile(const struct lord_mark *m, int n, int *x, int *y) {
    int len = lord_line_length(m);

    *x = m->x1;
    *y = m->y1;
    if (!len) return;
    *x += rounded((m->x2 - m->x1) * n, len);
    *y += rounded((m->y2 - m->y1) * n, len);
}

int lord_mark_hits(const struct lord_mark *m, int x, int y) {
    int n, lx, ly;

    for (n = 0; n <= lord_line_length(m); n++) {
        lord_line_tile(m, n, &lx, &ly);
        if (abs(lx - x) <= m->radius && abs(ly - y) <= m->radius) return 1;
    }
    return 0;
}

struct sketch {
    struct lord_mark *m;
    int cnt;
    int (*wall)(int x, int y);
};

static void add(struct sketch *s, int x1, int y1, int x2, int y2, int radius, int wave, int stay, int kind) {
    struct lord_mark *m;

    if (s->cnt >= LORD_MARKS) return;
    m = s->m + s->cnt++;
    m->x1 = x1;
    m->y1 = y1;
    m->x2 = x2;
    m->y2 = y2;
    m->radius = radius;
    m->ticks = LORD_WINDUP + wave * LORD_WAVE;
    m->stay = stay;
    m->kind = kind;
}

static void square(struct sketch *s, int x, int y, int wave, int kind) {
    if (!s->wall(x, y)) add(s, x, y, x, y, 1, wave, LORD_RAIN, kind);
}

// A line from x1,y1 that ends before the first wall. A shorter line may run
// over other tiles, so it is looked at again.
static void ray(struct sketch *s, int x1, int y1, int x2, int y2, int wave, int kind) {
    struct lord_mark m = {.x1 = x1, .y1 = y1, .x2 = x2, .y2 = y2};
    int n, x, y;

    for (n = 1; n <= lord_line_length(&m); n++) {
        lord_line_tile(&m, n, &x, &y);
        if (!s->wall(x, y)) continue;
        lord_line_tile(&m, n - 1, &x, &y);
        m.x2 = x;
        m.y2 = y;
        n = 0;
    }
    if (lord_line_length(&m)) add(s, x1, y1, m.x2, m.y2, 0, wave, 0, kind);
}

// A lane through x,y to both sides, along dx,dy.
static void lane(struct sketch *s, int x, int y, int dx, int dy, int radius, int wave) {
    int a, b;

    if (s->wall(x, y)) return;
    for (a = 0; a < LORD_REACH && !s->wall(x + dx * (a + 1), y + dy * (a + 1)); a++);
    for (b = 0; b < LORD_REACH && !s->wall(x - dx * (b + 1), y - dy * (b + 1)); b++);
    add(s, x + dx * a, y + dy * a, x - dx * b, y - dy * b, radius, wave, 0, INTENT_LBALL);
}

static void earth(struct sketch *s, int nr, int lx, int ly, int px, int py) {
    int n, across = abs(px - lx) >= abs(py - ly); // he comes along x: the sides are along y

    square(s, px, py, 0, INTENT_EARTHRAIN);
    switch (nr) {
    case 1: // mud to both sides
        square(s, px + (across ? 0 : 3), py + (across ? 3 : 0), 0, INTENT_EARTHMUD);
        square(s, px - (across ? 0 : 3), py - (across ? 3 : 0), 0, INTENT_EARTHMUD);
        break;
    case 2: // the five of a die
        for (n = 0; n < 4; n++) square(s, px + (n & 1 ? 3 : -3), py + (n & 2 ? 3 : -3), 0, INTENT_EARTHRAIN);
        break;
    case 3: // and then around it
        square(s, px + 3, py, 1, INTENT_EARTHRAIN);
        square(s, px - 3, py, 1, INTENT_EARTHRAIN);
        square(s, px, py + 3, 1, INTENT_EARTHRAIN);
        square(s, px, py - 3, 1, INTENT_EARTHRAIN);
        break;
    }
}

// Fireballs from him to all sides, one of them straight over px,py, or with
// between set the two beside it
static void circle(struct sketch *s, int balls, int between, int wave, int lx, int ly, int px, int py) {
    int n, dx = px - lx, dy = py - ly, dist = larger(abs(dx), abs(dy)), far;
    double angle, start, size;

    if (!dist) return;
    start = atan2(dy, dx);
    far = (LORD_REACH + dist - 1) / dist;

    for (n = 0; n < balls; n++) {
        if (!n && !between) { // straight over his tile
            ray(s, lx, ly, lx + dx * far, ly + dy * far, wave, INTENT_FIREBALL);
            continue;
        }
        angle = start + (n + between * 0.5) * 2 * M_PI / balls;
        size = LORD_REACH / fmax(fabs(cos(angle)), fabs(sin(angle)));
        ray(s, lx, ly, lx + (int)lround(cos(angle) * size), ly + (int)lround(sin(angle) * size), wave, INTENT_FIREBALL);
    }
}

static void fire(struct sketch *s, int nr, int lx, int ly, int px, int py) {
    static const struct {
        int balls, waves;
    } attack[LORD_PATTERNS] = {{8, 1}, {8, 2}, {8, 3}, {12, 2}};
    int wave;

    // every second wave goes between the balls of the one before
    for (wave = 0; wave < attack[nr].waves; wave++) circle(s, attack[nr].balls, wave & 1, wave, lx, ly, px, py);
}

static void ice(struct sketch *s, int nr, int lx, int ly, int px, int py) {
    // the first lane runs across the way between them, so stepping back or closer helps
    int dx = abs(px - lx) >= abs(py - ly) ? 0 : 1, dy = !dx;

    switch (nr) {
    case 0: // up and down, or left and right
        lane(s, px, py, dx, dy, 1, 0);
        break;
    case 1: // both, two tiles from him a narrow one, or there is no way out of a corner
        lane(s, px, py, dx, dy, larger(abs(px - lx), abs(py - ly)) == 2 ? 0 : 1, 0);
        lane(s, px, py, dy, dx, 0, 0);
        break;
    case 2: // the diagonals, then both
        lane(s, px, py, 1, 1, 0, 0);
        lane(s, px, py, 1, -1, 0, 0);
        lane(s, px, py, 1, 0, 0, 1);
        lane(s, px, py, 0, 1, 0, 1);
        break;
    case 3: // a lane, then the ones beside it
        lane(s, px, py, dx, dy, 1, 0);
        lane(s, px + 3 * dy, py + 3 * dx, dx, dy, 1, 1);
        lane(s, px - 3 * dy, py - 3 * dx, dx, dy, 1, 1);
        break;
    }
}

static void stone(struct sketch *s, int nr, int lx, int ly, int px, int py) {
    int n, dx = px - lx, dy = py - ly, far = larger(abs(dx), abs(dy));

    if (!far) return;
    dx = rounded(dx, far); // one of eight directions
    dy = rounded(dy, far);
    square(s, px, py, 0, INTENT_STRIKE);
    switch (nr) {
    case 1: // the crack runs on behind him
        for (n = 1; n <= 2 && !s->wall(px + n * 3 * dx, py + n * 3 * dy); n++) square(s, px + n * 3 * dx, py + n * 3 * dy, n, INTENT_STRIKE);
        break;
    case 2: // the five of a die
        for (n = 0; n < 4; n++) square(s, px + (n & 1 ? 3 : -3), py + (n & 2 ? 3 : -3), 0, INTENT_STRIKE);
        break;
    case 3: // and then around it
        square(s, px + 3, py, 1, INTENT_STRIKE);
        square(s, px - 3, py, 1, INTENT_STRIKE);
        square(s, px, py + 3, 1, INTENT_STRIKE);
        square(s, px, py - 3, 1, INTENT_STRIKE);
        break;
    }
    for (n = 0; n < s->cnt; n++) {
        s->m[n].ticks += LORD_QUICK - LORD_WINDUP;
        s->m[n].stay = 0;
    }
}

// Knives fly along a fan of lines, the middle one over him, in the second wave between those of the first.
static void knives(struct sketch *s, int nr, int lx, int ly, int px, int py) {
    static const struct {
        int knives, waves;
    } fan[LORD_PATTERNS] = {{3, 1}, {5, 1}, {3, 2}, {5, 2}};
    int wave, n, dx = px - lx, dy = py - ly, dist = larger(abs(dx), abs(dy)), far;
    double angle, size;

    if (!dist) return;
    far = (LORD_REACH + dist - 1) / dist;
    for (wave = 0; wave < fan[nr].waves && dist > 1; wave++) {
        for (n = -fan[nr].knives / 2; n <= fan[nr].knives / 2 - wave; n++) {
            if (!n && !wave) {
                ray(s, lx, ly, lx + dx * far, ly + dy * far, wave, INTENT_MISSILE);
                continue;
            }
            angle = atan2(dy, dx) + (n + wave * 0.5) * M_PI / 5;
            size = LORD_REACH / fmax(fabs(cos(angle)), fabs(sin(angle)));
            ray(s, lx, ly, lx + (int)lround(cos(angle) * size), ly + (int)lround(sin(angle) * size), wave, INTENT_MISSILE);
        }
    }
    if (dist == 1) { // a fan would close every way out of a corner: one knife, and then one to each side. One step is enough
        ray(s, lx, ly, lx + dx * far, ly + dy * far, 0, INTENT_MISSILE);
        for (n = -1; n <= 1 && nr; n += 2) ray(s, lx, ly, lx - n * dy * far, ly + n * dx * far, 1, INTENT_MISSILE);
    }
    for (n = 0; n < s->cnt; n++) s->m[n].ticks += LORD_QUICK - LORD_WINDUP;
}

int lord_shot(int lx, int ly, int px, int py, int (*wall)(int x, int y), struct lord_mark *m) {
    struct sketch s = {.m = m, .cnt = 0, .wall = wall};
    int dist = larger(abs(px - lx), abs(py - ly)), far;

    if (!dist) return 0;
    far = (LORD_REACH + dist - 1) / dist;
    ray(&s, lx, ly, lx + (px - lx) * far, ly + (py - ly) * far, 0, INTENT_MISSILE);
    if (s.cnt) m->ticks = LORD_QUICK;
    return s.cnt;
}

// Fire and ice in turns, never in the same wave, so one always sees which comes first.
static void hell(struct sketch *s, int nr, int lx, int ly, int px, int py) {
    int dx = abs(px - lx) >= abs(py - ly) ? 0 : 1, dy = !dx; // across the way between them, as in ice()

    switch (nr) {
    case 0: // the circle, then a lane where he stood
        circle(s, 8, 0, 0, lx, ly, px, py);
        lane(s, px, py, dx, dy, 0, 1);
        break;
    case 1: // a wide lane, then the circle
        lane(s, px, py, dx, dy, 1, 0);
        circle(s, 8, 0, 1, lx, ly, px, py);
        break;
    case 2: // the diagonals, then a closer circle
        lane(s, px, py, 1, 1, 0, 0);
        lane(s, px, py, 1, -1, 0, 0);
        circle(s, 12, 0, 1, lx, ly, px, py);
        break;
    case 3: // circle, cross, and the circle between
        circle(s, 8, 0, 0, lx, ly, px, py);
        lane(s, px, py, dx, dy, 0, 1);
        lane(s, px, py, dy, dx, 0, 1);
        circle(s, 8, 1, 2, lx, ly, px, py);
        break;
    }
}

int lord_pattern(int element, int nr, int lx, int ly, int px, int py, int (*wall)(int x, int y), struct lord_mark *m) {
    struct sketch s = {.m = m, .cnt = 0, .wall = wall};

    if (nr < 0 || nr >= LORD_PATTERNS) nr = 0;
    switch (element) {
    case LORD_EARTH:
        earth(&s, nr, lx, ly, px, py);
        break;
    case LORD_FIRE:
        fire(&s, nr, lx, ly, px, py);
        break;
    case LORD_ICE:
        ice(&s, nr, lx, ly, px, py);
        break;
    case LORD_HELL:
        hell(&s, nr, lx, ly, px, py);
        break;
    case LORD_STONE:
        stone(&s, nr, lx, ly, px, py);
        break;
    case LORD_KNIVES:
        knives(&s, nr, lx, ly, px, py);
        break;
    }
    return s.cnt;
}

int lord_first_hit(struct lord_once *o, int tick, int cn) {
    int n;

    if (o->tick != tick) {
        o->tick = tick;
        o->cnt = 0;
    }
    for (n = 0; n < o->cnt; n++)
        if (o->cn[n] == cn) return 0;
    if (o->cnt < LORD_ONCE) o->cn[o->cnt++] = cn;
    return 1;
}

int lord_pack(unsigned char *buf, const struct lord_mark *m, int cnt, int x, int y) {
    unsigned char *p = buf;
    int n;

    *p++ = (unsigned char)cnt;
    for (n = 0; n < cnt; n++, m++) {
        *p++ = (unsigned char)(m->x1 - x);
        *p++ = (unsigned char)(m->y1 - y);
        *p++ = (unsigned char)(m->x2 - x);
        *p++ = (unsigned char)(m->y2 - y);
        *p++ = (unsigned char)m->radius;
        *p++ = (unsigned char)m->ticks;
        *p++ = (unsigned char)m->stay;
        *p++ = (unsigned char)m->kind;
    }
    return p - buf;
}
