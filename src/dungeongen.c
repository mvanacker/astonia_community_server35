/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Random dungeons: types, layouts, and what makes a layout good, see
 * dungeon.h. No world state, the same seed always gives the same dungeon.
 */

#include <stdlib.h>
#include <string.h>

#include "dungeon.h"
#include "lordattack.h"

#define LENGTH(a) ((int)(sizeof(a) / sizeof((a)[0])))

// ---- what there is: a new type is an entry here and its monsters in zones/14/dungeon.chr ----

static const struct dun_group crypt_group[] = {
    {30, {DUNK_SWARM, DUNK_SWARM, DUNK_SWARM, DUNK_SWARM, DUNK_SWARM}},
    {20, {DUNK_PLAIN, DUNK_SWARM, DUNK_SWARM, DUNK_SWARM}},
    {20, {DUNK_SWARM, DUNK_SWARM, DUNK_SWARM, DUNK_CASTER}},
    {15, {DUNK_BRUTE, DUNK_SWARM, DUNK_SWARM}},
    {10, {DUNK_PLAIN, DUNK_PLAIN, DUNK_CASTER}},
    {5, {DUNK_BRUTE, DUNK_BRUTE}},
};

const struct dun_type dun_type[] = {
    {"Crypt", "crypt_lord", "Skelly Lord", LORD_ICE, 15246, 4, 15237, 5, 9, crypt_group, LENGTH(crypt_group), {NULL, "crypt_swarm", "crypt_plain", "crypt_brute", "crypt_caster", "crypt_lord"}},
};
const int dun_types = LENGTH(dun_type);

const char *const dun_check_name[DUNC_CNT] = {"good", "number of rooms", "no room for the boss", "something can't be reached", "boss too near", "dead end", "number of monsters", "empty room", "few monsters on the way", "monster at the entrance", "shrines too near", "boss room too tight"};

// ---- dice of our own: the layout must not depend on anybody else's ----

static unsigned int dice;

static int roll(int n) {
    dice ^= dice << 13;
    dice ^= dice >> 17;
    dice ^= dice << 5;
    return n > 0 ? (int)(dice % (unsigned int)n) : 0;
}

// ---- rooms ----

struct link {
    int a, b; // rooms
    int x, y; // the door
    int used;
};

struct work {
    struct dun_layout *l;
    int min, max;
    struct link link[DUN_ROOMS * 6];
    int links;
};

static void split(struct work *w, int x1, int y1, int x2, int y2) {
    int dx = x2 - x1 + 1, dy = y2 - y1 + 1, across, p;
    struct dun_room *r;

    if (w->l->rooms < 0) return;
    if ((dx <= w->max && dy <= w->max && (dx * dy <= 49 || !roll(3))) || (dx < w->min * 2 + 1 && dy < w->min * 2 + 1)) {
        if (w->l->rooms == DUN_ROOMS) {
            w->l->rooms = -1;
            return;
        }
        r = w->l->room + w->l->rooms++;
        r->x1 = x1;
        r->y1 = y1;
        r->x2 = x2;
        r->y2 = y2;
        return;
    }
    across = dx > dy ? 1 : dy > dx ? 0
                                   : roll(2);
    if (dx < w->min * 2 + 1) across = 0;
    if (dy < w->min * 2 + 1) across = 1;
    if (across) {
        p = x1 + w->min + roll(dx - w->min * 2);
        split(w, x1, y1, p - 1, y2);
        split(w, p + 1, y1, x2, y2);
    } else {
        p = y1 + w->min + roll(dy - w->min * 2);
        split(w, x1, y1, x2, p - 1);
        split(w, x1, p + 1, x2, y2);
    }
}

