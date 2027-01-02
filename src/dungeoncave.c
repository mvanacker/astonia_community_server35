/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Random dungeons: caves and winding tunnels, see dungeon.h. Everything is dug
 * with a square of 3 x 3 tiles that goes a tile at a time, so no way can be
 * narrower. First the boss's cave, with one way out of it, the place of his
 * seal. Then tunnel after tunnel, mostly on from the newest cave, each with a
 * cave at its end, until no more fits. A room is a cave and the tunnel to it.
 */

#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "dungeon.h"

// ---- what the mines look like ----
#define DIGS 400 // tunnels tried
#define DIGS_FAILED 120 // in a row: it is full
#define TUNNEL_LEAST 4 // steps of the square before a cave may begin
#define TUNNEL_MOST 11
#define TURN 30 // chance in 100 of a step to go round a corner, once it went 2 tiles
#define ONWARD 70 // chance in 100 that the next tunnel starts at the newest cave
#define CAVE_LEAST 30 // tiles of a cave and its tunnel; smaller ones are filled up again
#define ROUGH 30 // of 100 steps at the edge of a cave, so many are left out
#define PILLARS 40 // tries to leave a pillar standing
#define SECOND_WAYS 500 // tries to dig through between two caves
#define OUT_OF_DEADEND 1000 // and out of one that has no other way
#define BAD_DEADENDS 1 // so many may be left, for a shrine
#define SECOND_LENGTH 7 // tiles of rock at most

static const int dx[4] = {1, 0, -1, 0}, dy[4] = {0, 1, 0, -1};

static int inside(int x, int y) { return x >= 2 && y >= 2 && x <= DUN_SIZE - 3 && y <= DUN_SIZE - 3; }

static int all_floor(const struct dun_layout *l, int x, int y, int zone) { // the square with this middle
    int n;

    if (!inside(x, y)) return 0;
    for (n = 0; n < 9; n++)
        if (l->tile[y + n / 3 - 1][x + n % 3 - 1] != DUN_FLOOR || l->zone[y + n / 3 - 1][x + n % 3 - 1] != zone) return 0;
    return 1;
}

static void dig(struct dun_layout *l, int x, int y, int zone) {
    int n;

    for (n = 0; n < 9; n++) {
        unsigned char *t = &l->tile[y + n / 3 - 1][x + n % 3 - 1];

        if (*t == DUN_FLOOR) continue;
        *t = DUN_FLOOR;
        l->zone[y + n / 3 - 1][x + n % 3 - 1] = zone;
    }
}

// Is there rock all around this square, but for these two rooms?
static int clear_of(const struct dun_layout *l, int x, int y, int zone, int other) {
    int tx, ty;

    if (!inside(x, y)) return 0;
    for (ty = max(0, y - 2); ty <= min(DUN_SIZE - 1, y + 2); ty++)
        for (tx = max(0, x - 2); tx <= min(DUN_SIZE - 1, x + 2); tx++)
            if (l->tile[ty][tx] == DUN_FLOOR && l->zone[ty][tx] != zone && l->zone[ty][tx] != other) return 0;
    return 1;
}

// A cave around a spot, as far as the rock allows, up to wd x hg steps of the square.
static void cave(struct dun_layout *l, int x, int y, int zone, int wd, int hg) {
    unsigned char seen[DUN_SIZE][DUN_SIZE] = {{0}};
    short queue[DUN_SIZE * DUN_SIZE];
    int x1 = x - dun_roll(wd), y1 = y - dun_roll(hg), head = 0, tail = 0, n, nx, ny, edge;

    queue[tail++] = x + y * DUN_SIZE;
    seen[y][x] = 1;
    while (head < tail) {
        x = queue[head] % DUN_SIZE;
        y = queue[head++] / DUN_SIZE;
        dig(l, x, y, zone);
        for (n = 0; n < 4; n++) {
            nx = x + dx[n];
            ny = y + dy[n];
            if (nx < x1 || ny < y1 || nx >= x1 + wd || ny >= y1 + hg || !inside(nx, ny) || seen[ny][nx]) continue;
            edge = nx == x1 || ny == y1 || nx == x1 + wd - 1 || ny == y1 + hg - 1;
            seen[ny][nx] = 1;
            if ((edge && dun_roll(100) < ROUGH) || !clear_of(l, nx, ny, zone, zone)) continue;
            queue[tail++] = nx + ny * DUN_SIZE;
        }
    }
}

