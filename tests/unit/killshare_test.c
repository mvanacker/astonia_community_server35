/*
 * Unit test for src/killshare.c, the server side of shared kill exp:
 * who is remembered as having hurt a monster and who gets a share when it
 * dies. The world (characters, data blocks, distance, exp) is stubbed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "drdata.h"
#include "killshare.h"
#include "btrace.h"

// server.h hides calloc/free behind its own allocator; the test may use them
#undef calloc
#undef free

#define TESTCHARS 64 // MAXCHARS is a run-time value in the server

void btrace(char *msg) {
    printf("btrace: %s\n", msg);
}

// ----- stubs for the parts of the server killshare.c uses -----

struct character *ch;
int ticker;

static int exp_got[TESTCHARS];
static void *block[TESTCHARS];

void *set_data(int cn, int ID, int size) {
    if (ID != DRD_KILLSHARE) return NULL;
    if (!block[cn]) block[cn] = calloc(1, size);
    return block[cn];
}

void *get_data(int cn, int ID, int size) {
    if (ID != DRD_KILLSHARE) return NULL;
    return block[cn];
}

int char_dist(int cn, int co) {
    return abs(ch[cn].x - ch[co].x) + abs(ch[cn].y - ch[co].y);
}

void give_exp_bonus(int cn, int val) {
    exp_got[cn] += val;
}

int kill_score(int cn, int cc) {
    if (ch[cn].flags & CF_PLAYER) return 0;
    if (cc && ch[cc].level <= ch[cn].level + 10) return ch[cn].level;
    return 0;
}

// ----- test helpers -----

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

static void reset(void) {
    int n;

    for (n = 0; n < TESTCHARS; n++) {
        free(block[n]);
        block[n] = NULL;
    }
    memset(ch, 0, sizeof(struct character) * TESTCHARS);
    memset(exp_got, 0, sizeof(exp_got));
    ticker = 100000;
}

static void make(int cn, int player, int level, int x) {
    ch[cn].flags = CF_USED | (player ? CF_PLAYER : 0);
    ch[cn].level = level;
    ch[cn].serial = 1000 + cn;
    ch[cn].x = x;
    ch[cn].y = 10;
}

int main(void) {
    enum { MON = 10,
           A = 1,
           B = 2,
           C = 3,
           NPC = 4 };

    ch = calloc(TESTCHARS, sizeof(struct character));

    // one player alone keeps the full kill exp
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11);
    killshare_record(MON, A, 5000);
    killshare_award(MON, A);
    expect("alone", exp_got[A], 40);

    // two players who both did real damage share a bigger pool
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 35, 12);
    killshare_record(MON, A, 6000);
    killshare_record(MON, B, 4000);
    killshare_award(MON, B);
    expect("pair, first", exp_got[A], 25);
    expect("pair, killer", exp_got[B], 25);

    // a single tap (under 10% of the damage) gets nothing
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 5, 12);
    killshare_record(MON, A, 9500);
    killshare_record(MON, B, 500);
    killshare_award(MON, A);
    expect("tapper", exp_got[B], 0);
    expect("tank keeps all", exp_got[A], 40);

    // the killer always counts, even with a tiny part of the damage
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 35, 12);
    killshare_record(MON, A, 9800);
    killshare_record(MON, B, 200);
    killshare_award(MON, B);
    expect("last-hit killer", exp_got[B], 25);
    expect("damage dealer", exp_got[A], 25);

    // the 10-level rule applies per player
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 60, 12);
    killshare_record(MON, A, 5000);
    killshare_record(MON, B, 5000);
    killshare_award(MON, A);
    expect("in range", exp_got[A], 25);
    expect("too high level", exp_got[B], 0);

    // players who wandered off, logged out, died or hit long ago don't count
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 35, 40), make(C, 1, 35, 12);
    killshare_record(MON, A, 5000);
    killshare_record(MON, B, 5000);
    killshare_record(MON, C, 5000);
    ch[C].serial++; // C logged out and the slot was reused
    killshare_award(MON, A);
    expect("far away", exp_got[B], 0);
    expect("reused slot", exp_got[C], 0);
    expect("only one left", exp_got[A], 40);

    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 35, 12);
    killshare_record(MON, B, 5000);
    ticker += KILLSHARE_MEMORY + 1;
    killshare_record(MON, A, 5000);
    killshare_award(MON, A);
    expect("old hit", exp_got[B], 0);

    // an NPC kill: players who did the damage still get their share,
    // the NPC gets nothing extra
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(NPC, 0, 40, 12);
    killshare_record(MON, A, 5000);
    killshare_record(MON, NPC, 5000); // ignored, not a player
    killshare_award(MON, NPC);
    expect("player after NPC kill", exp_got[A], 40);
    expect("NPC killer", exp_got[NPC], 0);

    // an NPC kill with no player involved: NPC killer gets it, as before
    reset();
    make(MON, 0, 40, 10), make(NPC, 0, 40, 12);
    killshare_award(MON, NPC);
    expect("NPC alone", exp_got[NPC], 40);

    // killing a player gives no exp to anyone
    reset();
    make(MON, 1, 40, 10), make(A, 1, 35, 11);
    killshare_record(MON, A, 5000);
    killshare_award(MON, A);
    expect("player kill", exp_got[A], 0);

    // more attackers than slots: the oldest is forgotten, nothing breaks
    reset();
    make(MON, 0, 40, 10);
    for (int n = 11; n < 11 + KILLSHARE_SLOTS + 2; n++) {
        make(n, 1, 35, 11);
        ticker++;
        killshare_record(MON, n, 1000);
    }
    killshare_award(MON, 11 + KILLSHARE_SLOTS + 1);
    expect("oldest forgotten", exp_got[11], 0);
    expect("newest counted", exp_got[11 + KILLSHARE_SLOTS + 1] > 0, 1);

    // a governor's mission counts a monster once, for who did most of it
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 35, 12), make(NPC, 0, 40, 12);
    expect("no damage known: the killer", killshare_most(MON, B), B);
    killshare_record(MON, A, 5000);
    killshare_record(MON, B, 5000);
    expect("a draw: the killer", killshare_most(MON, A), A);
    expect("a draw: the killer, the other way round", killshare_most(MON, B), B);
    killshare_record(MON, A, 1);
    expect("the last hit is not enough", killshare_most(MON, B), A);
    expect("an NPC takes the last hit", killshare_most(MON, NPC), A);
    ch[A].x = 100;
    expect("gone: the next one", killshare_most(MON, B), B);

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
