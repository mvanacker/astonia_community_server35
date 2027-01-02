/*
 * Random dungeons (src/dungeongen.c, src/dungeonrule.c): thousands of layouts
 * against rules counted here once more in another way, who may open what, what
 * is paid, and the messages to the client read back.
 *
 * dungeon_test            the checks
 * dungeon_test 20000      as many seeds, and the table of refusals
 * dungeon_test show 5     draws the dungeon of seed 5; then the players, the shrine and the type: show 5 1 0 1
 * dungeon_test values     monsters for tools/builds/dungeonrate.py
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "dungeon.h"
#include "mission.h"
#include "lordattack.h"

static int failures, checks;

#define CHECK(ok, ...)                                 \
    do {                                               \
        checks++;                                      \
        if (!(ok)) {                                   \
            failures++;                                \
            printf("FAIL %s:%d ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                       \
            printf("\n");                              \
        }                                              \
    } while (0)

// the points of Astonia 3's rank for a level, (level - 5) / 5: a model player has about so many
static int points_at(int level) { return (level - 5) * (level - 5) / 25 * (level - 5) / 5; }

static void show(const struct dun_layout *l) {
    char pic[DUN_SIZE][DUN_SIZE + 1];
    int x, y, n, m;

    for (y = 0; y < DUN_SIZE; y++) {
        for (x = 0; x < DUN_SIZE; x++) pic[y][x] = l->tile[y][x] == DUN_WALL ? '#' : l->tile[y][x] == DUN_DOOR ? 'E'
                                                                                                               : '.';
        pic[y][x] = 0;
    }
    for (n = 0; n < l->decos; n++) pic[l->deco[n].y][l->deco[n].x] = "*,xT!"[l->deco[n].what];
    for (n = 0; n < l->packs; n++)
        for (m = 0; m < l->pack[n].cnt; m++) pic[l->pack[n].m[m].y][l->pack[n].m[m].x] = " spbc?FKWRLIGA"[l->pack[n].m[m].kind];
    for (n = 0; n < l->seals; n++) pic[l->seal_y[n]][l->seal_x[n]] = '+';
    for (n = 0; n < l->marks; n++) pic[l->mark[n].y][l->mark[n].x] = "  MOWoEBG"[l->mark[n].what];
    pic[l->start_y][l->start_x] = '@';
    for (y = 0; y < DUN_SIZE; y++) printf("%s\n", pic[y]);
    printf("seed %u, %d refused before it, %d rooms, %d monsters in %d groups\n\n", l->seed, l->tries, l->rooms, l->monsters, l->packs);
}

// walking with plain repeated sweeps instead of a queue
static void sweep(const struct dun_layout *l, int x, int y, int d[DUN_SIZE][DUN_SIZE]) {
    int n, again = 1;

    for (n = 0; n < DUN_SIZE * DUN_SIZE; n++) d[n / DUN_SIZE][n % DUN_SIZE] = 9999;
    d[y][x] = 0;
    while (again) {
        again = 0;
        for (y = 1; y < DUN_SIZE - 1; y++) {
            for (x = 1; x < DUN_SIZE - 1; x++) {
                int best = min(min(d[y - 1][x], d[y + 1][x]), min(d[y][x - 1], d[y][x + 1])) + 1;

                if (l->tile[y][x] != DUN_FLOOR || best >= d[y][x]) continue;
                for (n = 0; n < l->marks; n++)
                    if (l->mark[n].x == x && l->mark[n].y == y && l->mark[n].what != DUNM_BOSS) break;
                if (n < l->marks) continue;
                d[y][x] = best;
                again = 1;
            }
        }
    }
}

// Somebody two tiles wide gets from the entrance to every tile, shrines in
// the way or not, and somebody three tiles wide to every tile inside a room.
static void wide(const struct dun_layout *l) {
    unsigned char open[DUN_SIZE][DUN_SIZE], at[DUN_SIZE][DUN_SIZE] = {{0}};
    int x, y, n, again = 1, size, ok, k, beside;

    for (y = 0; y < DUN_SIZE; y++)
        for (x = 0; x < DUN_SIZE; x++) open[y][x] = l->tile[y][x] == DUN_FLOOR;
    if (dun_type[l->type].layout == DUNL_CAVES) { // no doors: the one of three tiles gets everywhere
        for (k = 0; k < 9; k++)
            if (l->start_x - k % 3 > 0 && l->start_y - k / 3 > 0 && open[l->start_y - k / 3][l->start_x - k % 3]) at[l->start_y - k / 3][l->start_x - k % 3] = 2;
        while (again) {
            again = 0;
            for (y = 1; y < DUN_SIZE - 3; y++)
                for (x = 1; x < DUN_SIZE - 3; x++) {
                    if (at[y][x] == 1) continue;
                    for (k = 0; k < 9 && open[y + k / 3][x + k % 3]; k++);
                    if (k < 9) at[y][x] = 0;
                    else if (at[y][x] || at[y - 1][x] == 1 || at[y + 1][x] == 1 || at[y][x - 1] == 1 || at[y][x + 1] == 1) at[y][x] = again = 1;
                }
        }
        for (y = 1; y < DUN_SIZE - 1; y++)
            for (x = 1; x < DUN_SIZE - 1; x++) {
                for (k = ok = 0; k < 9; k++) ok |= y >= k / 3 && x >= k % 3 && at[y - k / 3][x - k % 3] == 1;
                CHECK(ok || !open[y][x], "seed %u: less than 3 tiles wide on the way to %d,%d", l->seed, x, y);
            }
        memset(at, 0, sizeof(at));
        again = 1;
    }
    for (n = 0; n < l->rooms && dun_type[l->type].layout != DUNL_CAVES; n++) { // without what stands there
        for (y = l->room[n].y1; y <= l->room[n].y2; y++)
            for (x = l->room[n].x1; x <= l->room[n].x2; x++) {
                int x1, y1;

                if (!open[y][x]) continue;
                for (y1 = y - 2, ok = 0; y1 <= y; y1++)
                    for (x1 = x - 2; x1 <= x; x1++) {
                        if (x1 < l->room[n].x1 || y1 < l->room[n].y1 || x1 + 2 > l->room[n].x2 || y1 + 2 > l->room[n].y2) continue;
                        for (k = 0; k < 9 && open[y1 + k / 3][x1 + k % 3]; k++);
                        ok |= k == 9;
                    }
                CHECK(ok, "seed %u: less than 3 tiles wide at %d,%d", l->seed, x, y);
            }
    }
    for (n = 0; n < l->marks; n++)
        if (l->mark[n].what != DUNM_BOSS) open[l->mark[n].y][l->mark[n].x] = 0;
    for (y = 1; y < DUN_SIZE - 2; y++) // its upper left corner
        for (x = 1; x < DUN_SIZE - 2; x++)
            if (abs(x - l->start_x) <= 1 && abs(y - l->start_y) <= 1 && open[y][x] && open[y][x + 1] && open[y + 1][x] && open[y + 1][x + 1]) at[y][x] = 1;
    while (again) {
        again = 0;
        for (y = 1; y < DUN_SIZE - 2; y++)
            for (x = 1; x < DUN_SIZE - 2; x++) {
                if (at[y][x] || !open[y][x] || !open[y][x + 1] || !open[y + 1][x] || !open[y + 1][x + 1]) continue;
                if (at[y - 1][x] || at[y + 1][x] || at[y][x - 1] || at[y][x + 1]) at[y][x] = again = 1;
            }
    }
    for (y = 1, size = 0; y < DUN_SIZE - 1; y++)
        for (x = 1; x < DUN_SIZE - 1; x++) {
            if (!open[y][x]) continue;
            size++;
            for (n = beside = 0; n < l->marks; n++) beside |= l->mark[n].what != DUNM_BOSS && abs(l->mark[n].x - x) <= 1 && abs(l->mark[n].y - y) <= 1;
            CHECK(beside || at[y][x] || at[y - 1][x] || at[y][x - 1] || at[y - 1][x - 1], "seed %u: a bottleneck before %d,%d", l->seed, x, y);
        }
    for (n = 0; n < l->marks; n++) { // and to what one wants to touch
        if (l->mark[n].what == DUNM_BOSS || l->mark[n].what == DUNM_EXIT) continue;
        for (k = ok = 0; k < 16; k++) {
            y = l->mark[n].y + k / 4 - 2;
            x = l->mark[n].x + k % 4 - 2;
            ok |= x >= 0 && y >= 0 && at[y][x];
        }
        CHECK(ok, "seed %u: no way to mark %d", l->seed, l->mark[n].what);
    }
}

static void good(const struct dun_layout *l, int extra) {
    static struct dun_layout b;
    int d[DUN_SIZE][DUN_SIZE], n, m, x, y, seen[9] = {0}, floor = 0;

    CHECK(l->tile[l->start_y][l->start_x] == DUN_FLOOR, "seed %u starts in a wall", l->seed);
    sweep(l, l->start_x, l->start_y, d);
    for (n = 0; n < l->marks; n++) {
        x = l->mark[n].x;
        y = l->mark[n].y;
        seen[l->mark[n].what]++;
        if (l->mark[n].what == DUNM_EXIT) {
            CHECK(abs(x - l->start_x) + abs(y - l->start_y) == 1, "seed %u: the exit is not beside the start", l->seed);
            continue;
        }
        CHECK(min(min(d[y - 1][x], d[y + 1][x]), min(d[y][x - 1], d[y][x + 1])) < 9999, "seed %u: mark %d out of reach", l->seed, l->mark[n].what);
        if (l->mark[n].what == DUNM_BOSS) CHECK(d[y][x] >= DUNG_BOSS_WAY, "seed %u: boss at %d steps", l->seed, d[y][x]);
    }
    CHECK(seen[DUNM_EXIT] == 1 && seen[DUNM_BOSS] == 1, "seed %u: marks missing", l->seed);
    for (n = DUNM_MILITARY; n <= DUNM_OLD; n++) CHECK(seen[n] == ((extra & 15) == n), "seed %u: %d shrines %d, asked for %d", l->seed, seen[n], n, extra & 15);
    CHECK(seen[DUNM_GATE] == !!(extra & DUNX_GATE), "seed %u: gate", l->seed);

    // with the boss's door closed he is the only thing out of reach, and nobody sees round a corner of it: no other opening
    b = *l;
    for (n = 0; n < l->seals; n++) b.tile[l->seal_y[n]][l->seal_x[n]] = DUN_DOOR;
    sweep(&b, l->start_x, l->start_y, d);
    for (n = 0; !l->room[n].boss; n++);
    for (y = 0; y < DUN_SIZE; y++)
        for (x = 0; x < DUN_SIZE; x++) {
            int in = l->zone[y][x] == n + 1 && l->tile[y][x] == DUN_FLOOR;

            if (in) CHECK(d[y][x] == 9999, "seed %u: the boss's room is open at %d,%d", l->seed, x, y);
            if (!in && l->tile[y][x] == DUN_FLOOR && b.tile[y][x] == DUN_FLOOR && d[y][x] == 9999) {
                for (m = 0; m < l->marks && (l->mark[m].x != x || l->mark[m].y != y); m++);
                CHECK(m < l->marks, "seed %u: %d,%d is behind the boss's door", l->seed, x, y);
            }
        }
    for (n = 0; n < l->decos; n++) {
        CHECK(b.tile[l->deco[n].y][l->deco[n].x] == (l->deco[n].what >= DUND_BLOCK ? DUN_WALL : DUN_FLOOR), "seed %u: a candle in the boss's door", l->seed);
        CHECK(l->deco[n].what == DUND_LIGHT || l->deco[n].what > DUND_BLOCK || (l->deco[n].nr < DUN_THINGS && (l->deco[n].what == DUND_BLOCK ? dun_type[l->type].block : dun_type[l->type].litter)[l->deco[n].nr]), "seed %u: a thing without a sprite", l->seed);
    }
    for (n = 0; n < l->decos * l->marks; n++) CHECK(l->deco[n / l->marks].x != l->mark[n % l->marks].x || l->deco[n / l->marks].y != l->mark[n % l->marks].y, "seed %u: a candle where a shrine or the gate is to stand", l->seed);
    sweep(l, l->start_x, l->start_y, d);
    for (n = 0; n < l->packs; n++) {
        CHECK(l->pack[n].cnt > 0, "seed %u: empty group", l->seed);
        for (m = 0; m < l->pack[n].cnt; m++) {
            int way = d[l->pack[n].m[m].y][l->pack[n].m[m].x];

            CHECK(way >= DUNG_START_STEPS && way < 9999, "seed %u: monster at %d steps", l->seed, way);
            CHECK(l->pack[n].m[m].kind > DUNK_NONE && l->pack[n].m[m].kind != DUNK_BOSS && l->pack[n].m[m].kind < DUNK_KINDS, "seed %u: kind", l->seed);
        }
    }
    for (y = 0; y < DUN_SIZE; y++)
        for (x = 0; x < DUN_SIZE; x++) floor += l->tile[y][x] == DUN_FLOOR;
    CHECK(floor > (dun_type[l->type].layout == DUNL_CAVES ? 420 : 450), "seed %u: %d tiles of floor", l->seed, floor);
    wide(l);
}

static void layouts(int seeds, int table) {
    static struct dun_layout l, again;
    int n, k, type, extra, size;

    for (type = 0; type < dun_types; type++) {
        int refused[DUNC_CNT] = {0}, made = 0, tries = 0, most = 0, rooms = 0, monsters = 0, singles = 0, total, floor = 0;

        for (n = 1; n <= seeds; n++) {
            extra = (n % 5 ? DUNM_MILITARY + n % 5 - 1 : 0) | (n % 7 ? 0 : DUNX_GATE); // each kind, and none
            size = n % 3 ? 1 : 1 + n / 3 % PARTY_MAX;
            if (!dun_generate(&l, type, n, size, extra, refused)) {
                CHECK(0, "seed %d: nothing good in %d tries", n, DUN_TRIES);
                continue;
            }
            made++;
            tries += l.tries;
            most = max(most, l.tries);
            rooms += l.rooms;
            monsters += size == 1 ? l.monsters : 0;
            singles += size == 1;
            for (k = 0; k < DUN_SIZE * DUN_SIZE; k++) floor += l.tile[k / DUN_SIZE][k % DUN_SIZE] == DUN_FLOOR;
            good(&l, extra);
            if (n % 50 == 0) {
                dun_generate(&again, type, n, size, extra, NULL);
                CHECK(!memcmp(&l, &again, sizeof(l)), "seed %d gives two dungeons", n);
            }
        }
        total = made + tries;
        if (!table || !made) continue;
        printf("%s: %d good of %d made, %.1f%% refused, at most %d in a row; %.1f rooms, %d tiles, %.1f monsters for one player\n", dun_type[type].name, made, total, tries * 100.0 / total, most, (double)rooms / made, floor / made, (double)monsters / singles);
        for (k = 1; k < DUNC_CNT; k++) printf("%5.1f%%  %s\n", refused[k] * 100.0 / total, dun_check_name[k]);
    }
}

// A checker that says yes to everything would pass the above: break good ones.
static void broken(void) {
    static struct dun_layout l, b;
    int n, x, y, k, at, second = 0;

    for (n = 1; n <= 40; n++) {
        dun_generate(&l, 0, n, 1, DUNM_ORB, NULL);
        CHECK(!dun_check(&l), "good one refused");

        b = l; // the door of the boss's room closed
        for (k = 0; !b.room[k].boss; k++);
        for (x = b.room[k].x1 - 1; x <= b.room[k].x2 + 1; x++) b.tile[b.room[k].y1 - 1][x] = b.tile[b.room[k].y2 + 1][x] = DUN_WALL;
        for (y = b.room[k].y1; y <= b.room[k].y2; y++) b.tile[y][b.room[k].x1 - 1] = b.tile[y][b.room[k].x2 + 1] = DUN_WALL;
        CHECK(dun_check(&b) == DUNC_CLOSED, "closed boss room: %d", dun_check(&b));

        b = l;
        b.mark[1].x = b.start_x;
        b.mark[1].y = b.start_y;
        CHECK(dun_check(&b) != DUNC_GOOD, "boss at the entrance");

        b = l;
        b.mark[b.marks].x = b.mark[2].x + (b.tile[b.mark[2].y][b.mark[2].x + 1] == DUN_FLOOR ? 1 : -1);
        b.mark[b.marks].y = b.mark[2].y;
        b.mark[b.marks++].what = DUNM_MILITARY;
        CHECK(dun_check(&b) != DUNC_GOOD, "two shrines");

        b = l; // a second way to the boss
        for (k = 0; !b.room[k].boss; k++);
        for (y = b.room[k].y1, x = 0; y <= b.room[k].y2 && !x; y++) {
            if (b.room[k].x1 > 1 && b.tile[y][b.room[k].x1 - 2] == DUN_FLOOR && b.tile[y][b.room[k].x1] == DUN_FLOOR && b.tile[y][b.room[k].x1 - 1] == DUN_WALL) b.tile[y][x = b.room[k].x1 - 1] = DUN_FLOOR;
            else if (b.room[k].x2 < DUN_SIZE - 2 && b.tile[y][b.room[k].x2 + 2] == DUN_FLOOR && b.tile[y][b.room[k].x2] == DUN_FLOOR && b.tile[y][b.room[k].x2 + 1] == DUN_WALL) b.tile[y][x = b.room[k].x2 + 1] = DUN_FLOOR;
        }
        if (x) CHECK(dun_check(&b) != DUNC_GOOD, "two doors to the boss");
        second += x != 0;

        b = l;
        b.pack[0].m[0].x = b.start_x;
        b.pack[0].m[0].y = b.start_y;
        CHECK(dun_check(&b) == DUNC_START, "monster at the entrance: %d", dun_check(&b));

        b = l;
        b.packs /= 2;
        for (k = b.monsters = 0; k < b.packs; k++) b.monsters += b.pack[k].cnt;
        CHECK(dun_check(&b) != DUNC_GOOD, "half of the monsters gone");

        b = l; // one tile of a door walled up
        for (k = 0; k < DUN_SIZE * DUN_SIZE; k++) {
            x = k % DUN_SIZE;
            y = k / DUN_SIZE;
            for (at = 0; at < b.rooms && (x < b.room[at].x1 || x > b.room[at].x2 || y < b.room[at].y1 || y > b.room[at].y2); at++);
            if (b.tile[y][x] == DUN_FLOOR && at == b.rooms && !(x == b.seal_x[0] && y == b.seal_y[0])) break;
        }
        b.tile[y][x] = DUN_WALL;
        if (b.tile[y][x + 1] != DUN_FLOOR || b.tile[y][x + 2] != DUN_FLOOR) CHECK(dun_check(&b) != DUNC_GOOD || b.tile[y + 1][x] == DUN_FLOOR, "a door of one tile");

        b = l; // a stone two tiles from a wall
        b.tile[b.room[0].y1 + 2][b.room[0].x1 + 2] = DUN_WALL;
        if (l.tile[b.room[0].y1 + 2][b.room[0].x1 + 2] == DUN_FLOOR) CHECK(dun_check(&b) != DUNC_GOOD, "a way of two tiles");

        b = l;
        b.tile[10][0] = DUN_FLOOR;
        CHECK(dun_check(&b) == DUNC_CLOSED, "open to the next dungeon");
    }
    CHECK(second > 20, "%d tries with a second door", second);
}

// And the same for caves, which have no doors to look at.
static void broken_caves(void) {
    static struct dun_layout l, b;
    int n, x, y, k, blocks = 0;

    for (n = 1; n <= 40; n++) {
        dun_generate(&l, 1, n, 1, DUNM_ORB, NULL);
        CHECK(!dun_check(&l), "good one refused");

        b = l;
        for (k = 0; k < b.seals; k++) b.tile[b.seal_y[k]][b.seal_x[k]] = DUN_WALL;
        CHECK(dun_check(&b) == DUNC_CLOSED, "closed cave: %d", dun_check(&b));

        b = l; // the seal one tile narrower than the way
        b.seals--;
        CHECK(dun_check(&b) == DUNC_BOSS, "one can walk past the seal: %d", dun_check(&b));

        b = l; // the boss's cave opened somewhere else
        for (k = 0; k < DUN_SIZE * DUN_SIZE; k++) {
            x = k % DUN_SIZE;
            y = k / DUN_SIZE;
            if (x > 2 && y > 0 && y < DUN_SIZE - 1 && b.zone[y][x] == 1 && b.zone[y][x - 1] == 0 && b.tile[y][x - 1] == DUN_WALL) {
                b.zone[y][x - 1] = 2;
                b.tile[y][x - 1] = DUN_FLOOR;
                break;
            }
        }
        if (k < DUN_SIZE * DUN_SIZE) CHECK(dun_check(&b) != DUNC_GOOD, "the boss's cave has a second way out");

        b = l; // a stone in every second way: two tiles are left at most
        for (k = 0; k < DUN_SIZE * DUN_SIZE; k++) {
            x = k % DUN_SIZE;
            y = k / DUN_SIZE;
            if (x < 2 || x > DUN_SIZE - 3 || b.zone[y][x] < 2 || b.tile[y][x] != DUN_FLOOR || b.tile[y][x - 1] != DUN_FLOOR || b.tile[y][x + 1] != DUN_FLOOR || b.tile[y][x - 2] != DUN_WALL || b.tile[y][x + 2] != DUN_WALL) continue;
            b.tile[y][x] = DUN_WALL;
            CHECK(dun_check(&b) != DUNC_GOOD, "seed %u: a way of one tile at %d,%d", l.seed, x, y);
            blocks++;
            break;
        }

        b = l;
        b.pack[0].m[0].x = b.start_x;
        b.pack[0].m[0].y = b.start_y;
        CHECK(dun_check(&b) == DUNC_START, "monster at the entrance: %d", dun_check(&b));
    }
    CHECK(blocks > 20, "%d ways blocked", blocks);
}

static void levels(void) {
    struct dungeon_ppd p = {{0}};
    int n, k;

    CHECK(dun_may_open(10, 0) && !dun_may_open(11, 0) && !dun_may_open(9, 50), "a new character opens 10 only");
    CHECK(dun_may_open(37, 37) && dun_may_open(12, 37) && !dun_may_open(38, 37), "up to the level reached");
    CHECK(dun_may_open(99, 99) && dun_may_open(100, 100) && !dun_may_open(101, 100), "on after 99: who had reached the end goes on at 100");
    CHECK(dun_may_open(DUN_TOP, 255) && !dun_may_open(DUN_TOP + 1, 255), "the top");
    CHECK(dun_unlock(10, 0) == 11, "the first boss");
    CHECK(dun_unlock(37, 37) == 38 && dun_unlock(38, 37) == 39, "one above with a group");
    CHECK(dun_unlock(39, 37) == 37 && dun_unlock(20, 37) == 37, "two above, or below, change nothing");
    CHECK(dun_unlock(99, 99) == 100 && dun_unlock(99, 100) == 100 && dun_unlock(100, 100) == 101 && dun_unlock(150, 150) == 151, "on and on");
    CHECK(dun_unlock(DUN_TOP, DUN_TOP) == DUN_TOP && dun_unlock(DUN_TOP - 1, DUN_TOP - 1) == DUN_TOP, "a byte holds it");

    dun_sync(&p, 30); // an old character who has used the shrines of continuity up to 29
    CHECK(dun_is_paid(&p, 10) && dun_is_paid(&p, 29) && !dun_is_paid(&p, 30), "what the old shrines paid");
    dun_sync(&p, dun_unlock(31, 30)); // would be wrong, the new dungeons set seen themselves
    memset(&p, 0, sizeof(p));
    dun_sync(&p, 30);
    dun_set_paid(&p, 31); // a group's boss one above: 30 stays open
    p.seen = dun_unlock(31, 30);
    dun_sync(&p, 32);
    CHECK(!dun_is_paid(&p, 30) && dun_is_paid(&p, 31), "the level that was skipped can still be paid");
    dun_sync(&p, 35); // switched back to the old dungeons and on for three levels
    CHECK(!dun_is_paid(&p, 30) && dun_is_paid(&p, 32) && dun_is_paid(&p, 34) && !dun_is_paid(&p, 35), "levels of the old dungeons in between");
    for (n = DUN_LOWEST; n <= DUN_TOP; n++) {
        memset(&p, 0, sizeof(p));
        dun_set_paid(&p, n);
        for (k = DUN_LOWEST; k <= DUN_TOP; k++) CHECK(dun_is_paid(&p, k) == (k == n), "bit %d for %d", n, k);
    }
    memset(&p, 0, sizeof(p)); // one saved before the levels went on: the first 24 bytes, and continuity 100
    for (n = DUN_LOWEST; n <= 99; n++) dun_set_paid(&p, n);
    p.seen = 100;
    dun_sync(&p, 100);
    CHECK(dun_is_paid(&p, 99) && !dun_is_paid(&p, 100) && !dun_is_paid(&p, 128), "what comes after 99 can still be had");
}

static void pay(void) {
    unsigned int used[8] = {0};
    const struct dun_old *o;
    int n, k, cnt[DUNM_GATE + 1] = {0};
    double points = 0, strength = 0;

    CHECK(dun_need(70) == 42 && dun_need(1) == 1 && dun_need(0) == 1, "the boss's door");
    for (n = 1; n <= 300; n++) CHECK(dun_percent(dun_need(n) + 1, n + 1) == 100 && dun_percent(dun_need(n), n + 1) < 100, "who was there from the first of %d to the boss", n);
    for (n = 1000; n < 60000; n += 777) { // the boss and the three elites of an ordinary run: all of it
        int all = dun_boss_exp(n, 100);

        for (k = 1; k <= 3; k++) all += dun_elite_exp(n, k);
        CHECK(all <= n && all > n - 5 && dun_elite_exp(n, 1) == n / 6 && dun_elite_exp(n, 4) == n / 18 && dun_elite_exp(n, 6) == n / 18, "%d of %d", all, n);
    }
    CHECK(DUN_ORB_RUNS == 200 && DUN_ORB_RUNS * dun_elite_rare(3) == 600 && DUN_ORB_RUNS * dun_elite_rare(4) == 1800, "orbs of one skill");
    CHECK(dun_percent(0, 70) == 0 && dun_percent(1, 70) == 2, "share slain");
    for (n = 1; n <= 70; n++) CHECK(dun_percent(n, 70) >= dun_percent(n - 1, 70), "more slain, less pay");
    for (n = DUN_LOWEST; n <= DUN_TOP; n++) {
        int have = points_at(n), run = dun_run_exp(n, n, have, 1);

        CHECK(dun_first_exp(n, n, have) >= dun_level_value(n) / DUN_FIRST_LEVEL && dun_first_exp(n, n, have) >= 2 * run - 2, "the first time pays too little at %d", n);
        CHECK(dun_first_exp(n, n, have) > run * 3 / 2 && dun_first_exp(n, n, have) < 20000000, "the first time at %d: %d", n, dun_first_exp(n, n, have));
        for (k = 1; k <= PARTY_MAX; k++) { // with more monsters, and the exp of each shared
            int monsters = 70 * dun_size_count[k] / 100, own = dun_kill_part(n, n, monsters * DUN_USUAL / 100, k);

            int all = dun_run_exp(n, n, have, k);

            CHECK(dun_pot(n, n, have, monsters, k) + own >= all - 100, "a run pays less than its time in pents at %d, group of %d", n, k);
            CHECK(dun_pot(n, n, have, monsters, k) + own <= all * 130LL / 100, "a run pays too much at %d, group of %d", n, k);
            // the governor pays this rank for 110 demons an hour and more, and a party for more than somebody alone
            CHECK(all >= (long long)mission_exp_for(min(n, MISSION_MAX_LEVEL), have) * 110 / 100 * DUN_RUN_TIME / 3600, "level %d, %d of them: %d, less than missions at his rank", n, k, all);
            CHECK(k == 1 || (all > dun_run_exp(n, n, have, k - 1) && dun_military(n, n, k) > dun_military(n, n, k - 1)), "level %d: %d of them get no more than %d", n, k, k - 1);
        }
        CHECK(dun_run_exp(n, 20, 27, 1) <= dun_run_exp(25, 20, 27, 1), "a dungeon far above his level pays more");
        CHECK(n <= 100 || (run > dun_run_exp(n - 1, n - 1, points_at(n - 1), 1) && dun_first_exp(n, n, have) > dun_first_exp(n - 1, n - 1, points_at(n - 1))), "less at %d than a level before", n);
        CHECK(run < dun_run_exp(n, n, points_at(n + 5), 1), "a higher rank pays no more at %d", n);
        CHECK(dun_military(n, n, 1) > 0 && dun_orb_strength(n, n) > 0, "nothing at %d", n);
        CHECK(dun_military(n, n + 5, 1) == dun_military(n, n, 1) && (n + 15 > MISSION_MAX_LEVEL || dun_military(n, n + 15, 1) * 2 <= dun_military(n, n, 1) + 2), "level %d, points far below oneself", n);
        CHECK(n + 25 <= MISSION_MAX_LEVEL || dun_worth(n, n + 25) == dun_worth(n, MISSION_MAX_LEVEL), "level %d, above the governor's strongest demons", n);
        CHECK(n + 25 > MISSION_MAX_LEVEL || (!dun_military(n, n + 25, 1) && !dun_orb_strength(n, n + 25) && !dun_worth(n, n + 25) && dun_worth(n, 1) == 100), "level %d, 25 below oneself", n);
    }
    // no end of ranks makes the exp of an hour too large for an int
    CHECK(dun_rate(250, 2147483647, 100, 6) == DUN_EXP_MOST && dun_run_exp(250, 250, 2147483647, 6) > 0 && dun_first_exp(250, 250, 2147483647) > 0 && dun_pot(250, 250, 2147483647, 70, 6) > 0, "the highest rank there is");

    // one shrine or none: over many dungeons everybody has the points and the strength of his time
    for (n = 0; n < 100000; n++) {
        k = dun_shrine(50, 100, 1, n);
        cnt[k]++;
        points += k == DUNM_MILITARY ? dun_shrine_military(50, 50, 1) : 0;
        strength += k == DUNM_ORB ? dun_shrine_orb(50, 50) : 0;
        CHECK(k == 0 || (k >= DUNM_MILITARY && k <= DUNM_OLD), "shrine %d", k);
    }
    CHECK(abs((int)(points / 100000) - dun_military(50, 50, 1)) <= 3 && abs((int)(strength / 100000) - dun_orb_strength(50, 50)) <= 1, "on average %.1f hundredths of a point and %.1f strength, not %d and %d", points / 100000, strength / 100000, dun_military(50, 50, 1), dun_orb_strength(50, 50));
    CHECK(cnt[DUNM_WELD] == DUN_SHRINE_WELD * 100 && cnt[DUNM_OLD] == DUN_SHRINE_OLD * 100 && cnt[0] > 10000, "welding in %d of 100,000, none in %d", cnt[DUNM_WELD], cnt[0]);
    for (n = k = 0; n < 100000; n++) {
        int a = dun_shrine(50, 100, 1, n), b = dun_shrine(50, 50, 0, n), c = dun_shrine(DUN_WELD_DEPTH - 1, 100, 1, n);

        k += b == DUNM_WELD;
        CHECK(b != DUNM_OLD && (a == b || (!b && (a == DUNM_OLD || a == DUNM_WELD))), "no old one left: the other chances stay");
        CHECK(a == c || (a == DUNM_WELD && !c), "no welding in low dungeons");
    }
    CHECK(k == DUN_SHRINE_WELD * 50, "welding far below oneself");

    // who has a high rank can't race through easy dungeons for the exp of his missions
    CHECK(dun_run_exp(20, 90, points_at(90), 1) * 5 < dun_run_exp(20, 20, points_at(20), 1) * 4, "an easy dungeon pays by rank");
    CHECK(dun_run_exp(113, 200, points_at(200), 1) > dun_run_exp(200, 200, points_at(200), 1) * 0.95, "who is above all demons of the governor");
    CHECK(dun_run_exp(80, 90, points_at(90), 1) * 4 < dun_run_exp(90, 90, points_at(90), 1) * 4 && dun_run_exp(80, 90, points_at(90), 1) * 4 > dun_run_exp(90, 90, points_at(90), 1) * 2, "ten levels below");

    CHECK(!dun_old_pick(9, used, 5), "no old shrine below 10");
    for (n = 0; (o = dun_old_pick(200, used, n * 7)); n++) used[o->nr / 32] |= 1u << (o->nr & 31);
    CHECK(n == dun_olds && n == 43, "%d old shrines", n);
}

static void clocks(void) {
    struct dun_clock c = {1000, 24, 0, 0};

    CHECK(!dun_closes_at(&c), "somebody inside and not done: never");
    c.empty_since = 1000;
    CHECK(dun_closes_at(&c) == 1000 + 600 * 24, "nobody inside");
    c.done_since = 2000;
    CHECK(dun_closes_at(&c) == 2000 + 60 * 24, "done and empty: the earlier");
    c.empty_since = 0;
    CHECK(dun_closes_at(&c) == 2000 + 60 * 24, "done");
}

static void monsters(void) {
    short a[V_MAX], b[V_MAX];
    int level, kind, n;

    for (kind = DUNK_SWARM; kind < DUNK_KINDS; kind++) {
        memset(a, 0, sizeof(a));
        for (level = DUN_LOWEST; level <= DUN_TOP; level++) {
            memset(b, 0, sizeof(b));
            dun_monster_values(kind, level, 1, b);
            for (n = 0; n < V_MAX; n++) CHECK(b[n] >= a[n] && b[n] < 5000, "kind %d level %d value %d: %d after %d", kind, level, n, b[n], a[n]);
            if (level > 102 && level % 4 == 0 && dun_kind[kind].attack) CHECK(b[V_ATTACK] > a[V_ATTACK], "no stronger at %d", level);
            memcpy(a, b, sizeof(a));
        }
    }
    dun_monster_values(DUNK_PLAIN, 102, 1, a);
    dun_monster_values(DUNK_PLAIN, 118, 1, b);
    CHECK(a[V_ATTACK] == 99 && b[V_ATTACK] == 165, "up to 102 as before, then faster: %d, %d", a[V_ATTACK], b[V_ATTACK]);
    dun_monster_values(DUNK_PLAIN, 50, 1, a);
    dun_monster_values(DUNK_PLAIN, 50, 6, b);
    CHECK(b[V_HP] > a[V_HP] * 5 / 2 && b[V_ATTACK] == a[V_ATTACK], "a group of six meets tougher ones, not stronger ones");
}

static void messages(void) {
    static struct dun_layout l;
    static unsigned char b[4096];
    unsigned long long known[DUN_SIZE] = {0};
    unsigned char got[DUN_SIZE][DUN_SIZE];
    struct dun_mark_state m[2] = {{0, 3, 4, DUNM_EXIT, 1, "Exit"}, {7, 30, 31, DUNM_WELD, 2, "Shrine of Welding"}};
    int len, n, k, x, y, at, round, most = 0;

    dun_generate(&l, 0, 77, 1, 0, NULL);
    CHECK(!dun_msg_tiles(b, &l, known), "nothing explored, nothing sent");
    for (round = 0; round < 300; round++) {
        int part = round < 2 ? 100 : 1 + rand() % 99;

        for (y = 0; y < DUN_SIZE; y++)
            for (x = 0, known[y] = 0; x < DUN_SIZE; x++)
                if (rand() % 100 < part) known[y] |= 1ull << x;
        len = dun_msg_tiles(b, &l, known);
        most = max(most, len);
        memset(got, 0, sizeof(got));
        CHECK(b[0] == 2, "kind");
        for (n = 0, at = 2; n < b[1]; n++) {
            y = b[at];
            x = b[at + 1];
            k = b[at + 2];
            at += 3;
            CHECK(x + k <= DUN_SIZE && y < DUN_SIZE, "run outside");
            for (; k > 0; k--, x++) got[y][x] = b[at + (b[at - 1] - k) / 4] >> ((b[at - 1] - k) % 4 * 2) & 3;
            at += (b[at - 1] + 3) / 4;
        }
        CHECK(at == len, "length %d, read %d", len, at);
        for (y = 0; y < DUN_SIZE; y++)
            for (x = 0; x < DUN_SIZE; x++)
                CHECK(got[y][x] == (known[y] >> x & 1 ? (l.tile[y][x] == DUN_FLOOR ? 1 : l.tile[y][x] == DUN_WALL ? 2
                                                                                                                  : 3)
                                                      : 0),
                      "tile %d,%d", x, y);
    }
    CHECK(most <= DUNMSG_MAX, "%d bytes", most);

    len = dun_msg_start(b, 0x01020304, 1, 35, 206, 104, 3, 0);
    CHECK(len == 16 + 5 + 1 && b[21] == DUNMSG_VERSION && b[0] == 1 && b[1] == 4 && b[4] == 1 && b[5] == 1 && b[6] == 35 && b[7] == 206 && b[9] == 104 && b[11] == 34 && b[12] == 34 && b[13] == 3 && b[14] == DUN_SEAL && b[15] == 5 && !memcmp(b + 16, "Crypt", 5), "start, %d bytes", len);
    len = dun_msg_marks(b, m, 2);
    CHECK(b[1] == 2 && b[2] == 0 && b[5] == DUNM_EXIT && b[7] == 4 && !memcmp(b + 8, "Exit", 4) && b[12] == 7 && b[15] == DUNM_WELD && b[16] == 2 && b[17] == 17 && len == 35, "marks, %d bytes", len);
    len = dun_msg_state(b, 1, 300, 420, 79, -1, 1, 1);
    CHECK(len == DUNMSG_STATE && b[2] == (300 & 255) && b[3] == 1 && b[6] == 79 && b[7] == 255 && b[8] == 255 && b[9] == 1 && b[10] == 255 && b[11] == 2, "state, %d bytes", len);
    for (n = 0, k = -1; n <= 42; n++) { // the bar of 70 monsters and the boss: full with the 42nd, never before, and every one moves it
        dun_msg_state(b, 0, n, 71, 0, -1, 0, n == 42);
        CHECK(b[10] > k && (b[10] == 255) == (n == 42) && b[11] == (n == 42), "bar at %d: %d after %d", n, b[10], k);
        k = b[10];
    }
    CHECK(dun_msg_end(b, 1) == 2 && b[0] == 5 && b[1] == 1, "end");
}

static void values(void) {
    short v[V_MAX];
    int level, kind, n;

    for (kind = DUNK_SWARM; kind < DUNK_KINDS; kind++) {
        for (level = DUN_LOWEST; level <= DUN_TOP; level++) {
            memset(v, 0, sizeof(v));
            dun_monster_values(kind, level, 1, v);
            printf("%d %d %d %d %d", kind, level, dun_kind[kind].armor, dun_kind[kind].weapon, dun_kind[kind].speed);
            for (n = 0; n < V_MAX; n++)
                if (v[n]) printf(" %d=%d", n, v[n]);
            printf("\n");
        }
    }
    for (level = DUN_LOWEST; level <= DUN_TOP; level++) printf("pay %d %d %d %d %d %d %d %d\n", level, dun_run_exp(level, level, points_at(level), 1), dun_first_exp(level, level, points_at(level)), dun_military(level, level, 1), dun_first_military(level, level), dun_orb_strength(level, level), dun_shrine_military(level, level, 1), dun_shrine_orb(level, level));
}

int main(int argc, char **argv) {
    static struct dun_layout l;

    if (argc > 1 && !strcmp(argv[1], "values")) {
        values();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "show")) {
        dun_generate(&l, argc > 5 ? atoi(argv[5]) : 0, argc > 2 ? atoi(argv[2]) : 1, argc > 3 ? atoi(argv[3]) : 1, argc > 4 ? atoi(argv[4]) : 0, NULL);
        show(&l);
        return 0;
    }
    layouts(argc > 1 ? atoi(argv[1]) : 3000, 1);
    broken();
    broken_caves();
    levels();
    pay();
    clocks();
    monsters();
    messages();
    printf("random dungeons: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
