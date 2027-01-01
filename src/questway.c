/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The way to the place of a quest, see questway.h.
 */

#include <stdlib.h>
#include <string.h>

#include "questway.h"

#define USE_COST 10 // tiles a teleport or door counts as
#define TRANSPORT_COST 40 // walk rather than choose from a menu

#define MAXSTATE 1024 // links and arrivals by transport

static const int step_x[8] = {1, -1, 0, 0, 1, 1, -1, -1};
static const int step_y[8] = {0, 0, 1, -1, 1, -1, 1, -1};

int way_has_key(const struct way_who *who, unsigned int key) {
    int n;

    for (n = 0; n < who->keys; n++) {
        if (who->key[n] == key) return 1;
    }
    return 0;
}

static int inside(int x, int y) {
    return x > 0 && y > 0 && x < WAY_SIZE - 1 && y < WAY_SIZE - 1;
}

int way_flood(const unsigned char *block, int x, int y, unsigned short *dist, unsigned char *from) {
    static int queue[WAY_TILES];
    int head = 0, tail = 0, m, t, d, dx, dy;

    memset(dist, 0xff, WAY_TILES * sizeof(*dist));
    if (!inside(x, y)) return 0;

    dist[x + y * WAY_SIZE] = 0;
    queue[tail++] = x + y * WAY_SIZE;

    while (head < tail) {
        m = queue[head++];
        x = m % WAY_SIZE;
        y = m / WAY_SIZE;
        for (d = 0; d < 8; d++) {
            dx = step_x[d];
            dy = step_y[d];
            if (!inside(x + dx, y + dy)) continue;
            t = m + dx + dy * WAY_SIZE;
            if (block[t] || dist[t] != WAY_NONE) continue;
            if (dx && dy && (block[m + dx] || block[m + dy * WAY_SIZE])) continue;
            dist[t] = dist[m] + 1;
            from[t] = d;
            queue[tail++] = t;
        }
    }
    return tail;
}

// Can one walk the straight line?
static int straight(const unsigned char *block, int x, int y, int tx, int ty) {
    int dx = abs(tx - x), dy = abs(ty - y), sx = tx > x ? 1 : -1, sy = ty > y ? 1 : -1, err = dx - dy, e2, mx, my;

    while (x != tx || y != ty) {
        e2 = 2 * err;
        mx = e2 > -dy ? sx : 0;
        my = e2 < dx ? sy : 0;
        if (mx) err -= dy;
        if (my) err += dx;
        if (mx && my && (block[x + mx + y * WAY_SIZE] || block[x + (y + my) * WAY_SIZE])) return 0;
        x += mx;
        y += my;
        if (block[x + y * WAY_SIZE]) return 0;
    }
    return 1;
}

int way_points(const unsigned char *block, const unsigned short *dist, const unsigned char *from, int x, int y, short (*point)[2], int max) {
    static int tile[WAY_TILES];
    int m = x + y * WAY_SIZE, n, len, at, cnt = 0;

    if (!inside(x, y) || dist[m] == WAY_NONE) return 0;

    len = dist[m];
    for (n = len; n > 0; n--) {
        tile[n] = m;
        m -= step_x[from[m]] + step_y[from[m]] * WAY_SIZE;
    }
    tile[0] = m;

    for (at = 0; at < len && cnt < max; at = n) {
        for (n = at + 1; n < len && straight(block, tile[at] % WAY_SIZE, tile[at] / WAY_SIZE, tile[n + 1] % WAY_SIZE, tile[n + 1] / WAY_SIZE); n++);
        point[cnt][0] = tile[n] % WAY_SIZE;
        point[cnt][1] = tile[n] / WAY_SIZE;
        cnt++;
    }
    return cnt;
}

// One point of the search: behind a link, or arrived by transport.
struct state {
    int cost; // -1: not found yet
    int done;
    int first; // the link that leaves the player's area part
    int transport; // number chosen at the first link
    int locked; // through a door without the key
};

struct search {
    const struct way_who *who;
    int keys, rules; // obey locked doors, and levels and the like
    struct state state[MAXSTATE];
    int heap[MAXSTATE * 8][2], used;
};

static int first_link[MAXSTATE + 2]; // links of a part are in a row

