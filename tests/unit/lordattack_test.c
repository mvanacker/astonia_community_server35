/*
 * Unit test for src/lordattack.c: every marked attack of a demon lord marks
 * the one he hunts, ends at walls, fits the message, and can be walked out of.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "intent.h"
#include "lordattack.h"

static int failures = 0, checks = 0;

static void expect(int ok, const char *what, int element, int nr, int dx, int dy) {
    checks++;
    if (ok) return;
    if (failures++ < 20) printf("FAIL %s (element %d, attack %d, hunted at %d,%d)\n", what, element, nr, dx, dy);
}

// He sees the marks, needs REACTION ticks, then takes WALK ticks a tile and
// never steps diagonally, which is slower than any character in the game.
#define REACTION 12
#define WALK 10
#define SIZE 41
#define MID 20
#define STEPS 24

static int wall_x = 1000;

static int open_ground(int x, int y) {
    return 0;
}

static int one_wall(int x, int y) {
    return x >= wall_x;
}

// The room ends right behind the hunted, to one side or to two.
static int end_x[2], end_y[2];

static int corner(int x, int y) {
    return x <= end_x[0] || x >= end_x[1] || y <= end_y[0] || y >= end_y[1];
}

static int burns(const struct lord_mark *m, int cnt, int x, int y, int from, int to) {
    int n;

    for (n = 0; n < cnt; n++)
        if (m[n].ticks <= to && m[n].ticks + m[n].stay >= from && lord_mark_hits(m + n, x, y)) return 1;
    return 0;
}

// The least number of steps he needs until every mark is over, -1 if he can't stay out of them.
static int walk_out(const struct lord_mark *m, int cnt, int px, int py, int (*wall)(int x, int y)) {
    static const int step[5][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    static int at[SIZE][SIZE], next[SIZE][SIZE];
    int t, x, y, n, nx, ny, from, best = -1;

    memset(at, -1, sizeof(at));
    at[py][px] = 0;
    for (t = 0; t < STEPS; t++) {
        from = REACTION + t * WALK;
        memset(next, -1, sizeof(next));
        for (y = 1; y < SIZE - 1; y++) {
            for (x = 1; x < SIZE - 1; x++) {
                if (at[y][x] < 0) continue;
                for (n = 0; n < 5; n++) {
                    nx = x + step[n][0];
                    ny = y + step[n][1];
                    if (nx == MID && ny == MID) continue; // the lord stands there
                    if (wall(nx, ny)) continue;
                    // on his way he counts on both tiles
                    if (burns(m, cnt, x, y, from, from + WALK) || burns(m, cnt, nx, ny, from, from + WALK)) continue;
                    if (next[ny][nx] < 0 || next[ny][nx] > at[y][x] + (n > 0)) next[ny][nx] = at[y][x] + (n > 0);
                }
            }
        }
        memcpy(at, next, sizeof(at));
    }
    for (y = 0; y < SIZE; y++)
        for (x = 0; x < SIZE; x++)
            if (at[y][x] >= 0 && (best < 0 || at[y][x] < best)) best = at[y][x];
    return best;
}

static void test_patterns(void) {
    struct lord_mark m[LORD_MARKS];
    unsigned char buf[1 + LORD_MARKS * LORD_MARK_LEN];
    int element, nr, dx, dy, n, cnt, hit, fits, first;

    for (element = LORD_EARTH; element < LORD_ELEMENTS; element++) {
        first = element >= LORD_STONE ? LORD_QUICK : LORD_WINDUP;
        for (nr = 0; nr < LORD_PATTERNS; nr++) {
            for (dy = -LORD_REACH; dy <= LORD_REACH; dy++) {
                for (dx = -LORD_REACH; dx <= LORD_REACH; dx++) {
                    if (!dx && !dy) continue;
                    cnt = lord_pattern(element, nr, MID, MID, MID + dx, MID + dy, open_ground, m);
                    expect(cnt > 0 && cnt <= LORD_MARKS, "marks something", element, nr, dx, dy);
                    for (n = hit = 0, fits = 1; n < cnt; n++) {
                        if (m[n].ticks == first && lord_mark_hits(m + n, MID + dx, MID + dy)) hit = 1;
                        if (m[n].ticks < first || m[n].ticks + m[n].stay > 255) fits = 0;
                        if (abs(m[n].x1 - MID - dx) > 127 || abs(m[n].y2 - MID - dy) > 127) fits = 0;
                    }
                    expect(hit, "the first wave marks the hunted", element, nr, dx, dy);
                    expect(fits, "fits its message", element, nr, dx, dy);
                    expect(lord_pack(buf, m, cnt, MID + dx, MID + dy) == 1 + cnt * LORD_MARK_LEN, "length of the message", element, nr, dx, dy);
                    n = walk_out(m, cnt, MID + dx, MID + dy, open_ground);
                    expect(n >= 1, "can be walked out of", element, nr, dx, dy);
                }
            }
        }
    }
}

// The same with his back to the wall, or in a corner.
static void test_corners(void) {
    struct lord_mark m[LORD_MARKS];
    int element, nr, dx, dy, n, cnt;

    for (element = LORD_EARTH; element < LORD_ELEMENTS; element++) {
        for (nr = 0; nr < LORD_PATTERNS; nr++) {
            for (dy = -LORD_REACH; dy <= LORD_REACH; dy++) {
                for (dx = -LORD_REACH; dx <= LORD_REACH; dx++) {
                    for (n = 1; n < 9 && (dx || dy); n++) { // each side: none, this one, the other
                        end_x[0] = n % 3 == 1 && dx <= 0 ? MID + dx - 1 : -1;
                        end_x[1] = n % 3 == 2 && dx >= 0 ? MID + dx + 1 : SIZE;
                        end_y[0] = n / 3 == 1 && dy <= 0 ? MID + dy - 1 : -1;
                        end_y[1] = n / 3 == 2 && dy >= 0 ? MID + dy + 1 : SIZE;
                        cnt = lord_pattern(element, nr, MID, MID, MID + dx, MID + dy, corner, m);
                        expect(walk_out(m, cnt, MID + dx, MID + dy, corner) >= 1, "a way out of the corner", element, nr, dx, dy);
                    }
                }
            }
        }
    }
}

static void test_walls(void) {
    struct lord_mark m[LORD_MARKS];
    int element, nr, n, i, cnt, x, y;

    wall_x = MID + 4;
    for (element = LORD_EARTH; element < LORD_ELEMENTS; element++) {
        for (nr = 0; nr < LORD_PATTERNS; nr++) {
            cnt = lord_pattern(element, nr, MID, MID, MID + 3, MID + 1, one_wall, m);
            for (n = 0; n < cnt; n++) {
                for (i = 0; i <= lord_line_length(m + n); i++) {
                    lord_line_tile(m + n, i, &x, &y);
                    expect(!one_wall(x, y), "ends at the wall", element, nr, 3, 1);
                }
            }
        }
    }
}

static void test_circle(void) {
    struct lord_mark m[LORD_MARKS];
    int n, x, y, cnt, near = 0, safe = 0;

    // the circle of fireballs covers everything beside him and leaves gaps from two tiles on
    cnt = lord_pattern(LORD_FIRE, 0, MID, MID, MID + 1, MID, open_ground, m);
    expect(cnt == 8, "eight fireballs", LORD_FIRE, 0, 1, 0);
    for (y = -2; y <= 2; y++) {
        for (x = -2; x <= 2; x++) {
            if (!x && !y) continue;
            int hit = 0;
            for (n = 0; n < cnt; n++) hit |= lord_mark_hits(m + n, MID + x, MID + y);
            if (abs(x) < 2 && abs(y) < 2) near += hit;
            else safe += !hit;
        }
    }
    expect(near == 8, "nobody beside him is safe", LORD_FIRE, 0, 1, 0);
    expect(safe == 8, "the gaps two tiles away", LORD_FIRE, 0, 1, 0);
}

static void test_pack(void) {
    struct lord_mark m = {.x1 = 10, .y1 = 12, .x2 = 20, .y2 = 5, .radius = 1, .ticks = 42, .stay = 96, .kind = INTENT_LBALL};
    const unsigned char want[] = {1, 253, 0, 7, 249, 1, 42, 96, 3};
    unsigned char buf[16];

    expect(lord_pack(buf, &m, 1, 13, 12) == sizeof(want) && !memcmp(buf, want, sizeof(want)), "the bytes sent", -1, 0, 0, 0);
}

// Whoever never moves is hit once by each wave that marks him, and by two at most.
static void test_standing_still(void) {
    struct lord_mark m[LORD_MARKS];
    struct lord_once once;
    int element, nr, dx, dy, n, cnt, hits, marks, most = 0;

    for (element = LORD_FIRE; element < LORD_ELEMENTS; element++) {
        for (nr = 0; nr < LORD_PATTERNS; nr++) {
            for (dy = -LORD_REACH; dy <= LORD_REACH; dy++) {
                for (dx = -LORD_REACH; dx <= LORD_REACH; dx++) {
                    if (!dx && !dy) continue;
                    memset(&once, 0, sizeof(once));
                    cnt = lord_pattern(element, nr, MID, MID, MID + dx, MID + dy, open_ground, m);
                    for (n = hits = marks = 0; n < cnt; n++) {
                        if (!lord_mark_hits(m + n, MID + dx, MID + dy)) continue;
                        marks++;
                        hits += lord_first_hit(&once, 1000 + m[n].ticks, 1);
                    }
                    if (marks > most) most = marks;
                    // beside a fire lord every ball of the circle is near, one in each wave; Hell's last attack has three waves
                    expect(hits >= 1 && hits <= ((abs(dx) < 2 && abs(dy) < 2) || (element == LORD_HELL && nr == 3) ? 3 : 2), "hits on somebody who stays", element, nr, dx, dy);
                }
            }
        }
    }
    expect(most >= 4, "marks do cross each other", -1, 0, 0, 0);
}

static void test_first_hit(void) {
    struct lord_once once = {0};
    int n;

    expect(lord_first_hit(&once, 50, 7), "the first mark hits", -1, 0, 0, 0);
    expect(!lord_first_hit(&once, 50, 7), "another of the same wave doesn't", -1, 0, 0, 0);
    expect(lord_first_hit(&once, 50, 8), "but somebody else", -1, 0, 0, 0);
    expect(lord_first_hit(&once, 68, 7), "and the next wave", -1, 0, 0, 0);
    for (n = 0; n < LORD_ONCE * 2; n++) expect(lord_first_hit(&once, 80, n + 1), "a crowd is hit", -1, 0, 0, 0);
}

int main(void) {
    test_patterns();
    test_corners();
    test_walls();
    test_circle();
    test_pack();
    test_standing_still();
    test_first_hit();

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