static void find_links(struct work *w) {
    struct dun_layout *l = w->l;
    int a, b, from, to;
    struct link *k;

    for (a = 0; a < l->rooms; a++) {
        for (b = 0; b < l->rooms; b++) {
            const struct dun_room *p = l->room + a, *q = l->room + b;

            if (w->links == LENGTH(w->link)) return;
            k = w->link + w->links;
            k->a = a;
            k->b = b;
            k->used = 0;
            if (q->x1 == p->x2 + 2) {
                from = p->y1 > q->y1 ? p->y1 : q->y1;
                to = p->y2 < q->y2 ? p->y2 : q->y2;
                if (to < from) continue;
                if (to - from > 1) from++, to--; // not in a corner
                k->x = p->x2 + 1;
                k->y = from + roll(to - from + 1);
                w->links++;
            } else if (q->y1 == p->y2 + 2) {
                from = p->x1 > q->x1 ? p->x1 : q->x1;
                to = p->x2 < q->x2 ? p->x2 : q->x2;
                if (to < from) continue;
                if (to - from > 1) from++, to--;
                k->x = from + roll(to - from + 1);
                k->y = p->y2 + 1;
                w->links++;
            }
        }
    }
}

static void use_link(struct work *w, struct link *k) {
    k->used = 1;
    w->l->tile[k->y][k->x] = DUN_FLOOR;
    w->l->room[k->a].doors++;
    w->l->room[k->b].doors++;
}

// every room one way: mostly on from the newest, for long ways instead of a star
static void tree(struct work *w, int start) {
    int in[DUN_ROOMS], cnt = 1, done[DUN_ROOMS] = {0}, open[LENGTH(w->link)], n, m, opens, other, at;

    in[0] = start;
    done[start] = 1;
    while (cnt) {
        at = roll(100) < 75 ? cnt - 1 : roll(cnt);
        for (n = opens = 0; n < w->links; n++) {
            struct link *k = w->link + n;

            if (k->a != in[at] && k->b != in[at]) continue;
            other = k->a == in[at] ? k->b : k->a;
            if (!done[other]) open[opens++] = n;
        }
        if (!opens) {
            for (m = at; m < cnt - 1; m++) in[m] = in[m + 1];
            cnt--;
            continue;
        }
        n = open[roll(opens)];
        other = done[w->link[n].a] ? w->link[n].b : w->link[n].a;
        use_link(w, w->link + n);
        done[other] = 1;
        in[cnt++] = other;
    }
}

static int width(const struct dun_room *r) { return r->x2 - r->x1 + 1; }
static int height(const struct dun_room *r) { return r->y2 - r->y1 + 1; }
static int area(const struct dun_room *r) { return width(r) * height(r); }

static int room_at(const struct dun_layout *l, int x, int y) {
    int n;

    for (n = 0; n < l->rooms; n++)
        if (x >= l->room[n].x1 && x <= l->room[n].x2 && y >= l->room[n].y1 && y <= l->room[n].y2) return n;
    return -1;
}

int dun_steps(const struct dun_layout *l, int x, int y, short dist[DUN_SIZE][DUN_SIZE]) {
    static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    short queue[DUN_SIZE * DUN_SIZE];
    unsigned char block[DUN_SIZE][DUN_SIZE];
    int head = 0, tail = 0, n, nx, ny, far = 0;

    memset(dist, -1, sizeof(short) * DUN_SIZE * DUN_SIZE);
    memset(block, 0, sizeof(block));
    for (n = 0; n < l->marks; n++) // shrines stand in the way, the boss doesn't
        if (l->mark[n].what != DUNM_BOSS) block[l->mark[n].y][l->mark[n].x] = 1;
    dist[y][x] = 0;
    queue[tail++] = x + y * DUN_SIZE;
    while (head < tail) {
        x = queue[head] % DUN_SIZE;
        y = queue[head++] / DUN_SIZE;
        if (dist[y][x] > far) far = dist[y][x];
        for (n = 0; n < 4; n++) {
            nx = x + dx[n];
            ny = y + dy[n];
            if (nx < 0 || ny < 0 || nx >= DUN_SIZE || ny >= DUN_SIZE) continue;
            if (l->tile[ny][nx] != DUN_FLOOR || block[ny][nx] || dist[ny][nx] >= 0) continue;
            dist[ny][nx] = dist[y][x] + 1;
            queue[tail++] = nx + ny * DUN_SIZE;
        }
    }
    return far;
}

