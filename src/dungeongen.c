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
    {"Crypt", "crypt_lord", "Skelly Lord", LORD_ICE, 15246, 4, 15237, 5, 9, crypt_group, LENGTH(crypt_group), {NULL, "crypt_swarm", "crypt_plain", "crypt_brute", "crypt_caster", "crypt_lord", "crypt_fast", "crypt_knight", "crypt_warded", "crypt_fire", "crypt_storm", "crypt_frost"}},
};
const int dun_types = LENGTH(dun_type);

const char *const dun_check_name[DUNC_CNT] = {"good", "number of rooms", "no room for the boss", "something can't be reached", "boss too near", "dead end", "number of monsters", "empty room", "monsters on the way to the boss", "monster at the entrance", "shrine too near", "boss room too tight", "too narrow", "elites"};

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
    int x, y, wide, down; // the door: its first tile, how many, 1: one below the other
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

// A door in a wall that two rooms share from .. to. 0: too short for one
static int place_door(int from, int to, int *wide) {
    int len = to - from + 1;

    if (len < DUN_DOOR_MIN) return 0;
    *wide = len >= DUN_DOOR_MAX + 2 && !roll(3) ? DUN_DOOR_MAX : DUN_DOOR_MIN;
    if (len >= *wide + 2) from++, to--; // not in a corner
    return from + roll(to - from + 2 - *wide);
}

static void find_links(struct work *w) {
    struct dun_layout *l = w->l;
    int a, b;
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
                k->down = 1;
                k->x = p->x2 + 1;
                if ((k->y = place_door(p->y1 > q->y1 ? p->y1 : q->y1, p->y2 < q->y2 ? p->y2 : q->y2, &k->wide))) w->links++;
            } else if (q->y1 == p->y2 + 2) {
                k->down = 0;
                k->y = p->y2 + 1;
                if ((k->x = place_door(p->x1 > q->x1 ? p->x1 : q->x1, p->x2 < q->x2 ? p->x2 : q->x2, &k->wide))) w->links++;
            }
        }
    }
}

static void use_link(struct work *w, struct link *k, int open) { // 0: closes it again
    int n;

    k->used = open;
    for (n = 0; n < k->wide; n++) w->l->tile[k->y + (k->down ? n : 0)][k->x + (k->down ? 0 : n)] = open ? DUN_FLOOR : DUN_WALL;
    w->l->room[k->a].doors += open ? 1 : -1;
    w->l->room[k->b].doors += open ? 1 : -1;
}