static int tiles_of(const struct dun_layout *l, int zone) {
    int n, cnt = 0;

    for (n = 0; n < DUN_SIZE * DUN_SIZE; n++) cnt += l->zone[n / DUN_SIZE][n % DUN_SIZE] == zone;
    return cnt;
}

// A tunnel out of a room with a new room at its end. 0: no room for it here
static int tunnel(struct dun_layout *l, int from, int zone) {
    unsigned char tile[DUN_SIZE][DUN_SIZE], was[DUN_SIZE][DUN_SIZE];
    int x, y, n, dir, steps, want, straight = 0, tries;

    for (tries = 0; tries < 40; tries++) {
        x = 2 + dun_roll(DUN_SIZE - 4);
        y = 2 + dun_roll(DUN_SIZE - 4);
        if (all_floor(l, x, y, from)) break;
    }
    if (tries == 40) return 0;
    dir = dun_roll(4);
    while (all_floor(l, x + dx[dir], y + dy[dir], from)) x += dx[dir], y += dy[dir];
    for (n = 1; n <= 3; n++) // straight out, through solid rock
        if (!inside(x + n * dx[dir], y + n * dy[dir]) || !clear_of(l, x + n * dx[dir], y + n * dy[dir], from, from)) return 0;
    for (n = -2; n <= 2; n++) // with rock on both sides, so nothing else becomes a part of the way
        if (l->tile[y + 2 * dy[dir] + n * dx[dir]][x + 2 * dx[dir] + n * dy[dir]] == DUN_FLOOR) return 0;

    memcpy(tile, l->tile, sizeof(tile));
    memcpy(was, l->zone, sizeof(was));
    want = TUNNEL_LEAST + dun_roll(TUNNEL_MOST - TUNNEL_LEAST + 1);
    for (steps = 1; steps <= want; steps++) {
        if (steps > 3 && straight >= 2 && dun_roll(100) < TURN) {
            n = (dir + (dun_roll(2) ? 1 : 3)) % 4;
            if (clear_of(l, x + 2 * dx[n], y + 2 * dy[n], zone, zone)) dir = n, straight = 0;
        }
        if (!clear_of(l, x + dx[dir], y + dy[dir], zone, steps > 3 ? zone : from)) {
            for (n = 1; n < 4; n += 2) // round the corner, if there is one
                if (steps > 3 && clear_of(l, x + dx[(dir + n) % 4], y + dy[(dir + n) % 4], zone, zone)) break;
            if (steps <= 3 || n > 3) break;
            dir = (dir + n) % 4;
            straight = 0;
        }
        x += dx[dir];
        y += dy[dir];
        dig(l, x, y, zone);
        straight++;
    }
    if (steps > 3) n = dun_roll(3) ? 3 + dun_roll(2) : 6 + dun_roll(3), cave(l, x, y, zone, n, max(3, n - 1 + dun_roll(3) - (n > 6)));
    if (steps > 3 && tiles_of(l, zone) >= CAVE_LEAST) return 1;
    memcpy(l->tile, tile, sizeof(tile));
    memcpy(l->zone, was, sizeof(was));
    return 0;
}

