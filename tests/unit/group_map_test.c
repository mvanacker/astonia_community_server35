/*
 * Unit test for tools/meta/group.c, the group fights of the metagame
 * simulator: its line of sight and the reach of Warcry must be what
 * src/los.c and src/path.c say, on rooms with random walls.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "server.h"
#include "los.h"
#include "path.h"
#undef calloc

#define GW 31
#define OFF 100

// group.c
int sight(const unsigned char *flag, int xc, int yc, unsigned char *out);
int heard(const unsigned char *flag, int a, int b);

struct map *map;
int mem_usage, maxchars = 10;

void *xcalloc(int size, int ID) {
    return calloc(1, size);
}
int xlog(char *format, ...) {
    return 0;
}
unsigned long long prof_start(int task) {
    return 0;
}
void prof_stop(int task, unsigned long long cycle) {
}

// act.c warcry_check_target
static int warcry_check_target(int m) {
    return !(map[m].flags & (MF_SOUNDBLOCK | MF_TSOUNDBLOCK | MF_SHOUTBLOCK));
}

int main(void) {
    static unsigned char flag[GW * GW], out[GW * GW];
    int checks = 0, wrong = 0, seen = 0, lit = 0, loud = 0;

    map = calloc(sizeof(struct map), MAXMAP * MAXMAP);
    init_los();
    init_path();
    srand(1);
    for (int room = 0; room < 40; room++) {
        int walls = rand() % 35;
        for (int y = 0; y < GW; y++) {
            for (int x = 0; x < GW; x++) {
                int wall = !x || !y || x == GW - 1 || y == GW - 1 || rand() % 100 < walls;
                flag[x + y * GW] = wall ? 11 : 0;
                map[x + OFF + (y + OFF) * MAXMAP].flags = wall ? MF_SIGHTBLOCK | MF_SOUNDBLOCK : 0;
            }
        }
        for (int k = 0; k < 60; k++) {
            int x = 1 + rand() % (GW - 2), y = 1 + rand() % (GW - 2);
            sight(flag, x, y, out);
            reset_los_for_char(0);
            for (int ty = 1; ty < GW - 1; ty++) {
                for (int tx = 1; tx < GW - 1; tx++) {
                    int far = los_can_see(0, x + OFF, y + OFF, tx + OFF, ty + OFF, DISTMAX) != 0, mine = out[tx + ty * GW] != 0;
                    int near = los_can_see(0, x + OFF, y + OFF, tx + OFF, ty + OFF, 5) != 0; // lightning
                    int dx = abs(tx - x), dy = abs(ty - y);
                    wrong += far != mine;
                    wrong += near != (mine && dx <= 3 && dy <= 3); // fight.c STRIKE
                    checks += 2, seen += far, lit += near;
                    if (dx > 10 || dy > 10 || (!dx && !dy) || flag[x + y * GW] || rand() % 8) continue;
                    int hears = pathfinder(x + OFF, y + OFF, tx + OFF, ty + OFF, 0, warcry_check_target, 50) != -1;
                    wrong += hears != heard(flag, x + y * GW, tx + ty * GW);
                    checks++, loud += hears;
                }
            }
        }
    }
    printf("%d checks, %d wrong (%d tiles seen, %d in reach of lightning, %d warcries heard)\n", checks, wrong, seen, lit, loud);
    return wrong || !seen || !lit || !loud;
}