static int near_door(const struct dun_layout *l, const struct dun_room *r, int x, int y, int range) {
    int n;

    for (n = r->x1 - 1; n <= r->x2 + 1; n++) {
        if (l->tile[r->y1 - 1][n] != DUN_WALL && abs(n - x) <= range && abs(r->y1 - 1 - y) <= range) return 1;
        if (l->tile[r->y2 + 1][n] != DUN_WALL && abs(n - x) <= range && abs(r->y2 + 1 - y) <= range) return 1;
    }
    for (n = r->y1; n <= r->y2; n++) {
        if (l->tile[n][r->x1 - 1] != DUN_WALL && abs(n - y) <= range && abs(r->x1 - 1 - x) <= range) return 1;
        if (l->tile[n][r->x2 + 1] != DUN_WALL && abs(n - y) <= range && abs(r->x2 + 1 - x) <= range) return 1;
    }
    return 0;
}

// ---- what a room looks like inside ----

enum { PLAIN,
       PILLARS,
       COLONNADE,
       CORNERS,
       BLOCK,
       STUBS,
       RUBBLE,
       HALL,
       SHAPES };

static void stone(struct dun_layout *l, const struct dun_room *r, int x, int y) {
    if (x < r->x1 || x > r->x2 || y < r->y1 || y > r->y2 || near_door(l, r, x, y, 1)) return;
    l->tile[y][x] = DUN_WALL;
}

static void shape(struct dun_layout *l, struct dun_room *r) {
    int wd = width(r), hg = height(r), n, x, y, shape = roll(SHAPES);

    if (r->entrance) shape = PLAIN;
    if (r->boss) shape = roll(2) ? PLAIN : CORNERS;
    if ((shape == PILLARS || shape == BLOCK || shape == STUBS) && (wd < 7 || hg < 7)) shape = roll(2) ? RUBBLE : PLAIN;
    if ((shape == COLONNADE || shape == HALL) && wd < 7 && hg < 7) shape = CORNERS;
    r->shape = shape;

    switch (shape) {
    case PILLARS:
        stone(l, r, r->x1 + 2, r->y1 + 2);
        stone(l, r, r->x2 - 2, r->y1 + 2);
        stone(l, r, r->x1 + 2, r->y2 - 2);
        stone(l, r, r->x2 - 2, r->y2 - 2);
        break;
    case COLONNADE: // two rows along the longer side
        for (n = 1; n < (wd > hg ? wd : hg) - 1; n += 2) {
            if (wd > hg) stone(l, r, r->x1 + n, r->y1 + 1), stone(l, r, r->x1 + n, r->y2 - 1);
            else stone(l, r, r->x1 + 1, r->y1 + n), stone(l, r, r->x2 - 1, r->y1 + n);
        }
        break;
    case CORNERS:
        stone(l, r, r->x1, r->y1);
        stone(l, r, r->x2, r->y1);
        stone(l, r, r->x1, r->y2);
        stone(l, r, r->x2, r->y2);
        break;
    case BLOCK: // a way around it
        for (y = r->y1 + 3; y <= r->y2 - 3; y++)
            for (x = r->x1 + 3; x <= r->x2 - 3; x++) stone(l, r, x, y);
        break;
    case STUBS: // short walls that make bays
        for (n = 0; n < 2; n++) {
            stone(l, r, r->x1 + wd / 2, n ? r->y1 : r->y2);
            stone(l, r, r->x1 + wd / 2, n ? r->y1 + 1 : r->y2 - 1);
            stone(l, r, n ? r->x1 : r->x2, r->y1 + hg / 2);
        }
        break;
    case RUBBLE:
        for (n = area(r) / 10; n > 0; n--) stone(l, r, r->x1 + roll(wd), r->y1 + roll(hg));
        break;
    case HALL: // one row in the middle
        for (n = 1; n < (wd > hg ? wd : hg) - 1; n += 2) {
            if (wd > hg) stone(l, r, r->x1 + n, r->y1 + hg / 2);
            else stone(l, r, r->x1 + wd / 2, r->y1 + n);
        }
        break;
    }
}

// Fill up what stones have cut off.
static void fill_holes(struct dun_layout *l) {
    short dist[DUN_SIZE][DUN_SIZE];
    int x, y;

    dun_steps(l, l->start_x, l->start_y, dist);
    for (y = 0; y < DUN_SIZE; y++)
        for (x = 0; x < DUN_SIZE; x++)
            if (l->tile[y][x] == DUN_FLOOR && dist[y][x] < 0) l->tile[y][x] = DUN_WALL;
}

