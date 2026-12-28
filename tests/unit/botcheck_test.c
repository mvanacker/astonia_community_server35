/*
 * Unit test for src/botcheck.c: made-up play by a person and by bots, fed
 * through the real per-player bookkeeping with the world stubbed.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#include "see.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#include "botcheck.h"

#undef calloc
#undef free

// ----- stubs -----

struct character *ch;
struct player **player;
int ticker, realtime;
static int suspect_lines, listed_lines;
static char last_tel[512];

void tel(const char *event, const char *format, ...) {
    va_list args;

    va_start(args, format);
    vsnprintf(last_tel, sizeof(last_tel), format, args);
    va_end(args);
    if (!strcmp(event, "bot_suspect")) suspect_lines++;
}

int log_char(int cn, int type, int dat1, char *format, ...) {
    listed_lines++;
    return 1;
}

// ----- helpers -----

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

static int nr = 1;

static void fresh(void) {
    memset(player[nr], 0, sizeof(struct player));
    player[nr]->cn = 1;
    suspect_lines = listed_lines = 0;
    ticker = 1000000;
    realtime = 100000;
}

// one command after gap ticks, optionally a move
static void act(int gap, int move, int x, int y) {
    ticker += gap;
    realtime = 100000 + ticker / TICKS;
    if (move) botcheck_move(nr, x, y);
    botcheck_input(nr);
}

int main(void) {
    unsigned short gaps[BC_INTERVALS];
    unsigned int moves[BC_MOVES];
    int i, mean, cv;

    ch = calloc(4, sizeof(struct character));
    ch[1].ID = 42;
    strcpy(ch[1].name, "Tester");
    player = calloc(MAXPLAYER, sizeof(struct player *));
    player[nr] = calloc(1, sizeof(struct player));
    srand(7);

    // ----- the statistics on their own -----
    for (i = 0; i < BC_INTERVALS; i++) gaps[i] = 24;
    botcheck_gap_stats(gaps, BC_INTERVALS, &mean, &cv);
    expect("constant gaps: mean", mean, 24);
    expect("constant gaps: no spread", cv, 0);
    for (i = 0; i < BC_INTERVALS; i++) gaps[i] = i % 2 ? 10 : 30;
    botcheck_gap_stats(gaps, BC_INTERVALS, &mean, &cv);
    expect("10/30 gaps: spread is half the mean", cv, 500);

    for (i = 0; i < BC_MOVES; i++) moves[i] = i % 8;
    expect("8 tiles in 256 moves", botcheck_distinct_permille(moves, BC_MOVES), 31);
    for (i = 0; i < BC_MOVES; i++) moves[i] = i;
    expect("all different", botcheck_distinct_permille(moves, BC_MOVES), 1000);

    // ----- a person: irregular gaps, clicks all over -----
    fresh();
    for (i = 0; i < 600; i++) act(3 + rand() % 70, i % 2, 100 + rand() % 40, 100 + rand() % 40);
    expect("person: not flagged", player[nr]->bc_flags, 0);
    expect("person: no log line", suspect_lines, 0);

    // ----- a bot clicking every second on the dot, walking a 12-point loop -----
    fresh();
    for (i = 0; i < 600; i++) act(24, 1, 100 + (i % 12), 120);
    expect("bot: regular timing", (player[nr]->bc_flags & BC_TIMING) != 0, 1);
    expect("bot: repeated path", (player[nr]->bc_flags & BC_PATH) != 0, 1);
    expect("bot: a line per new sign (timing, then path), not one per check", suspect_lines, 2);
    checks++;
    if (!strstr(last_tel, "id=42 timing=1 path=1")) {
        printf("FAIL bot: telemetry line \"%s\"\n", last_tel);
        failures++;
    }

    // ----- a bot with +-30%% random delays on the same loop: the path gives it away -----
    fresh();
    for (i = 0; i < 600; i++) act(17 + rand() % 15, 1, 100 + (i % 12), 120);
    expect("jittered bot: timing passes", (player[nr]->bc_flags & BC_TIMING) != 0, 0);
    expect("jittered bot: path caught", (player[nr]->bc_flags & BC_PATH) != 0, 1);

    // ----- a person hunting one spot: fights, no walking, irregular -----
    fresh();
    for (i = 0; i < 600; i++) act(5 + rand() % 50, 0, 0, 0);
    expect("hunter without moves: not flagged", player[nr]->bc_flags, 0);

    // ----- seven hours without a 15 minute break -----
    fresh();
    for (i = 0; i < 7 * 60 * 2; i++) act(30 * TICKS + rand() % TICKS, 0, 0, 0); // a command every ~30 s
    expect("marathon", (player[nr]->bc_flags & BC_MARATHON) != 0, 1);

    // ...but with a break every few hours, it isn't one
    fresh();
    for (i = 0; i < 7 * 60 * 2; i++) act((i % 300 == 299 ? 20 * 60 * TICKS : 30 * TICKS) + rand() % TICKS, 0, 0, 0);
    expect("breaks taken", (player[nr]->bc_flags & BC_MARATHON) != 0, 0);

    // ----- /suspects lists flagged players -----
    fresh();
    for (i = 0; i < 300; i++) act(24, 1, 100 + (i % 12), 120);
    botcheck_list(2);
    expect("/suspects lists the bot", listed_lines, 1);
    fresh();
    botcheck_list(2);
    expect("/suspects says none", listed_lines, 1);

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
