/*
 * Random dungeons (src/dungeongen.c, src/dungeonrule.c): thousands of layouts
 * against rules counted here once more in another way, who may open what, what
 * is paid, and the messages to the client read back.
 *
 * dungeon_test            the checks
 * dungeon_test 20000      as many seeds, and the table of refusals
 * dungeon_test show 5     draws the dungeon of seed 5
 * dungeon_test values     monsters for tools/builds/dungeonrate.py
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "dungeon.h"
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

static void show(const struct dun_layout *l) {
    char pic[DUN_SIZE][DUN_SIZE + 1];
    int x, y, n, m;

    for (y = 0; y < DUN_SIZE; y++) {
        for (x = 0; x < DUN_SIZE; x++) pic[y][x] = l->tile[y][x] == DUN_WALL ? '#' : l->tile[y][x] == DUN_DOOR ? 'E'
                                                                                                               : '.';
        pic[y][x] = 0;
    }
    for (n = 0; n < l->decos; n++) pic[l->deco[n].y][l->deco[n].x] = l->deco[n].what == DUND_CANDLE ? '*' : ',';
    for (n = 0; n < l->packs; n++)
        for (m = 0; m < l->pack[n].cnt; m++) pic[l->pack[n].m[m].y][l->pack[n].m[m].x] = " spbc"[l->pack[n].m[m].kind];
    for (n = 0; n < l->marks; n++) pic[l->mark[n].y][l->mark[n].x] = " XMOWoEBG"[l->mark[n].what];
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

static void good(const struct dun_layout *l, int extra) {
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
    CHECK(seen[DUNM_EXP] == 1 && seen[DUNM_MILITARY] == 1 && seen[DUNM_ORB] == 1 && seen[DUNM_EXIT] == 1 && seen[DUNM_BOSS] == 1, "seed %u: marks missing", l->seed);
    CHECK(seen[DUNM_WELD] == !!(extra & DUNX_WELD) && seen[DUNM_OLD] == !!(extra & DUNX_OLD) && seen[DUNM_GATE] == !!(extra & DUNX_GATE), "seed %u: wrong rare marks", l->seed);
    for (n = 0; n < l->packs; n++) {
        CHECK(l->pack[n].cnt > 0, "seed %u: empty group", l->seed);
        for (m = 0; m < l->pack[n].cnt; m++) {
            int way = d[l->pack[n].m[m].y][l->pack[n].m[m].x];

            CHECK(way >= DUNG_START_STEPS && way < 9999, "seed %u: monster at %d steps", l->seed, way);
            CHECK(l->pack[n].m[m].kind > DUNK_NONE && l->pack[n].m[m].kind < DUNK_BOSS, "seed %u: kind", l->seed);
        }
    }
    for (y = 0; y < DUN_SIZE; y++)
        for (x = 0; x < DUN_SIZE; x++) floor += l->tile[y][x] == DUN_FLOOR;
    CHECK(floor > 450, "seed %u: %d tiles of floor", l->seed, floor);
}

static void layouts(int seeds, int table) {
    static struct dun_layout l, again;
    int refused[DUNC_CNT] = {0}, n, k, type, extra, size, made = 0, tries = 0, most = 0, rooms = 0, monsters = 0, singles = 0, total;

    for (type = 0; type < dun_types; type++) {
        for (n = 1; n <= seeds; n++) {
            extra = n % 5 == 0 ? DUNX_WELD | DUNX_OLD : n % 5 == 1 ? DUNX_GATE
                : n % 5 == 2                                       ? DUNX_OLD
                                                                   : 0;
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
            good(&l, extra);
            if (n % 50 == 0) {
                dun_generate(&again, type, n, size, extra, NULL);
                CHECK(!memcmp(&l, &again, sizeof(l)), "seed %d gives two dungeons", n);
            }
        }
    }
    total = made + tries;
    if (!table) return;
    printf("%d good of %d made, %.1f%% refused, at most %d in a row; %.1f rooms, %.1f monsters for one player\n", made, total, tries * 100.0 / total, most, (double)rooms / made, (double)monsters / singles);
    for (k = 1; k < DUNC_CNT; k++) printf("%5.1f%%  %s\n", refused[k] * 100.0 / total, dun_check_name[k]);
}

// A checker that says yes to everything would pass the above: break good ones.
static void broken(void) {
    static struct dun_layout l, b;
    int n, x, y, k;

    for (n = 1; n <= 40; n++) {
        dun_generate(&l, 0, n, 1, 0, NULL);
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
        b.mark[3].x = b.mark[2].x + (b.tile[b.mark[2].y][b.mark[2].x + 1] == DUN_FLOOR ? 1 : -1);
        b.mark[3].y = b.mark[2].y;
        CHECK(dun_check(&b) != DUNC_GOOD, "two shrines beside each other");

        b = l;
        b.pack[0].m[0].x = b.start_x;
        b.pack[0].m[0].y = b.start_y;
        CHECK(dun_check(&b) == DUNC_START, "monster at the entrance: %d", dun_check(&b));

        b = l;
        b.packs /= 2;
        for (k = b.monsters = 0; k < b.packs; k++) b.monsters += b.pack[k].cnt;
        CHECK(dun_check(&b) != DUNC_GOOD, "half of the monsters gone");

        b = l;
        b.tile[10][0] = DUN_FLOOR;
        CHECK(dun_check(&b) == DUNC_CLOSED, "open to the next dungeon");
    }
}

static void levels(void) {
    struct dungeon_ppd p = {{0}};
    int n;

    CHECK(dun_may_open(10, 0) && !dun_may_open(11, 0) && !dun_may_open(9, 50), "a new character opens 10 only");
    CHECK(dun_may_open(37, 37) && dun_may_open(12, 37) && !dun_may_open(38, 37), "up to the level reached");
    CHECK(dun_may_open(99, 100) && !dun_may_open(100, 100), "99 is the last");
    CHECK(dun_unlock(10, 0) == 11, "the first boss");
    CHECK(dun_unlock(37, 37) == 38 && dun_unlock(38, 37) == 39, "one above with a group");
    CHECK(dun_unlock(39, 37) == 37 && dun_unlock(20, 37) == 37, "two above, or below, change nothing");
    CHECK(dun_unlock(99, 99) == 100 && dun_unlock(99, 100) == 100, "the last");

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
    for (n = DUN_LOWEST; n <= DUN_HIGHEST; n++) {
        memset(&p, 0, sizeof(p));
        dun_set_paid(&p, n);
        CHECK(dun_is_paid(&p, n) && !dun_is_paid(&p, n - 1) && !dun_is_paid(&p, n + 1), "bit %d", n);
    }
}

static void pay(void) {
    unsigned int used[8] = {0};
    const struct dun_old *o;
    int n, k;

    CHECK(dun_percent(0, 70) == 0 && dun_percent(1, 70) == 1 && dun_percent(63, 70) == 100 && dun_percent(70, 70) == 100 && dun_percent(62, 70) < 100, "share slain");
    for (n = 1; n <= 70; n++) CHECK(dun_percent(n, 70) >= dun_percent(n - 1, 70), "more slain, less pay");
    for (n = DUN_LOWEST; n <= DUN_HIGHEST; n++) {
        CHECK(dun_first_exp(n, n) >= dun_level_value(n) / DUN_FIRST_LEVEL && dun_first_exp(n, n) >= 2 * dun_run_exp(n, n) - 2, "the first time pays too little at %d", n);
        CHECK(dun_first_exp(n, n) > dun_run_exp(n, n) * 3 / 2, "the first time must be worth it at %d", n);
        for (k = 1; k <= PARTY_MAX; k++) { // with more monsters, and the exp of each shared
            int monsters = 70 * dun_size_count[k] / 100, own = dun_kill_part(n, n, monsters, k);

            CHECK(dun_shrine_exp(n, n, 100, own) + own >= dun_run_exp(n, n), "a run pays less than its time in pents at %d, group of %d", n, k);
            CHECK(dun_shrine_exp(n, n, 100, own) + own <= dun_run_exp(n, n) * 130 / 100, "a run pays too much at %d, group of %d", n, k);
        }
        CHECK(dun_shrine_exp(n, n, 50, 0) == dun_run_exp(n, n) / 2, "half the pay at %d", n);
        CHECK(dun_run_exp(n, 20) <= dun_run_exp(25, 20), "a dungeon far above his level pays more");
        CHECK(dun_military(n, n) > 0 && dun_orb_strength(n, n) > 0, "nothing at %d", n);
        CHECK(dun_military(n, n + 5) == dun_military(n, n) && dun_military(n, n + 15) * 2 <= dun_military(n, n) + 2, "level %d, points far below oneself", n);
        CHECK(!dun_military(n, n + 25) && !dun_orb_strength(n, n + 25) && !dun_worth(n, n + 25) && dun_worth(n, 1) == 100, "level %d, 25 below oneself", n);
    }
    CHECK(dun_run_exp(20, 90) == dun_run_exp(20, 20), "an easy dungeon pays what it is worth");

    CHECK(!dun_old_pick(9, used, 5), "no old shrine below 10");
    for (n = 0; (o = dun_old_pick(99, used, n * 7)); n++) used[o->nr / 32] |= 1u << (o->nr & 31);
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
        for (level = DUN_LOWEST; level <= DUN_HIGHEST + 1; level++) {
            memset(b, 0, sizeof(b));
            dun_monster_values(kind, level, 1, b);
            for (n = 0; n < V_MAX; n++) CHECK(b[n] >= a[n] && b[n] < 1200, "kind %d level %d value %d: %d after %d", kind, level, n, b[n], a[n]);
            memcpy(a, b, sizeof(a));
        }
    }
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
    CHECK(len == 16 + 5 && b[0] == 1 && b[1] == 4 && b[4] == 1 && b[5] == 1 && b[6] == 35 && b[7] == 206 && b[9] == 104 && b[11] == 34 && b[12] == 34 && b[13] == 3 && b[14] == 90 && b[15] == 5 && !memcmp(b + 16, "Crypt", 5), "start, %d bytes", len);
    len = dun_msg_marks(b, m, 2);
    CHECK(b[1] == 2 && b[2] == 0 && b[5] == DUNM_EXIT && b[7] == 4 && !memcmp(b + 8, "Exit", 4) && b[12] == 7 && b[15] == DUNM_WELD && b[16] == 2 && b[17] == 17 && len == 35, "marks, %d bytes", len);
    len = dun_msg_state(b, 1, 300, 420, 79, -1, 2);
    CHECK(len == 10 && b[2] == (300 & 255) && b[3] == 1 && b[6] == 79 && b[7] == 255 && b[8] == 255 && b[9] == 2, "state, %d bytes", len);
    CHECK(dun_msg_end(b, 1) == 2 && b[0] == 5 && b[1] == 1, "end");
}

static void values(void) {
    short v[V_MAX];
    int level, kind, n;

    for (kind = DUNK_SWARM; kind < DUNK_KINDS; kind++) {
        for (level = DUN_LOWEST; level <= DUN_HIGHEST; level++) {
            memset(v, 0, sizeof(v));
            dun_monster_values(kind, level, 1, v);
            printf("%d %d %d %d %d", kind, level, dun_kind[kind].armor, dun_kind[kind].weapon, dun_kind[kind].speed);
            for (n = 0; n < V_MAX; n++)
                if (v[n]) printf(" %d=%d", n, v[n]);
            printf("\n");
        }
    }
    for (level = DUN_LOWEST; level <= DUN_HIGHEST; level++) printf("pay %d %d %d %d %d %d\n", level, dun_run_exp(level, level), dun_first_exp(level, level), dun_military(level, level), dun_first_military(level, level), dun_orb_strength(level, level));
}

int main(int argc, char **argv) {
    static struct dun_layout l;

    if (argc > 1 && !strcmp(argv[1], "values")) {
        values();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "show")) {
        dun_generate(&l, 0, argc > 2 ? atoi(argv[2]) : 1, argc > 3 ? atoi(argv[3]) : 1, argc > 4 ? atoi(argv[4]) : 0, NULL);
        show(&l);
        return 0;
    }
    layouts(argc > 1 ? atoi(argv[1]) : 3000, 1);
    broken();
    levels();
    pay();
    clocks();
    monsters();
    messages();
    printf("random dungeons: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