// The boss's cave in some corner or at an edge, wide and without pillars, with the three tiles of his seal.
static int boss_cave(struct dun_layout *l) {
    unsigned char tile[DUN_SIZE][DUN_SIZE], zone[DUN_SIZE][DUN_SIZE];
    int wd = 6 + dun_roll(2), hg = 6 + dun_roll(2), x1, y1, x, y, cut[4], n, dir, tries; // steps of the square

    x1 = 2 + (dun_roll(3) ? dun_roll(2) * (DUN_SIZE - 4 - wd) : dun_roll(DUN_SIZE - 3 - wd));
    y1 = 2 + (x1 == 2 || x1 == DUN_SIZE - 2 - wd ? dun_roll(DUN_SIZE - 3 - hg) : dun_roll(2) * (DUN_SIZE - 4 - hg));
    for (n = 0; n < 4; n++) cut[n] = dun_roll(4); // the corners are round
    for (y = 0; y < hg; y++) {
        for (x = 0; x < wd; x++) {
            if (x + y < cut[0] || wd - 1 - x + y < cut[1] || x + hg - 1 - y < cut[2] || wd - 1 - x + hg - 1 - y < cut[3]) continue;
            dig(l, x1 + x, y1 + y, 1);
        }
    }
    memcpy(tile, l->tile, sizeof(tile));
    memcpy(zone, l->zone, sizeof(zone));
    for (tries = 0; tries < 60; tries++) {
        dir = dun_roll(4);
        x = dx[dir] > 0 ? x1 + wd - 1 : dx[dir] < 0 ? x1
                                                    : x1 + dun_roll(wd);
        y = dy[dir] > 0 ? y1 + hg - 1 : dy[dir] < 0 ? y1
                                                    : y1 + dun_roll(hg);
        if (!all_floor(l, x, y, 1) || !inside(x + 6 * dx[dir], y + 6 * dy[dir])) continue;
        for (n = -1; n <= 1; n++) {
            l->seal_x[l->seals] = x + 2 * dx[dir] + n * dy[dir];
            l->seal_y[l->seals++] = y + 2 * dy[dir] + n * dx[dir];
        }
        // a tunnel behind it, the beginning of the first room
        for (n = 2; n <= 5; n++) dig(l, x + n * dx[dir], y + n * dy[dir], 2);
        for (n = 0; n < l->seals; n++) l->zone[l->seal_y[n]][l->seal_x[n]] = 0;
        n = 4 + dun_roll(4);
        x += 5 * dx[dir];
        y += 5 * dy[dir];
        cave(l, x, y, 2, n, 3 + dun_roll(4));
        if (tiles_of(l, 2) >= CAVE_LEAST) return 1;
        memcpy(l->tile, tile, sizeof(tile));
        memcpy(l->zone, zone, sizeof(zone));
        l->seals = 0;
    }
    return 0;
}

// Which rooms have a way between them
static void find_touching(const struct dun_layout *l, unsigned char touch[DUN_ROOMS + 1][DUN_ROOMS + 1]) {
    int x, y, a, b, n;

    memset(touch, 0, (DUN_ROOMS + 1) * (DUN_ROOMS + 1));
    for (y = 1; y < DUN_SIZE - 1; y++)
        for (x = 1; x < DUN_SIZE - 1; x++)
            for (n = 0; n < 2; n++) {
                a = l->zone[y][x];
                b = l->zone[y + n][x + !n];
                if (a && b && a != b) touch[a][b] = touch[b][a] = 1;
            }
}

static int ways_out(const struct dun_layout *l, unsigned char touch[DUN_ROOMS + 1][DUN_ROOMS + 1], int zone) {
    int n, cnt = zone == 2; // that one has the seal

    for (n = 1; n <= l->rooms; n++) cnt += touch[zone][n];
    return cnt;
}

