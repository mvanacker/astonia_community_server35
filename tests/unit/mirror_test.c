/*
 * Unit test for src/mirror.c: which area mirror a character is sent to.
 */

#include <stdio.h>

#include "mirror.h"

#define MAXM 27
#define CAP 200

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got mirror %d, want %d\n", what, got, want);
    failures++;
}

int main(void) {
    int running[MAXM] = {0}, players[MAXM] = {0};

    // one mirror running, as on a normal server: everyone meets there,
    // whatever their stored mirror (old characters have random ones)
    running[1] = 1;
    expect("new character", mirror_choose(MIRROR_DEFAULT, running, players, MAXM, CAP), 1);
    expect("old random mirror 17", mirror_choose(17, running, players, MAXM, CAP), 1);
    expect("no mirror stored", mirror_choose(0, running, players, MAXM, CAP), 1);
    expect("bad mirror number", mirror_choose(99, running, players, MAXM, CAP), 1);

    // a second mirror only takes players once the first is full
    running[2] = 1;
    players[1] = CAP - 1;
    expect("mirror 1 has room", mirror_choose(1, running, players, MAXM, CAP), 1);
    expect("old mirror 17 goes to the first with room", mirror_choose(17, running, players, MAXM, CAP), 1);
    players[1] = CAP;
    expect("mirror 1 full", mirror_choose(1, running, players, MAXM, CAP), 2);

    // an explicit choice of a running mirror with room is kept
    players[1] = 10;
    expect("chose mirror 2", mirror_choose(2, running, players, MAXM, CAP), 2);

    // everything full: the original rule (own, nearest below, first above)
    players[1] = players[2] = CAP;
    expect("all full, wants 2", mirror_choose(2, running, players, MAXM, CAP), 2);
    expect("all full, wants 5", mirror_choose(5, running, players, MAXM, CAP), 2);
    running[1] = 0;
    running[2] = 0;
    running[9] = 1;
    players[9] = CAP;
    expect("all full, only 9 runs", mirror_choose(5, running, players, MAXM, CAP), 9);

    // nothing running
    running[9] = 0;
    expect("nothing running", mirror_choose(1, running, players, MAXM, CAP), 0);

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
