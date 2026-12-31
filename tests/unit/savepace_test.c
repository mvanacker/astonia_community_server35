/*
 * When players are saved (src/savepace.c): hours of an area with players who
 * come, go and are saved with others, tick by tick. Nobody may wait longer
 * than SAVE_INTERVAL and the saves must come evenly spread.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "savepace.h"

#define PLAYERS 255

static int failures, checks;

static void expect(const char *what, int players, int got, int least, int most) {
    checks++;
    if (got >= least && got <= most) return;
    printf("FAIL %s with %d players: %d, not %d to %d\n", what, players, got, least, most);
    failures++;
}

static int saved[PLAYERS], here[PLAYERS], now, last;
static int saves, longest, shortest_gap, longest_gap;

static void begin(void) {
    memset(here, 0, sizeof(here));
    now = last = 1000000;
    saves = longest = longest_gap = 0;
    shortest_gap = SAVE_INTERVAL;
}

static void come(int n) {
    here[n] = 1;
    saved[n] = now;
}

static int by_value(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

// one tick, as backup_players() does it. group: so many are saved at once
static void tick(int group, int database_busy) {
    int left[PLAYERS], n, cnt = 0, first = -1, age;

    now++;
    for (n = 0; n < PLAYERS; n++) {
        if (!here[n]) continue;
        left[cnt++] = saved[n] + SAVE_INTERVAL - now;
        if (first < 0 || saved[n] < saved[first]) first = n;
    }
    if (!cnt) return;
    qsort(left, cnt, sizeof(int), by_value);
    age = SAVE_INTERVAL - left[0];
    if (age > longest) longest = age;
    if (database_busy || !save_due(left, cnt, min(now - last, age))) return;

    if (saves++) {
        shortest_gap = min(shortest_gap, now - last);
        longest_gap = max(longest_gap, now - last);
    }
    last = now;
    saved[first] = now;
    for (n = 0; n < group - 1; n++) {
        int other = rand() % PLAYERS;

        if (here[other]) saved[other] = now;
    }
}

// all log in at the same moment, after a restart of the area
static void together(int players) {
    int n;

    begin();
    for (n = 0; n < players; n++) come(n);
    for (n = 0; n < TICKS * 3600; n++) tick(1, 0);
    expect("longest wait", players, longest, SAVE_INTERVAL - players, SAVE_INTERVAL);
    expect("saves in an hour", players, saves, 29 * players, 31 * players);
    expect("shortest time between two", players, shortest_gap, SAVE_INTERVAL / players - 1, SAVE_INTERVAL / players);
    expect("longest time between two", players, longest_gap, SAVE_INTERVAL / players, SAVE_INTERVAL / players + 1);
}

static void coming_and_going(int players, int group) {
    int n, k;

    begin();
    for (n = 0; n < TICKS * 3600; n++) {
        if (rand() % (TICKS * 20) == 0) come(rand() % players);
        if (rand() % (TICKS * 25) == 0) here[rand() % players] = 0;
        if (rand() % (TICKS * 600) == 0)
            for (k = rand() % players; k; k--) here[rand() % players] = 0; // half of them leave
        if (rand() % (TICKS * 600) == 0)
            for (k = rand() % players; k; k--)
                if (!here[n % players]) come(n % players); // a crowd arrives
        tick(group, 0);
    }
    expect("longest wait, coming and going", players, longest, 0, SAVE_INTERVAL);
}

static void slow_database(void) {
    int n, before;

    begin();
    for (n = 0; n < 200; n++) come(n);
    for (n = 0; n < SAVE_INTERVAL; n++) tick(1, 0);
    before = saves;
    for (n = 0; n < SAVE_INTERVAL * 3; n++) tick(1, 1);
    expect("saves while the database is behind", 200, saves - before, 0, 0);
    for (n = 0; n < 200; n++) tick(1, 0);
    expect("everybody has his save soon after it", 200, saves - before, 200, 200);
    longest = 0;
    for (n = 0; n < SAVE_INTERVAL * 5; n++) tick(1, 0);
    expect("longest wait later on", 200, longest, 0, SAVE_INTERVAL);
}

int main(void) {
    static const int players[] = {1, 2, 7, 40, 200, 255};
    int n;

    srand(1);
    for (n = 0; n < (int)(sizeof(players) / sizeof(players[0])); n++) {
        together(players[n]);
        coming_and_going(players[n], 1);
        coming_and_going(players[n], 4);
    }
    slow_database();

    printf("save pace: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