// ---- contents ----

static void add_mark(struct dun_layout *l, int x, int y, int what) {
    if (l->marks == DUN_MARKS) return;
    l->mark[l->marks].x = x;
    l->mark[l->marks].y = y;
    l->mark[l->marks++].what = what;
}

static int occupied(const struct dun_layout *l, int x, int y) {
    int n, m;

    for (n = 0; n < l->marks; n++)
        if (abs(l->mark[n].x - x) <= 1 && abs(l->mark[n].y - y) <= 1) return 1; // room to step up to it
    for (n = 0; n < l->packs; n++)
        for (m = 0; m < l->pack[n].cnt; m++)
            if (l->pack[n].m[m].x == x && l->pack[n].m[m].y == y) return 1;
    return 0;
}

static int floor_around(const struct dun_layout *l, int x, int y) {
    int n, m, cnt = 0;

    for (m = -1; m <= 1; m++)
        for (n = -1; n <= 1; n++) cnt += l->tile[y + m][x + n] == DUN_FLOOR;
    return cnt;
}

// A place for a shrine: near the middle of the room, away from the doors.
static int shrine_in(struct dun_layout *l, int nr, int what) {
    const struct dun_room *r = l->room + nr;
    int x, y, v, best = -1, bx = 0, by = 0;

    for (y = r->y1; y <= r->y2; y++) {
        for (x = r->x1; x <= r->x2; x++) {
            if (l->tile[y][x] != DUN_FLOOR || near_door(l, r, x, y, 1) || occupied(l, x, y)) continue;
            v = floor_around(l, x, y) * 4 + (x > r->x1 && x < r->x2) + (y > r->y1 && y < r->y2) + roll(4);
            if (v > best) best = v, bx = x, by = y;
        }
    }
    if (best < 0) return 0;
    add_mark(l, bx, by, what);
    return 1;
}

static int place_shrines(struct dun_layout *l, int extra) {
    short dist[DUN_SIZE][DUN_SIZE], other[DUN_SIZE][DUN_SIZE];
    int what[5] = {DUNM_EXP, DUNM_MILITARY, DUNM_ORB}, cnt = 3, n, m, r, used[DUN_ROOMS] = {0}, best, pick, v, to_boss, x, y, near;

    if (extra & DUNX_WELD) what[cnt++] = DUNM_WELD;
    if (extra & DUNX_OLD) what[cnt++] = DUNM_OLD;

    dun_steps(l, l->start_x, l->start_y, dist);
    to_boss = dist[l->mark[1].y][l->mark[1].x];
    for (n = 0; n < cnt; n++) {
        best = -10000;
        pick = -1;
        for (r = 0; r < l->rooms; r++) {
            if (used[r] || l->room[r].boss || l->room[r].entrance) continue;
            x = (l->room[r].x1 + l->room[r].x2) / 2;
            y = (l->room[r].y1 + l->room[r].y2) / 2;
            for (; x < l->room[r].x2 && dist[y][x] < 0; x++);
            if (dist[y][x] < 14) continue;
            dun_steps(l, x, y, other);
            near = 30;
            for (m = 2; m < l->marks; m++)
                if (other[l->mark[m].y][l->mark[m].x] < near) {
                    int sx, sy; // shrines are blocked themselves: the nearest tile beside

                    for (sy = -1; sy <= 1; sy++)
                        for (sx = -1; sx <= 1; sx++)
                            if (other[l->mark[m].y + sy][l->mark[m].x + sx] >= 0 && other[l->mark[m].y + sy][l->mark[m].x + sx] < near) near = other[l->mark[m].y + sy][l->mark[m].x + sx];
                }
            v = near * 2 + (l->room[r].doors == 1 ? 40 : 0) + roll(20);
            // the one that shows the others: on the way, neither at once nor at the end
            if (!n) v = 60 - abs(dist[y][x] - to_boss / 2) * 2 + (l->room[r].doors == 1 ? 15 : 0) + roll(20);
            if (v > best) best = v, pick = r;
        }
        if (pick < 0 || !shrine_in(l, pick, what[n])) return 0;
        used[pick] = 1;
    }
    return 1;
}

