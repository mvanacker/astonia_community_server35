/*
 * Unit test for the guide's ways (src/questway.c) on the real maps, which
 * questway_maps.py takes from the zone files: questway_test FILE.
 *
 * 1. From everybody who gives a quest to every place of a step: the player follows
 *    the answers area by area until he is there, and never walks through a wall or
 *    a door he has no key for.
 * 2. The same with empty pockets and a low level: a way is given only where he can go.
 * 3. Small maps for the walk itself, and how long the longest search takes.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "questway.h"

#define AREAS 64
#define MAXDOOR 400

static int fails, checks;

#define CHECK(cond, ...)                 \
    do {                                 \
        checks++;                        \
        if (!(cond) && fails++ < 30) {   \
            printf("FAIL " __VA_ARGS__); \
            printf("\n");                \
        }                                \
    } while (0)

static unsigned char raw[AREAS][WAY_TILES];
static int doors[AREAS];
static struct {
    int x, y;
    unsigned int key;
} door[AREAS][MAXDOOR];

static unsigned char block[WAY_TILES], from[WAY_TILES];
static unsigned short dist[WAY_TILES];

static int load(char *name) {
    FILE *f = fopen(name, "rb");
    int nr, cnt = 0;

    if (!f) return 0;
    while (fread(&nr, 4, 1, f) == 1) {
        if (nr < 0 || nr >= AREAS || fread(raw[nr], 1, WAY_TILES, f) != WAY_TILES || fread(&doors[nr], 4, 1, f) != 1 || doors[nr] > MAXDOOR) return 0;
        if (fread(door[nr], 12, doors[nr], f) != (size_t)doors[nr]) return 0;
        cnt++;
    }
    fclose(f);
    return cnt;
}

static void set_block(const struct way_who *who, int area) {
    int n;

    for (n = 0; n < WAY_TILES; n++) block[n] = raw[area][n] != 0;
    for (n = 0; n < doors[area]; n++) {
        if (way_has_key(who, door[area][n].key)) block[door[area][n].x + door[area][n].y * WAY_SIZE] = 0;
    }
}

// a free tile near x,y, where somebody sent there comes to stand
static int stand(int area, int *x, int *y) {
    int r, tx, ty;

    for (r = 0; r < 7; r++) {
        for (ty = *y - r; ty <= *y + r; ty++) {
            for (tx = *x - r; tx <= *x + r; tx++) {
                if (tx < 1 || ty < 1 || tx > 254 || ty > 254 || raw[area][tx + ty * WAY_SIZE]) continue;
                *x = tx;
                *y = ty;
                return 1;
            }
        }
    }
    return 0;
}

// Walks the corner points and looks at every tile.
static int walk(int *x, int *y, const struct way_leg *leg) {
    static short point[2000][2];
    int n, cnt = way_points(block, dist, from, leg->sx, leg->sy, point, 2000), steps = 0;

    for (n = 0; n < cnt; n++) {
        int dx = abs(point[n][0] - *x), dy = abs(point[n][1] - *y), sx = point[n][0] > *x ? 1 : -1, sy = point[n][1] > *y ? 1 : -1, err = dx - dy, e2;
        while (*x != point[n][0] || *y != point[n][1]) {
            e2 = 2 * err;
            if (e2 > -dy) {
                err -= dy;
                *x += sx;
            }
            if (e2 < dx) {
                err += dx;
                *y += sy;
            }
            if (block[*x + *y * WAY_SIZE]) return -1;
            steps++;
        }
    }
    return *x == leg->sx && *y == leg->sy ? steps : -1;
}

// Follows the guide. Returns the last answer; legs: how many parts the way had.
static int follow(const struct way_who *who, int area, int x, int y, const struct way_goal *goal, int *legs) {
    struct way_leg leg;
    int n, res;

    for (*legs = 0; *legs < 60; (*legs)++) {
        set_block(who, area);
        way_flood(block, x, y, dist, from);
        res = way_find(who, area, dist, goal, 1, &leg);
        if (res != WAY_OK) return res;
        if (walk(&x, &y, &leg) == -1) return -1;
        if (leg.kind == WAY_PLACE) return WAY_HERE;
        if (leg.kind == WAY_TRANSPORT) {
            for (n = 0; n < way_arrival_cnt && way_arrivals[n].nr != leg.transport; n++);
            if (n == way_arrival_cnt || !(who->seen & (1ull << leg.transport))) return -2;
            area = way_arrivals[n].area;
            x = way_arrivals[n].x;
            y = way_arrivals[n].y;
            continue;
        }
        for (n = 0; n < way_link_cnt; n++) {
            const struct way_link *l = way_links + n;
            if (l->area == area && l->kind == leg.kind && l->x == leg.x && l->y == leg.y && l->sx == leg.sx && l->sy == leg.sy && l->to_area == leg.to_area) break;
        }
        if (n == way_link_cnt) return -3;
        if (way_links[n].minlevel > who->level || (way_links[n].maxlevel && who->level > way_links[n].maxlevel) || way_links[n].arch > who->arch) return -4;
        if (way_links[n].key && !way_has_key(who, way_links[n].key)) return -5;
        area = way_links[n].to_area;
        x = way_links[n].tx;
        y = way_links[n].ty;
    }
    return -6;
}

static void all_places(void) {
    static struct way_who rich, poor;
    static const int start[][3] = {{1, 126, 179}, {3, 165, 207}, {17, 54, 111}, {29, 192, 226}, {36, 87, 123}, {37, 98, 63}, {19, 229, 236}};
    int n, a, s, res, legs, most = 0, ok = 0, locked = 0, never = 0;
    struct way_goal g, last = {0, 0, 0, 0};
    struct timespec t1, t2;
    double ms;

    rich.level = 100;
    rich.arch = 1;
    rich.seen = 1ull << 22;
    for (n = 0; n < way_link_cnt; n++) {
        if (way_links[n].key && !way_has_key(&rich, way_links[n].key)) {
            if (rich.keys == WAY_KEYS) break;
            rich.key[rich.keys++] = way_links[n].key;
        }
    }
    CHECK(n == way_link_cnt, "more than %d kinds of keys", WAY_KEYS);
    poor.level = 10;

    clock_gettime(CLOCK_MONOTONIC, &t1);
    for (a = s = 0; a < (int)(sizeof(start) / sizeof(start[0])); a++) {
        for (n = 0; n < way_spot_cnt; n++) {
            g.area = way_spots[n].area;
            g.x = way_spots[n].x;
            g.y = way_spots[n].y;
            g.radius = way_spots[n].radius;
            if (!memcmp(&g, &last, sizeof(g))) continue;
            last = g;
            int x = start[a][1], y = start[a][2];
            CHECK(stand(start[a][0], &x, &y), "nowhere to stand in area %d", start[a][0]);

            res = follow(&rich, start[a][0], x, y, &g, &legs);
            s += legs + 1;
            CHECK(res == WAY_HERE || (res > 0 && start[a][0] == 36 && g.area != 36), "from area %d to %d: %d,%d (%d): %d after %d parts", start[a][0], g.area, g.x, g.y, g.radius, res, legs);
            if (legs > most) most = legs;

            res = follow(&poor, start[a][0], x, y, &g, &legs);
            s += legs + 1;
            CHECK(res > 0, "poor: from area %d to %d: %d,%d (%d): %d after %d parts", start[a][0], g.area, g.x, g.y, g.radius, res, legs);
            CHECK(!legs || res != WAY_LOCKED, "poor: first told there is a way, then from area %d to %d: %d,%d it is locked", start[a][0], g.area, g.x, g.y);
            if (res == WAY_HERE) ok++;
            else if (res == WAY_LOCKED) locked++;
            else never++;
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &t2);
    ms = (t2.tv_sec - t1.tv_sec) * 1000.0 + (t2.tv_nsec - t1.tv_nsec) / 1e6;
    printf("%d answers, %.2f ms each, longest way %d parts; without keys %d of %d places open, %d behind a door, %d closed\n", s, ms / s, most, ok, ok + locked + never, locked, never);
    CHECK(ms / s < 20, "%.2f ms for an answer is too slow", ms / s);
}

static void small_maps(void) {
    short p[10][2];
    struct way_who who = {.level = 10};
    struct way_leg leg;
    struct way_goal g = {99, 10, 10, 0};
    int n;

    memset(block, 0, sizeof(block));
    way_flood(block, 10, 10, dist, from);
    CHECK(dist[30 + 20 * WAY_SIZE] == 20, "an open field: %d steps", dist[30 + 20 * WAY_SIZE]);
    CHECK(way_points(block, dist, from, 30, 20, p, 10) == 1 && p[0][0] == 30 && p[0][1] == 20, "an open field needs no corner");
    CHECK(way_points(block, dist, from, 10, 10, p, 10) == 0, "already there");

    for (n = 1; n < 255; n++) block[20 + n * WAY_SIZE] = n != 50; // a wall with one gap
    way_flood(block, 10, 10, dist, from);
    n = way_points(block, dist, from, 30, 10, p, 10);
    CHECK(n >= 2 && n <= 4 && p[n - 1][0] == 30 && p[n - 1][1] == 10, "through the gap with %d corners", n);
    CHECK(way_points(block, dist, from, 30, 10, p, 1) == 1 && p[0][1] > 30, "cut off at the far end");

    block[20 + 50 * WAY_SIZE] = 1;
    way_flood(block, 10, 10, dist, from);
    CHECK(dist[30 + 10 * WAY_SIZE] == WAY_NONE && way_points(block, dist, from, 30, 10, p, 10) == 0, "a closed wall");

    memset(block, 1, sizeof(block)); // two rooms that touch at a corner
    block[10 + 10 * WAY_SIZE] = block[11 + 11 * WAY_SIZE] = 0;
    CHECK(way_flood(block, 10, 10, dist, from) == 1, "nobody squeezes through a corner");

    CHECK(way_find(&who, 1, dist, &g, 1, &leg) == WAY_NO, "a place nobody knows");
    CHECK(way_find(&who, 1, dist, &g, 0, &leg) == WAY_NO, "no goal at all");
}

static void transports(void) {
    struct way_who who = {.level = 30};
    struct way_goal g = {16, 25, 113, 0}; // the hermit
    struct way_leg leg;
    int x = 126, y = 179, legs, walked, res;

    stand(1, &x, &y);
    set_block(&who, 1);
    way_flood(block, x, y, dist, from);
    CHECK(way_find(&who, 1, dist, &g, 1, &leg) == WAY_OK && leg.kind == WAY_TELEPORT && leg.to_area == 3, "on foot by way of Aston: kind %d to %d", leg.kind, leg.to_area);
    res = follow(&who, 1, x, y, &g, &walked);
    CHECK(res == WAY_HERE, "on foot to the hermit: %d", res);

    who.seen = 1ull << 20;
    way_flood(block, x, y, dist, from);
    set_block(&who, 1);
    way_flood(block, x, y, dist, from);
    CHECK(way_find(&who, 1, dist, &g, 1, &leg) == WAY_OK && leg.kind == WAY_TRANSPORT && leg.transport == 20 && leg.to_area == 16, "by transport: kind %d, number %d", leg.kind, leg.transport);
    res = follow(&who, 1, x, y, &g, &legs);
    CHECK(res == WAY_HERE && legs < walked, "by transport to the hermit: %d in %d parts, on foot %d", res, legs, walked);
}

int main(int argc, char **args) {
    if (argc < 2 || load(args[1]) < 30) {
        printf("FAIL no maps\n");
        return 1;
    }
    small_maps();
    transports();
    all_places();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