// Through the rock between two caves, if the way to the boss stays about as long.
static void second_way(struct dun_layout *l, unsigned char touch[DUN_ROOMS + 1][DUN_ROOMS + 1], int far, int only) {
    unsigned char tile[DUN_SIZE][DUN_SIZE], zone[DUN_SIZE][DUN_SIZE];
    short dist[DUN_SIZE][DUN_SIZE];
    int x = 2 + dun_roll(DUN_SIZE - 4), y = 2 + dun_roll(DUN_SIZE - 4), dir = dun_roll(4), from = l->zone[y][x], to = 0, n, k;

    if (from < 2 || (only && from != only) || !all_floor(l, x, y, from)) return;
    while (all_floor(l, x + dx[dir], y + dy[dir], from)) x += dx[dir], y += dy[dir];
    for (n = 1; n <= SECOND_LENGTH + 3; n++) { // every row of three: rock, then the other cave in full
        int tx = x + (n + 1) * dx[dir], ty = y + (n + 1) * dy[dir], floor = 0;

        if (!inside(x + n * dx[dir], y + n * dy[dir])) return;
        for (k = -1; k <= 1; k++) {
            if (l->tile[ty + k * dx[dir]][tx + k * dy[dir]] != DUN_FLOOR) continue;
            floor++;
            if (to && l->zone[ty + k * dx[dir]][tx + k * dy[dir]] != to) return;
            to = l->zone[ty + k * dx[dir]][tx + k * dy[dir]];
            if (to < 2 || to == from) return;
        }
        if (to && !clear_of(l, x + n * dx[dir], y + n * dy[dir], from, to)) return;
        if (floor == 3 && all_floor(l, x + (n + 2) * dx[dir], y + (n + 2) * dy[dir], to)) break;
        if (!to && !clear_of(l, x + n * dx[dir], y + n * dy[dir], from, from)) {
            // somebody is beside it: fine if it is the one we get to
            for (k = -2; k <= 2; k++) {
                int z = l->zone[ty + k * dx[dir]][tx + k * dy[dir]];

                if (z && z != from) to = z;
            }
            if (to < 2 || !clear_of(l, x + n * dx[dir], y + n * dy[dir], from, to)) return;
        }
    }
    if (n > SECOND_LENGTH + 3 || to < 2 || touch[from][to]) return;

    memcpy(tile, l->tile, sizeof(tile));
    memcpy(zone, l->zone, sizeof(zone));
    for (k = 1; k <= n; k++) dig(l, x + k * dx[dir], y + k * dy[dir], from);
    dun_steps(l, l->start_x, l->start_y, dist);
    for (k = 0, n = 10000; k < l->seals; k++) n = min(n, dist[l->seal_y[k]][l->seal_x[k]]);
    if (n * 10 >= far * 9) {
        find_touching(l, touch);
        return;
    }
    memcpy(l->tile, tile, sizeof(tile)); // a short cut
    memcpy(l->zone, zone, sizeof(zone));
}

static void pillar(struct dun_layout *l) {
    int wd = 1 + !dun_roll(3), hg = 1 + !dun_roll(3), x = 2 + dun_roll(DUN_SIZE - 5), y = 2 + dun_roll(DUN_SIZE - 5), zone = l->zone[y][x], n;
    unsigned char tile[DUN_SIZE][DUN_SIZE], was[DUN_SIZE][DUN_SIZE];

    if (zone < 2) return;
    for (n = 0; n < (wd + 6) * (hg + 6); n++) { // three tiles of this cave on each side
        int tx = x - 3 + n % (wd + 6), ty = y - 3 + n / (wd + 6);

        if (tx < 1 || ty < 1 || tx > DUN_SIZE - 2 || ty > DUN_SIZE - 2) return;
        if (l->tile[ty][tx] != DUN_FLOOR && tx >= x - 1 && tx <= x + wd && ty >= y - 1 && ty <= y + hg) return; // a pillar, not a bulge of the wall
    }
    memcpy(tile, l->tile, sizeof(tile));
    memcpy(was, l->zone, sizeof(was));
    for (n = 0; n < wd * hg; n++) l->tile[y + n / wd][x + n % wd] = DUN_WALL, l->zone[y + n / wd][x + n % wd] = 0;
    if (dun_roomy(l, -1)) return;
    memcpy(l->tile, tile, sizeof(tile));
    memcpy(l->zone, was, sizeof(was));
}

