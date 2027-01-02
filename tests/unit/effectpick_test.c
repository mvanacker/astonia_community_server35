/*
 * Tests of which effects a client is told of (src/effectpick.c).
 */

#include <stdio.h>
#include <string.h>

#include "../../src/effect.h"
#include "../../src/effectpick.h"

static int failed;

static void expect(const char *what, int got, int want) {
    if (got == want) return;
    printf("%s: got %d, expected %d\n", what, got, want);
    failed = 1;
}

static int held[EFFECT_PLACES], place[EFFECT_PLACES];
static unsigned char keep[EFFECT_PLACES], used[EFFECT_PLACES];
static struct effect_want want[EFFECT_WANTED];

static void reset(void) {
    memset(held, 0, sizeof(held));
    memset(keep, 0, sizeof(keep));
    memset(want, 0, sizeof(want));
}

static int count(int places) {
    int n, c = 0;

    for (n = 0; n < places; n++) c += used[n];
    return c;
}

int main(void) {
    int n, m, round;

    // who comes first
    expect("a far ball that may hurt before an own near one", effect_score(EF_BALL, 1, 0, 0, 30, 0) < effect_score(EF_BALL, 0, 0, 1, 0, 1), 1);
    expect("an own one before another's fight", effect_score(EF_BALL, 0, 0, 1, 30, 0) < effect_score(EF_STRIKE, 0, 0, 0, 0, 1), 1);
    expect("a fight before a blessing", effect_score(EF_EXPLODE, 0, 0, 0, 30, 0) < effect_score(EF_BLESS, 0, 0, 0, 0, 1), 1);
    expect("but his own blessing is among the first", effect_score(EF_BLESS, 0, 1, 0, 0, 0) < effect_score(EF_BALL, 0, 0, 1, 0, 1), 1);
    expect("the nearer one of two", effect_score(EF_FIREBALL, 1, 0, 0, 3, 0) < effect_score(EF_FIREBALL, 1, 0, 0, 4, 0), 1);
    expect("the one shown stays", effect_score(EF_FIREBALL, 1, 0, 0, 9, 1) < effect_score(EF_FIREBALL, 1, 0, 0, 3, 0), 1);
    expect("unless another is much nearer", effect_score(EF_FIREBALL, 1, 0, 0, 20, 1) > effect_score(EF_FIREBALL, 1, 0, 0, 3, 0), 1);
    expect("rain hurts", effect_hurts(EF_EARTHRAIN), 1);
    expect("frostbolts hurt", effect_hurts(EF_FROSTBOLT), 1);
    expect("shields don't", effect_hurts(EF_MAGICSHIELD), 0);

    // picking
    reset();
    for (n = 0; n < 100; n++) want[n].nr = n + 1, want[n].score = 1000 - n;
    expect("all fit", effect_pick(want, 64, 64), 64);
    expect("and keep their order", want[0].nr, 1);
    expect("too many", effect_pick(want, 100, 64), 64);
    expect("the lowest score first", want[0].nr, 100);
    expect("the last that fits", want[63].nr, 37);

    // places: an effect stays where it is
    reset();
    held[5] = 77, held[9] = 1101; // 77 + 1024: the same spot in the table
    want[0].nr = 1101, want[1].nr = 77, want[2].nr = 5;
    effect_place(want, 3, held, keep, 64, place, used);
    expect("keeps its place", place[0], 9);
    expect("so does the other", place[1], 5);
    expect("a new one gets a free place", place[2], 0);
    expect("three in use", count(64), 3);

    // one that lives on out of sight keeps its place while there is room
    reset();
    held[0] = 7, keep[0] = 1;
    want[0].nr = 8;
    effect_place(want, 1, held, keep, 64, place, used);
    expect("beside it", place[0], 1);
    expect("both shown", count(64), 2);

    // and gives it up when there is none
    reset();
    for (n = 0; n < 64; n++) held[n] = n + 1, keep[n] = 1;
    for (n = 0; n < 64; n++) want[n].nr = 64 - n + 32; // 33 to 64 are there, 65 to 96 are new
    effect_place(want, 64, held, keep, 64, place, used);
    for (n = 0; n < 64; n++) {
        expect("has a place", place[n] >= 0 && place[n] < 64, 1);
        if (want[n].nr <= 64) expect("the old one's own", place[n], want[n].nr - 1);
        for (m = 0; m < n; m++) expect("no place twice", place[n] == place[m], 0);
    }

    // a long fight: every wanted effect has one place of its own, always
    reset();
    for (round = 0; round < 500; round++) {
        int places = round & 1 ? 64 : 256, cnt = (round * 37) % (places + 1);

        for (n = 0; n < places; n++) keep[n] = held[n] && (n * 7 + round) % 3 == 0;
        for (n = 0; n < cnt; n++) want[n].nr = 1 + (round * 5 + n * 3) % 5000;
        effect_place(want, cnt, held, keep, places, place, used);
        for (n = 0; n < cnt; n++) {
            expect("in range", place[n] >= 0 && place[n] < places, 1);
            expect("in use", used[place[n]], 1);
        }
        for (n = 0; n < cnt; n++) held[place[n]] = want[n].nr;
        for (n = 0; n < cnt; n++) expect("nobody took it", held[place[n]], want[n].nr);
    }

    return failed;
}