static const struct dun_group *pick_group(const struct dun_type *t) {
    int n, r = roll(100);

    for (n = 0; n < t->groups - 1 && r >= t->group[n].weight; n++) r -= t->group[n].weight;
    return t->group + n;
}

static void add_monster(struct dun_layout *l, struct dun_pack *p, int x, int y, int kind) {
    if (p->cnt == DUN_PACK_SIZE || l->monsters >= DUN_MONSTERS) return;
    p->m[p->cnt].x = x;
    p->m[p->cnt].y = y;
    p->m[p->cnt++].kind = kind;
    l->monsters++;
}

// A group around a spot. The first stands where the way on to the boss leaves the room.
static void place_pack(struct dun_layout *l, int nr, const short to_start[DUN_SIZE][DUN_SIZE], const short to_boss[DUN_SIZE][DUN_SIZE], int guard) {
    const struct dun_group *g = pick_group(dun_type + l->type);
    const struct dun_room *r = l->room + nr;
    struct dun_pack *p = l->pack + l->packs;
    int want[DUN_PACK_SIZE], cnt = 0, n, full, x, y, cx = 0, cy = 0, best, v, bx, by;

    if (l->packs == DUN_PACKS) return;
    for (n = 0; n < LENGTH(g->kind) && g->kind[n]; n++) want[cnt++] = g->kind[n];
    full = (cnt * dun_size_count[l->size] + roll(100)) / 100; // the part of a monster that is left over is a chance
    for (n = 0; cnt < full && cnt < DUN_PACK_SIZE; n++) want[cnt++] = want[n];

    p->room = nr;
    p->cnt = 0;
    l->packs++;

    best = 10000;
    for (y = r->y1; y <= r->y2; y++) { // the way out
        for (x = r->x1; x <= r->x2; x++) {
            if (to_boss[y][x] < 0 || to_start[y][x] < DUNG_START_STEPS || occupied(l, x, y)) continue;
            v = guard ? to_boss[y][x] * 4 : roll(100);
            if (v < best) best = v, cx = x, cy = y;
        }
    }
    if (best == 10000) return;
    add_monster(l, p, cx, cy, want[0]);
    if (guard) { // the others wait further inside
        for (n = 0; n < 20; n++) {
            x = r->x1 + roll(width(r));
            y = r->y1 + roll(height(r));
            if (to_start[y][x] < DUNG_START_STEPS || abs(x - cx) + abs(y - cy) > 6) continue;
            cx = x;
            cy = y;
            break;
        }
    }
    for (n = 1; n < cnt; n++) {
        best = 10000;
        bx = by = 0;
        for (y = r->y1; y <= r->y2; y++) {
            for (x = r->x1; x <= r->x2; x++) {
                if (to_start[y][x] < DUNG_START_STEPS || occupied(l, x, y)) continue;
                v = (abs(x - cx) + abs(y - cy)) * 3 + roll(8) + (near_door(l, r, x, y, 1) ? 6 : 0);
                if (v < best) best = v, bx = x, by = y;
            }
        }
        if (best == 10000) return;
        add_monster(l, p, bx, by, want[n]);
    }
}

static void decorate(struct dun_layout *l) {
    int n, x, y, what, want = 10 + roll(14), tries;

    for (n = 0; n < l->marks; n++) { // light beside what matters
        if (l->mark[n].what == DUNM_EXIT) continue;
        for (tries = 0; tries < 12; tries++) {
            x = l->mark[n].x + roll(5) - 2;
            y = l->mark[n].y + roll(5) - 2;
            if (x < 1 || y < 1 || x > DUN_SIZE - 2 || y > DUN_SIZE - 2 || l->tile[y][x] != DUN_FLOOR || floor_around(l, x, y) > 8) continue;
            if (x == l->mark[n].x && y == l->mark[n].y) continue;
            break;
        }
        if (tries == 12 || l->decos == DUN_DECOS) continue;
        l->deco[l->decos].x = x;
        l->deco[l->decos].y = y;
        l->deco[l->decos++].what = DUND_CANDLE;
    }
    for (tries = 0; tries < 200 && want; tries++) {
        x = 1 + roll(DUN_SIZE - 2);
        y = 1 + roll(DUN_SIZE - 2);
        if (l->tile[y][x] != DUN_FLOOR || occupied(l, x, y) || room_at(l, x, y) < 0 || floor_around(l, x, y) > 7) continue;
        what = roll(4) ? DUND_SKULL1 + roll(2) : DUND_CANDLE;
        for (n = 0; n < l->decos && (l->deco[n].x != x || l->deco[n].y != y); n++);
        if (n < l->decos || l->decos == DUN_DECOS) continue;
        l->deco[l->decos].x = x;
        l->deco[l->decos].y = y;
        l->deco[l->decos++].what = what;
        want--;
    }
}