int dun_dig_caves(struct dun_layout *l) {
    short dist[DUN_SIZE][DUN_SIZE];
    unsigned char touch[DUN_ROOMS + 1][DUN_ROOMS + 1];
    int n, x, y, k, best, far, cnt[DUN_ROOMS + 1] = {0};
    struct dun_room *r;

    if (!boss_cave(l)) return DUNC_BOSS;
    l->rooms = 2;
    for (n = k = 0; n < DIGS && k < DIGS_FAILED && l->rooms < DUN_ROOMS; n++, k++) {
        if (!tunnel(l, dun_roll(100) < ONWARD && k < 15 ? l->rooms : 2 + dun_roll(l->rooms - 1), l->rooms + 1)) continue;
        l->rooms++;
        k = 0;
    }
    if (l->rooms < dun_type[l->type].min_rooms || l->rooms > dun_type[l->type].max_rooms) return DUNC_ROOMS;

    // the entrance: far from the boss, in a small cave, where a whole square stands at the edge
    dun_steps(l, l->seal_x[1], l->seal_y[1], dist);
    for (y = 0; y < DUN_SIZE; y++)
        for (x = 0; x < DUN_SIZE; x++) cnt[l->zone[y][x]]++;
    for (n = best = 0; n < 4 * DUN_SIZE; n++) {
        k = n % DUN_SIZE;
        x = n / DUN_SIZE == 0 ? 2 : n / DUN_SIZE == 1 ? DUN_SIZE - 3
                                                      : k;
        y = n / DUN_SIZE == 2 ? 2 : n / DUN_SIZE == 3 ? DUN_SIZE - 3
                                                      : k;
        if (!inside(x, y) || l->zone[y][x] < 2 || !all_floor(l, x, y, l->zone[y][x]) || cnt[l->zone[y][x]] > 50) continue;
        k = dist[y][x] * 4 - cnt[l->zone[y][x]] + dun_roll(12);
        if (k <= best || dist[y][x] < DUNG_BOSS_WAY) continue;
        best = k;
        l->start_x = n / DUN_SIZE == 0 ? 1 : n / DUN_SIZE == 1 ? DUN_SIZE - 2
                                                               : x;
        l->start_y = n / DUN_SIZE == 2 ? 1 : n / DUN_SIZE == 3 ? DUN_SIZE - 2
                                                               : y;
    }
    if (!best) return DUNC_NEAR;

    far = dist[l->start_y][l->start_x];
    find_touching(l, touch);
    for (n = 0; n < SECOND_WAYS; n++) second_way(l, touch, far, 0);
    for (k = 2, y = 0; k <= l->rooms; k++) {
        for (n = 0; n < OUT_OF_DEADEND && k != l->zone[l->start_y][l->start_x] && ways_out(l, touch, k) == 1; n++) second_way(l, touch, far, k);
        y += n == OUT_OF_DEADEND && cnt[k] > CAVE_LEAST + 25;
    }
    if (y > BAD_DEADENDS) return DUNC_DEADEND;
    for (n = 0; n < PILLARS; n++) pillar(l);

    l->room[0].boss = 1;
    l->room[l->zone[l->start_y][l->start_x] - 1].entrance = 1;
    for (n = 0; n < l->rooms; n++) l->room[n].x1 = l->room[n].y1 = DUN_SIZE;
    for (y = 0; y < DUN_SIZE; y++) {
        for (x = 0; x < DUN_SIZE; x++) {
            if (!l->zone[y][x]) continue;
            r = l->room + l->zone[y][x] - 1;
            r->x1 = min(r->x1, x);
            r->y1 = min(r->y1, y);
            r->x2 = max(r->x2, x);
            r->y2 = max(r->y2, y);
        }
    }
    for (n = 0; n < l->rooms; n++) l->room[n].doors = ways_out(l, touch, n + 1); // place_shrine() likes dead ends
    l->room[0].doors++;
    return DUNC_GOOD;
}