static void index_links(void) {
    static int ready;
    int n, node = 0;

    if (ready) return;
    for (n = 0; n < way_link_cnt; n++) {
        while (node <= way_links[n].from) first_link[node++] = n;
    }
    while (node <= way_nodes) first_link[node++] = way_link_cnt;
    ready = 1;
}

static void push(struct search *s, int nr, int cost) {
    int n, p;

    if (s->used == MAXSTATE * 8) return;
    for (n = s->used++; n && s->heap[p = (n - 1) / 2][0] > cost; n = p) {
        s->heap[n][0] = s->heap[p][0];
        s->heap[n][1] = s->heap[p][1];
    }
    s->heap[n][0] = cost;
    s->heap[n][1] = nr;
}

static int pop(struct search *s) {
    int top, n, c, cost, nr;

    if (!s->used) return -1;
    top = s->heap[0][1];
    cost = s->heap[--s->used][0];
    nr = s->heap[s->used][1];
    for (n = 0; (c = 2 * n + 1) < s->used; n = c) {
        if (c + 1 < s->used && s->heap[c + 1][0] < s->heap[c][0]) c++;
        if (s->heap[c][0] >= cost) break;
        s->heap[n][0] = s->heap[c][0];
        s->heap[n][1] = s->heap[c][1];
    }
    s->heap[n][0] = cost;
    s->heap[n][1] = nr;
    return top;
}

static void reach(struct search *s, int nr, int cost, int first, int transport, int locked) {
    struct state *t = s->state + nr;

    if (t->done || (t->cost != -1 && t->cost <= cost)) return;
    t->cost = cost;
    t->first = first;
    t->transport = transport;
    t->locked = locked;
    push(s, nr, cost);
}

// Takes link nr after cost tiles; before: the state it starts from, NULL from the player's feet.
static void take(struct search *s, int nr, int cost, const struct state *before) {
    const struct way_link *l = way_links + nr;
    const struct way_who *who = s->who;
    int n, first = before ? before->first : nr, locked = before ? before->locked : 0, transport = before ? before->transport : 0;

    if (s->rules) {
        if (l->minlevel > who->level || (l->maxlevel && who->level > l->maxlevel)) return;
        if (l->arch && !who->arch) return;
        if (l->bran && !(who->seen & (1ull << 22))) return; // as teleport_driver()
        if (l->kind == WAY_NPC && !way_has_key(who, l->key)) return;
    }
    if (l->kind == WAY_DOOR && !way_has_key(who, l->key)) {
        if (s->keys) return;
        locked = 1;
    }

    if (l->kind != WAY_TRANSPORT) {
        reach(s, nr, cost + USE_COST, first, transport, locked);
        return;
    }
    for (n = 0; n < way_arrival_cnt; n++) {
        if (!(who->seen & (1ull << way_arrivals[n].nr))) continue;
        if (way_arrivals[n].nr == 22 && !who->arch) continue;
        reach(s, way_link_cnt + n, cost + TRANSPORT_COST, first, before ? transport : way_arrivals[n].nr, locked);
    }
}

// The tile of the goal that is nearest to walk to.
static int nearest(const unsigned short *dist, const struct way_goal *g, int *gx, int *gy) {
    int x, y, r = g->radius ? g->radius : 1, best = WAY_NONE;

    for (y = g->y - r; y <= g->y + r; y++) {
        for (x = g->x - r; x <= g->x + r; x++) {
            if (!inside(x, y) || dist[x + y * WAY_SIZE] >= best) continue;
            if (g->radius && (x - g->x) * (x - g->x) + (y - g->y) * (y - g->y) > r * r) continue;
            best = dist[x + y * WAY_SIZE];
            *gx = x;
            *gy = y;
        }
    }
    return best == WAY_NONE ? -1 : best;
}