// ---- all of it ----

static int middle_distance(const struct dun_room *r, const short dist[DUN_SIZE][DUN_SIZE]) {
    return dist[(r->y1 + r->y2) / 2][(r->x1 + r->x2) / 2];
}

int dun_make(struct dun_layout *l, int type, unsigned int seed, int size, int extra) {
    short from_start[DUN_SIZE][DUN_SIZE], from_boss[DUN_SIZE][DUN_SIZE];
    struct work w;
    struct dun_room *r;
    int n, m, k, x, y, start, boss, best, packs;

    memset(l, 0, sizeof(*l));
    memset(&w, 0, sizeof(w));
    dice = seed * 2654435761u ^ 0x9e3779b9u;
    if (!dice) dice = 1;
    for (n = 0; n < 8; n++) roll(1);

    l->type = type;
    l->size = size < 1 ? 1 : size > PARTY_MAX ? PARTY_MAX
                                              : size;
    l->seed = seed;
    w.l = l;
    w.min = dun_type[type].min_room;
    w.max = dun_type[type].max_room;

    split(&w, 1, 1, DUN_SIZE - 2, DUN_SIZE - 2);
    if (l->rooms < DUNG_ROOMS_MIN || l->rooms > DUNG_ROOMS_MAX) return DUNC_ROOMS;
    for (n = 0; n < l->rooms; n++)
        for (y = l->room[n].y1; y <= l->room[n].y2; y++)
            for (x = l->room[n].x1; x <= l->room[n].x2; x++) l->tile[y][x] = DUN_FLOOR;
    find_links(&w);

    // the entrance: a small room at the edge
    for (n = m = 0, start = -1; n < l->rooms; n++) {
        r = l->room + n;
        if (r->x1 != 1 && r->y1 != 1 && r->x2 != DUN_SIZE - 2 && r->y2 != DUN_SIZE - 2) continue;
        if (area(r) > 56) continue;
        if (!roll(++m)) start = n;
    }
    if (start < 0) return DUNC_ROOMS;
    r = l->room + start;
    r->entrance = 1;
    tree(&w, start);
    l->start_x = (r->x1 + r->x2) / 2;
    l->start_y = (r->y1 + r->y2) / 2;

    // the boss: the farthest large room at the end of a way
    dun_steps(l, l->start_x, l->start_y, from_start);
    for (n = 0, boss = best = -1; n < l->rooms; n++) {
        r = l->room + n;
        if (r->entrance || r->doors != 1 || width(r) < 6 || height(r) < 6 || area(r) < 48) continue;
        if (middle_distance(r, from_start) > best) best = middle_distance(r, from_start), boss = n;
    }
    if (boss < 0) return DUNC_BOSS;
    r = l->room + boss;
    r->boss = 1;

    // second ways: most dead ends are opened, a few other walls too. Never into the boss's room.
    for (k = 0; k < w.links; k++) {
        struct link *i = w.link + k;

        if (i->used || i->a == boss || i->b == boss) continue;
        n = l->room[i->a].doors == 1 || l->room[i->b].doors == 1;
        if (roll(100) < (n ? 45 : 8)) use_link(&w, i);
    }

    for (n = 0; n < l->rooms; n++) shape(l, l->room + n);
    fill_holes(l);

    // the exit is in the outer wall
    r = l->room + start;
    if (r->x1 == 1) x = 0, y = l->start_y;
    else if (r->y1 == 1) x = l->start_x, y = 0;
    else if (r->x2 == DUN_SIZE - 2) x = DUN_SIZE - 1, y = l->start_y;
    else x = l->start_x, y = DUN_SIZE - 1;
    l->tile[y][x] = DUN_DOOR;
    l->start_x = x == 0 ? 1 : x == DUN_SIZE - 1 ? DUN_SIZE - 2
                                                : x;
    l->start_y = y == 0 ? 1 : y == DUN_SIZE - 1 ? DUN_SIZE - 2
                                                : y;
    add_mark(l, x, y, DUNM_EXIT);
    r = l->room + boss;
    add_mark(l, (r->x1 + r->x2) / 2, (r->y1 + r->y2) / 2, DUNM_BOSS);

    if (!place_shrines(l, extra)) return DUNC_SHRINES;
    if (extra & DUNX_GATE && !shrine_in(l, boss, DUNM_GATE)) return DUNC_SHRINES;

    dun_steps(l, l->start_x, l->start_y, from_start);
    dun_steps(l, l->mark[1].x, l->mark[1].y, from_boss);
    for (n = 0; n < l->rooms; n++) {
        r = l->room + n;
        if (r->entrance || r->boss) continue;
        packs = area(r) < 36 ? 1 : area(r) < 64 ? 1 + !roll(4)
                                                : 2;
        for (m = 0; m < packs; m++) place_pack(l, n, from_start, from_boss, !m);
    }
    decorate(l);
    return DUNC_GOOD;
}