// every room one way: mostly on from the newest, for long ways instead of a star
static void tree(struct work *w, int start) {
    int in[DUN_ROOMS], cnt = 1, done[DUN_ROOMS] = {0}, open[LENGTH(w->link)], n, m, opens, other, at;

    in[0] = start;
    done[start] = 1;
    while (cnt) {
        at = roll(100) < 88 ? cnt - 1 : roll(cnt);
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
        use_link(w, w->link + n, 1);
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

// Is every way in a room wide enough? Each tile lies in a free square of 3 x
// 3, and such a square can go from any door to any other. What stands there
// (a shrine) may leave narrow spots beside it, but not on a way.
static int roomy(const struct dun_layout *l, const struct dun_room *r) {
    unsigned char fits[DUN_SIZE][DUN_SIZE] = {{0}}, block[DUN_SIZE][DUN_SIZE] = {{0}}, in[DUN_SIZE][DUN_SIZE] = {{0}};
    int x, y, n, m, k, first = 1, again, ok;

    for (n = 0; n < l->marks; n++)
        if (l->mark[n].what != DUNM_BOSS) block[l->mark[n].y][l->mark[n].x] = 1;
    for (k = 0; k < 2; k++) { // without what stands there, and with it
        memset(fits, 0, sizeof(fits));
        for (y = r->y1 + 1; y < r->y2; y++) // the middles of the squares
            for (x = r->x1 + 1; x < r->x2; x++) {
                for (n = 0; n < 9 && l->tile[y + n / 3 - 1][x + n % 3 - 1] == DUN_FLOOR && !(k && block[y + n / 3 - 1][x + n % 3 - 1]); n++);
                fits[y][x] = n == 9;
            }
        for (y = r->y1; y <= r->y2 && !k; y++)
            for (x = r->x1; x <= r->x2; x++) {
                if (l->tile[y][x] != DUN_FLOOR) continue;
                for (n = ok = 0; n < 9; n++) ok |= fits[y + n / 3 - 1][x + n % 3 - 1];
                if (!ok) return 0;
            }
    }
    for (y = r->y1; y <= r->y2; y++) // one connected area of them
        for (x = r->x1; x <= r->x2; x++)
            if (fits[y][x] && first) in[y][x] = 1, first = 0;
    for (again = 1; again;) {
        again = 0;
        for (y = r->y1; y <= r->y2; y++)
            for (x = r->x1; x <= r->x2; x++)
                if (fits[y][x] && !in[y][x] && (in[y - 1][x] || in[y + 1][x] || in[y][x - 1] || in[y][x + 1])) in[y][x] = again = 1;
    }
    for (y = r->y1; y <= r->y2; y++)
        for (x = r->x1; x <= r->x2; x++)
            if (fits[y][x] && !in[y][x]) return 0;
    for (n = r->x1; n <= r->x2; n++) { // and at every tile of a door it can stand
        for (m = 0; m < 2; m++) {
            y = m ? r->y2 - 1 : r->y1 + 1;
            if (l->tile[m ? r->y2 + 1 : r->y1 - 1][n] == DUN_FLOOR && !in[y][n - 1] && !in[y][n] && !in[y][n + 1]) return 0;
        }
    }
    for (n = r->y1; n <= r->y2; n++) {
        for (m = 0; m < 2; m++) {
            x = m ? r->x2 - 1 : r->x1 + 1;
            if (l->tile[n][m ? r->x2 + 1 : r->x1 - 1] == DUN_FLOOR && !in[n - 1][x] && !in[n][x] && !in[n + 1][x]) return 0;
        }
    }
    return !first;
}

// ---- what a room looks like inside ----

enum { PLAIN,
       CORNERS,
       PILLAR,
       STUB,
       NOTCH,
       NOTCHES,
       SHAPES };

static void stones(struct dun_layout *l, int x, int y, int wd, int hg) {
    int n;

    for (n = 0; n < wd * hg; n++) l->tile[y + n / wd][x + n % wd] = DUN_WALL;
}

static void shape(struct dun_layout *l, struct dun_room *r) {
    unsigned char before[DUN_SIZE][DUN_SIZE];
    int wd = width(r), hg = height(r), tries, x, y, a, b;

    memcpy(before, l->tile, sizeof(before));
    for (tries = 0; tries < 8 && !r->entrance; tries++) {
        r->shape = r->boss ? roll(2) : roll(SHAPES);
        if (r->shape == PLAIN) return;
        a = roll(2);
        b = roll(2);
        switch (r->shape) {
        case CORNERS:
            for (x = 0; x < 4; x++) stones(l, x & 1 ? r->x2 : r->x1, x & 2 ? r->y2 : r->y1, 1, 1);
            break;
        case PILLAR: // three tiles around it, one stone or a block
            if (wd < 7 || hg < 7) continue;
            stones(l, r->x1 + 3, r->y1 + 3, wd - 6, hg - 6);
            break;
        case STUB: // a short wall that makes two bays
            if (wd >= 7 && a) y = 1 + roll(hg - 3), stones(l, r->x1 + 3 + roll(wd - 6), b ? r->y1 : r->y2 - y + 1, 1, y);
            else if (hg >= 7) x = 1 + roll(wd - 3), stones(l, b ? r->x1 : r->x2 - x + 1, r->y1 + 3 + roll(hg - 6), x, 1);
            break;
        default: // one corner cut off, or two opposite ones
            x = 1 + roll(wd / 2 - 1);
            y = 1 + roll(hg / 2 - 1);
            stones(l, a ? r->x1 : r->x2 - x + 1, b ? r->y1 : r->y2 - y + 1, x, y);
            if (r->shape == NOTCHES) stones(l, a ? r->x2 - x + 1 : r->x1, b ? r->y2 - y + 1 : r->y1, x, y);
        }
        if (roomy(l, r)) return;
        memcpy(l->tile, before, sizeof(before));
    }
    r->shape = PLAIN;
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

// A place for a shrine: at a wall of the room, away from the doors and from the ways between them.
static int shrine_in(struct dun_layout *l, int nr, int what) {
    const struct dun_room *r = l->room + nr;
    int x, y, v, best = -1, bx = 0, by = 0, ok;

    for (y = r->y1; y <= r->y2; y++) {
        for (x = r->x1; x <= r->x2; x++) {
            if (l->tile[y][x] != DUN_FLOOR || near_door(l, r, x, y, 2) || occupied(l, x, y)) continue;
            v = roll(4) + (floor_around(l, x, y) < 9 ? 10 : 0) + (floor_around(l, x, y) >= 6 ? 4 : 0);
            if (v <= best || l->marks == DUN_MARKS) continue;
            add_mark(l, x, y, what);
            ok = roomy(l, r);
            l->marks--;
            if (ok) best = v, bx = x, by = y;
        }
    }
    if (best < 0) return 0;
    add_mark(l, bx, by, what);
    return 1;
}

// In a room away from the boss and the entrance, mostly one at the end of a way.
static int place_shrine(struct dun_layout *l, int what) {
    short dist[DUN_SIZE][DUN_SIZE], other[DUN_SIZE][DUN_SIZE];
    int best = -10000, pick = -1, r, v, x, y;

    dun_steps(l, l->start_x, l->start_y, dist);
    dun_steps(l, l->mark[1].x, l->mark[1].y, other);
    for (r = 0; r < l->rooms; r++) {
        if (l->room[r].boss || l->room[r].entrance) continue;
        x = (l->room[r].x1 + l->room[r].x2) / 2;
        y = (l->room[r].y1 + l->room[r].y2) / 2;
        for (; x < l->room[r].x2 && dist[y][x] < 0; x++);
        if (dist[y][x] < DUNG_SHRINE_STEPS + 2) continue;
        v = (other[y][x] > 30 ? 30 : other[y][x]) + (l->room[r].doors == 1 ? 40 : 0) + roll(40);
        if (v > best) best = v, pick = r;
    }
    return pick >= 0 && shrine_in(l, pick, what);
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
    l->units += dun_weight(kind);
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
    int n, m, x, y, what, want = 10 + roll(14), tries;

    for (n = 0; n < l->marks; n++) { // light beside what matters
        if (l->mark[n].what == DUNM_EXIT) continue;
        for (tries = 0; tries < 12; tries++) {
            x = l->mark[n].x + roll(5) - 2;
            y = l->mark[n].y + roll(5) - 2;
            if (x < 1 || y < 1 || x > DUN_SIZE - 2 || y > DUN_SIZE - 2 || l->tile[y][x] != DUN_FLOOR || floor_around(l, x, y) > 8 || room_at(l, x, y) < 0) continue;
            for (m = 0; m < l->marks && (l->mark[m].x != x || l->mark[m].y != y); m++); // the gate's place, too
            if (m < l->marks) continue;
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

// The rooms on a shortest way from the entrance to the boss; dist: dun_steps() from the entrance.
static void rooms_on_way(const struct dun_layout *l, const short dist[DUN_SIZE][DUN_SIZE], int *on_way) {
    static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    int x = l->mark[1].x, y = l->mark[1].y, k, room;

    while (dist[y][x] > 0) {
        if ((room = room_at(l, x, y)) >= 0) on_way[room] = 1;
        for (k = 0; k < 3; k++)
            if (dist[y + dy[k]][x + dx[k]] == dist[y][x] - 1) break;
        x += dx[k];
        y += dy[k];
    }
}

// Who leads a group now is an elite instead: some where everybody comes by, the others where one gets lost.
static void place_elites(struct dun_layout *l, const short from_start[DUN_SIZE][DUN_SIZE]) {
    static const int often[] = {DUNK_FAST, DUNK_FIRE, DUNK_STORM, DUNK_FROST};
    int on_way[DUN_ROOMS] = {0}, used[DUN_ROOMS] = {0}, kind[DUNG_ELITES], n, m, k, pick, way, last = -1;

    kind[0] = roll(5) ? DUNK_KNIGHT : DUNK_FAST; // one of each of these two at most: a class has a hard time with them
    kind[1] = roll(5) ? DUNK_WARDED : DUNK_FIRE;
    for (n = 2; n < DUNG_ELITES; n++) {
        while ((k = roll(LENGTH(often))) == last);
        kind[n] = often[last = k];
    }
    for (n = DUNG_ELITES - 1; n > 0; n--) { // shuffled, so each may be on the way or off it
        k = roll(n + 1);
        m = kind[n];
        kind[n] = kind[k];
        kind[k] = m;
    }

    rooms_on_way(l, from_start, on_way);
    for (n = 0; n < DUNG_ELITES; n++) {
        way = n < DUNG_WAY_ELITES;
        for (k = m = 0, pick = -1; k < l->packs; k++) {
            if (on_way[l->pack[k].room] != way || used[l->pack[k].room] || l->pack[k].cnt < 2) continue;
            if (!roll(++m)) pick = k;
        }
        if (pick < 0) return; // dun_check() says no
        used[l->pack[pick].room] = 1;
        l->units += dun_weight(kind[n]) - dun_weight(l->pack[pick].m[0].kind);
        l->pack[pick].m[0].kind = kind[n];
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
        if (roll(100) >= (n ? 45 : 8)) continue;
        use_link(&w, i, 1);
        dun_steps(l, l->start_x, l->start_y, from_boss);
        if (middle_distance(l->room + boss, from_boss) < best * 9 / 10) use_link(&w, i, 0); // no short cut to him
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
    for (k = 0; k < w.links; k++)
        if (w.link[k].used && (w.link[k].a == boss || w.link[k].b == boss))
            for (n = 0; n < w.link[k].wide; n++) {
                l->seal_x[l->seals] = w.link[k].x + (w.link[k].down ? 0 : n);
                l->seal_y[l->seals++] = w.link[k].y + (w.link[k].down ? n : 0);
            }

    if ((extra & 15) && !place_shrine(l, extra & 15)) return DUNC_SHRINE;
    if (extra & DUNX_GATE && !shrine_in(l, boss, DUNM_GATE)) return DUNC_BOSS;

    dun_steps(l, l->start_x, l->start_y, from_start);
    dun_steps(l, l->mark[1].x, l->mark[1].y, from_boss);
    for (n = 0; n < l->rooms; n++) {
        r = l->room + n;
        if (r->entrance || r->boss) continue;
        packs = area(r) < 36 ? 1 : area(r) < 64 ? 1 + !roll(4)
                                                : 2;
        for (m = 0; m < packs; m++) place_pack(l, n, from_start, from_boss, !m);
    }
    place_elites(l, from_start);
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

static int is_shrine(int what) { return what >= DUNM_MILITARY && what <= DUNM_OLD; }

int dun_check(const struct dun_layout *l) {
    static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    short dist[DUN_SIZE][DUN_SIZE];
    unsigned char taken[DUN_SIZE][DUN_SIZE] = {{0}};
    int has[DUN_ROOMS] = {0}, on_way[DUN_ROOMS] = {0}, mark_in[DUN_ROOMS] = {0}, doors[DUN_ROOMS] = {0}, next[DUN_ROOMS] = {0};
    int n, m, k, x, y, room, free_tiles = 0, cnt, way = 0, pos, many, boss_room, steps, bx, by, shrines = 0, sealed = 0, units = 0, elites = 0, way_elites = 0, kinds[DUNK_KINDS] = {0}, led[DUN_ROOMS] = {0};

    if (l->rooms < DUNG_ROOMS_MIN || l->rooms > DUNG_ROOMS_MAX) return DUNC_ROOMS;
    if (l->marks < 2 || l->mark[0].what != DUNM_EXIT || l->mark[1].what != DUNM_BOSS) return DUNC_BOSS;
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
            k = l->pack[n].m[m].kind;
            units += dun_weight(k);
            if ((room = room_at(l, x, y)) >= 0) has[room] += dun_weight(k);
            if (dun_is_elite(k)) {
                if (m || room < 0 || led[room] || l->pack[n].cnt < 2) return DUNC_ELITES;
                led[room] = 1;
                elites++;
                kinds[k]++;
            }
            cnt++;
        }
    }
    if (cnt != l->monsters || units != l->units) return DUNC_MONSTERS;
    if (elites != DUNG_ELITES || kinds[DUNK_KNIGHT] > 1 || kinds[DUNK_WARDED] > 1) return DUNC_ELITES;
    many = dun_size_count[l->size];
    if (cnt * 100 < DUNG_MONSTERS_MIN * many || cnt * 100 > DUNG_MONSTERS_MAX * many) return DUNC_MONSTERS;

    if (dist[by][bx] < DUNG_BOSS_WAY) return DUNC_NEAR;
    for (y = l->room[boss_room].y1; y <= l->room[boss_room].y2; y++)
        for (x = l->room[boss_room].x1; x <= l->room[boss_room].x2; x++) free_tiles += dist[y][x] >= 0;
    if (free_tiles < DUNG_BOSS_TILES) return DUNC_TIGHT;

    for (n = 0; n < l->rooms; n++)
        if (!has[n] && n != boss_room && !l->room[n].entrance) return DUNC_EMPTY;

    // what stands in the rooms on a shortest way to the boss opens about his door
    rooms_on_way(l, dist, on_way);
    for (n = 0; n < l->rooms; n++)
        if (on_way[n]) way += has[n], way_elites += led[n];
    if (way * 100 < units * DUNG_WAY_LEAST || way * 100 > units * DUNG_WAY_MOST) return DUNC_WAY;

    if (way_elites < DUNG_WAY_ELITES_MIN || way_elites > DUNG_WAY_ELITES_MAX) return DUNC_ELITES;

    for (n = 0; n < l->marks; n++) {
        if ((room = room_at(l, l->mark[n].x, l->mark[n].y)) >= 0) mark_in[room] = 1;
        if (!is_shrine(l->mark[n].what)) continue;
        if (shrines++ || beside(dist, l->mark[n].x, l->mark[n].y) < DUNG_SHRINE_STEPS) return DUNC_SHRINE;
    }

    // doors are the floor tiles that belong to no room, each wide enough
    for (k = 0; k < 2; k++) { // k: in a wall from left to right, or from top to bottom
        for (pos = 0, steps = 0; pos < DUN_SIZE * DUN_SIZE; pos++) {
            x = k ? pos / DUN_SIZE : pos % DUN_SIZE;
            y = k ? pos % DUN_SIZE : pos / DUN_SIZE;
            n = x && y && x < DUN_SIZE - 1 && y < DUN_SIZE - 1 && l->tile[y][x] == DUN_FLOOR && room_at(l, x, y) < 0 && room_at(l, x - k, y - !k) >= 0 && room_at(l, x + k, y + !k) >= 0;
            if (n && (dist[y - !k][x - k] < 0 || dist[y + !k][x + k] < 0)) return DUNC_NARROW; // something stands before it
            steps += n;
            if (n || !steps) continue;
            if (steps < DUN_DOOR_MIN) return DUNC_NARROW;
            m = room_at(l, x - !k - k, y - k - !k); // the two beside the last tile of it
            room = room_at(l, x - !k + k, y - k + !k);
            doors[m]++;
            doors[room]++;
            next[m] += room;
            next[room] += m;
            if (m == boss_room || room == boss_room) sealed += steps;
            steps = 0;
        }
    }
    for (n = 0; n < l->rooms; n++)
        if (!roomy(l, l->room + n)) return DUNC_NARROW;

    // nobody gets to the boss but by the door that is sealed
    if (doors[boss_room] != 1 || l->seals != sealed) return DUNC_BOSS;
    for (n = 0; n < l->seals; n++) {
        if (l->tile[l->seal_y[n]][l->seal_x[n]] != DUN_FLOOR || room_at(l, l->seal_x[n], l->seal_y[n]) >= 0) return DUNC_BOSS;
        for (k = 0; k < 4; k++)
            if (room_at(l, l->seal_x[n] + dx[k], l->seal_y[n] + dy[k]) == boss_room) break;
        if (k == 4) return DUNC_BOSS;
    }

    // a room with one door and nothing in it but monsters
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