static int search(struct search *s, int area, const unsigned short *dist, const struct way_goal *goal, int goals, struct way_leg *leg) {
    int n, i, nr, row, walk, node, cost, best = -1, best_state = -1;

    for (n = 0; n < way_link_cnt + way_arrival_cnt; n++) {
        s->state[n].cost = -1;
        s->state[n].done = 0;
    }
    s->used = 0;

    for (n = 0; n < way_link_cnt; n++) {
        if (way_links[n].area != area || dist[way_links[n].sx + way_links[n].sy * WAY_SIZE] == WAY_NONE) continue;
        if (way_links[n].kind == WAY_DOOR && way_has_key(s->who, way_links[n].key)) continue; // the flood went through it
        take(s, n, dist[way_links[n].sx + way_links[n].sy * WAY_SIZE], NULL);
    }

    while ((nr = pop(s)) != -1) {
        struct state *t = s->state + nr;

        if (t->done) continue;
        t->done = 1;
        if (best != -1 && t->cost >= best) break;
        if (nr < way_link_cnt) {
            row = way_links[nr].row;
            node = way_links[nr].to;
        } else {
            row = way_arrivals[nr - way_link_cnt].row;
            node = way_arrivals[nr - way_link_cnt].node;
        }
        for (i = 0; i < way_spot_cnt; i++) {
            if (way_spots[i].node != node || (walk = way_walks[row + way_spots[i].col]) == WAY_NONE) continue;
            for (n = 0; n < goals; n++) {
                if (goal[n].area != way_spots[i].area || goal[n].x != way_spots[i].x || goal[n].y != way_spots[i].y || goal[n].radius != way_spots[i].radius) continue;
                cost = t->cost + walk;
                if (best != -1 && cost >= best) continue;
                best = cost;
                best_state = nr;
                leg->goal = n;
            }
        }
        for (n = first_link[node]; n < first_link[node + 1]; n++) {
            if ((walk = way_walks[row + way_links[n].col]) != WAY_NONE) take(s, n, t->cost + walk, t);
        }
    }
    if (best_state == -1) return 0;

    n = s->state[best_state].first;
    leg->kind = way_links[n].kind;
    leg->x = way_links[n].x;
    leg->y = way_links[n].y;
    leg->sx = way_links[n].sx;
    leg->sy = way_links[n].sy;
    leg->transport = s->state[best_state].transport;
    leg->to_area = way_links[n].to_area;
    for (i = 0; leg->kind == WAY_TRANSPORT && i < way_arrival_cnt; i++) {
        if (way_arrivals[i].nr == leg->transport) leg->to_area = way_arrivals[i].area;
    }
    leg->tiles = best;
    return s->state[best_state].locked ? 2 : 1;
}

int way_find(const struct way_who *who, int area, const unsigned short *dist, const struct way_goal *goal, int goals, struct way_leg *leg) {
    static struct search s;
    struct way_leg other;
    int n, i, d, x = 0, y = 0, best = -1;

    index_links();
    memset(leg, 0, sizeof(*leg));

    // what can be walked to: on the same floor as the goal, or the circle would reach into the cellar
    for (n = 0; n < goals; n++) {
        if (goal[n].area != area) continue;
        for (i = 0; i < way_spot_cnt; i++) {
            const struct way_spot *p = way_spots + i;
            if (p->area == area && p->x == goal[n].x && p->y == goal[n].y && p->radius == goal[n].radius && dist[p->px + p->py * WAY_SIZE] != WAY_NONE) break;
        }
        if (i == way_spot_cnt || (d = nearest(dist, goal + n, &x, &y)) == -1 || (best != -1 && d >= best)) continue;
        best = d;
        leg->goal = n;
        leg->kind = WAY_PLACE;
        leg->x = goal[n].radius ? x : goal[n].x;
        leg->y = goal[n].radius ? y : goal[n].y;
        leg->sx = x;
        leg->sy = y;
        leg->to_area = area;
        leg->tiles = d;
    }
    if (!best) return WAY_HERE;

    s.who = who;
    s.keys = s.rules = 1;
    memset(&other, 0, sizeof(other));
    if (search(&s, area, dist, goal, goals, &other) && (best == -1 || other.tiles < best)) { // a hole may be the shorter way, or another goal nearer
        *leg = other;
        return WAY_OK;
    }
    if (best != -1) return WAY_OK;

    s.keys = 0;
    if (search(&s, area, dist, goal, goals, leg)) return WAY_LOCKED;
    s.rules = 0;
    if (search(&s, area, dist, goal, goals, leg)) return WAY_NOTYET;
    memset(leg, 0, sizeof(*leg));
    return WAY_NO;
}