// ---- is it good? ----

static int beside(const short dist[DUN_SIZE][DUN_SIZE], int x, int y) { // steps to a tile next to it
    int best = -1, n;
    static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};

    for (n = 0; n < 4; n++) {
        int nx = x + dx[n], ny = y + dy[n];

        if (nx < 0 || ny < 0 || nx >= DUN_SIZE || ny >= DUN_SIZE || dist[ny][nx] < 0) continue;
        if (best < 0 || dist[ny][nx] < best) best = dist[ny][nx];
    }
    return best;
}

static int is_shrine(int what) { return what >= DUNM_EXP && what <= DUNM_OLD; }

int dun_check(const struct dun_layout *l) {
    static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    short dist[DUN_SIZE][DUN_SIZE], other[DUN_SIZE][DUN_SIZE];
    unsigned char taken[DUN_SIZE][DUN_SIZE] = {{0}};
    int has[DUN_ROOMS] = {0}, on_way[DUN_ROOMS] = {0}, mark_in[DUN_ROOMS] = {0}, doors[DUN_ROOMS] = {0}, next[DUN_ROOMS] = {0};
    int n, m, k, x, y, room, free_tiles = 0, cnt, way = 0, many, boss_room, steps, bx, by;

    if (l->rooms < DUNG_ROOMS_MIN || l->rooms > DUNG_ROOMS_MAX) return DUNC_ROOMS;
    if (l->marks < 5 || l->mark[0].what != DUNM_EXIT || l->mark[1].what != DUNM_BOSS) return DUNC_BOSS;
    bx = l->mark[1].x;
    by = l->mark[1].y;
    boss_room = room_at(l, bx, by);
    if (boss_room < 0) return DUNC_BOSS;

    // everything can be reached, with the shrines standing in the way; steps are counted without diagonals, so a gap between two corners is none
    dun_steps(l, l->start_x, l->start_y, dist);
    for (n = 0; n < l->marks; n++) {
        if (beside(dist, l->mark[n].x, l->mark[n].y) < 0) return DUNC_CLOSED;
        if (l->mark[n].what != DUNM_BOSS) taken[l->mark[n].y][l->mark[n].x] = 1;
    }
    for (y = 0; y < DUN_SIZE; y++) {
        for (x = 0; x < DUN_SIZE; x++) {
            if ((!x || !y || x == DUN_SIZE - 1 || y == DUN_SIZE - 1) && l->tile[y][x] == DUN_FLOOR) return DUNC_CLOSED; // open to the next one
            if (l->tile[y][x] == DUN_FLOOR && dist[y][x] < 0 && !taken[y][x]) return DUNC_CLOSED;
        }
    }
    for (n = cnt = 0; n < l->packs; n++) {
        for (m = 0; m < l->pack[n].cnt; m++) {
            x = l->pack[n].m[m].x;
            y = l->pack[n].m[m].y;
            if (dist[y][x] < 0 || taken[y][x]) return DUNC_CLOSED;
            taken[y][x] = 1;
            if (dist[y][x] < DUNG_START_STEPS) return DUNC_START;
            if ((room = room_at(l, x, y)) >= 0) has[room]++;
            cnt++;
        }
    }
    if (cnt != l->monsters) return DUNC_MONSTERS;
    many = dun_size_count[l->size];
    if (cnt * 100 < DUNG_MONSTERS_MIN * many || cnt * 100 > DUNG_MONSTERS_MAX * many) return DUNC_MONSTERS;

    if (dist[by][bx] < DUNG_BOSS_WAY) return DUNC_NEAR;
    for (y = l->room[boss_room].y1; y <= l->room[boss_room].y2; y++)
        for (x = l->room[boss_room].x1; x <= l->room[boss_room].x2; x++) free_tiles += dist[y][x] >= 0;
    if (free_tiles < DUNG_BOSS_TILES) return DUNC_TIGHT;

    for (n = 0; n < l->rooms; n++)
        if (!has[n] && n != boss_room && !l->room[n].entrance) return DUNC_EMPTY;

    // back from the boss on a shortest way: how many rooms with monsters does it cross?
    for (x = bx, y = by; dist[y][x];) {
        if ((room = room_at(l, x, y)) >= 0 && has[room] >= 2 && !on_way[room]) on_way[room] = 1, way++;
        for (k = 0; k < 4; k++)
            if (dist[y + dy[k]][x + dx[k]] == dist[y][x] - 1) break;
        x += dx[k];
        y += dy[k];
    }
    if (way < DUNG_WAY_PACKS) return DUNC_WAY;

    for (n = 0; n < l->marks; n++) {
        if ((room = room_at(l, l->mark[n].x, l->mark[n].y)) >= 0) mark_in[room] = 1;
        if (!is_shrine(l->mark[n].what)) continue;
        if (beside(dist, l->mark[n].x, l->mark[n].y) < DUNG_SHRINE_STEPS) return DUNC_SHRINES;
        for (k = 0; k < 4; k++)
            if (dist[l->mark[n].y + dy[k]][l->mark[n].x + dx[k]] >= 0) break;
        dun_steps(l, l->mark[n].x + dx[k], l->mark[n].y + dy[k], other);
        for (m = n + 1; m < l->marks; m++)
            if (is_shrine(l->mark[m].what) && beside(other, l->mark[m].x, l->mark[m].y) < DUNG_SHRINE_STEPS) return DUNC_SHRINES;
    }

    // a room with one door and nothing in it but monsters
    for (y = 1; y < DUN_SIZE - 1; y++) { // doors are the floor tiles that belong to no room
        for (x = 1; x < DUN_SIZE - 1; x++) {
            if (l->tile[y][x] != DUN_FLOOR || room_at(l, x, y) >= 0) continue;
            for (k = 0; k < 4; k++) {
                if ((room = room_at(l, x + dx[k], y + dy[k])) < 0 || dist[y + dy[k]][x + dx[k]] < 0) continue;
                doors[room]++;
                next[room] += room_at(l, x - dx[k], y - dy[k]); // the one behind it, if there is only one
            }
        }
    }
    for (n = 0; n < l->rooms; n++) {
        const struct dun_room *r = l->room + n;

        if (doors[n] != 1 || mark_in[n] || r->entrance) continue;
        if (doors[next[n]] == 2 && !mark_in[next[n]]) return DUNC_DEADEND; // two rooms for nothing
        for (y = r->y1, steps = 0, k = 10000; y <= r->y2; y++) {
            for (x = r->x1; x <= r->x2; x++) {
                if (dist[y][x] < 0) continue;
                if (dist[y][x] < k) k = dist[y][x];
                if (dist[y][x] > steps) steps = dist[y][x];
            }
        }
        if (steps - k > DUNG_DEADEND) return DUNC_DEADEND;
    }
    return DUNC_GOOD;
}

int dun_generate(struct dun_layout *l, int type, unsigned int seed, int size, int extra, int *refused) {
    int n, why;

    for (n = 0; n < DUN_TRIES; n++) {
        why = dun_make(l, type, seed + n * 7919u, size, extra);
        if (!why) why = dun_check(l);
        if (!why) {
            l->tries = n;
            return 1;
        }
        if (refused) refused[why]++;
    }
    return 0;
}
