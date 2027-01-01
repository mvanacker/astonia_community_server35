/*
 * Unit test for src/luck.c: fair hit rolls from a bag of slices keep the
 * original odds of die(1, 100) < chance but cap how long streaks can run.
 */

#include <stdio.h>
#include <string.h>

#include "luck.h"

static int failures = 0, checks = 0;

static void expect(const char *what, long got, long want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %ld, want %ld\n", what, got, want);
    failures++;
}

static void expect_range(const char *what, double got, double lo, double hi) {
    checks++;
    if (got >= lo && got <= hi) return;
    printf("FAIL %s: got %.4f, want %.4f..%.4f\n", what, got, lo, hi);
    failures++;
}

// fixed random source, so the test is the same every run
static unsigned int seed = 12345;
static int rnd(int n) {
    seed = seed * 1103515245u + 12345u;
    return (int)((seed >> 16) % (unsigned int)n);
}

// as wide as the server's rand(), 31 bits: a stretch of luck has 24
static int wide(int n) {
    static unsigned long long state = 88172645463325252ull;

    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return (int)((unsigned int)(state >> 33) % (unsigned int)n);
}

// kills of somebody who never stops, at 1 in den: how long it can take
static void rare_drops(int den) {
    struct luck_track t = {0};
    int i, got = 0, dry = 0, longest = 0, n = den * 20000;

    for (i = 0; i < n; i++) {
        if (luck_track(&t, wide, 1, den)) {
            got++;
            dry = 0;
        } else if (++dry > longest) longest = dry;
    }
    expect_range("rare: drops are what the chances add up to", got, 20000 - 1.1, 20000 + 1.1);
    expect_range("rare: longest dry streak in chances", (double)longest / den, 1.9, 2.0);
}

// every single kill, the first ones of a new player too, has the chance it always had
static void rare_each(void) {
    enum { KILLS = 60,
           PLAYERS = 200000,
           DEN = 20 };
    static int got[KILLS];
    int i, k;

    for (i = 0; i < PLAYERS; i++) {
        struct luck_track t = {0};
        for (k = 0; k < KILLS; k++) got[k] += luck_track(&t, wide, 1, DEN);
    }
    for (k = 0; k < KILLS; k++) expect_range("rare: the chance of each kill", (double)got[k] / PLAYERS, 0.05 - 0.0027, 0.05 + 0.0027);
}

// monsters with other chances, party sizes and all: never more than one off, whoever picks them
static void rare_mixed(void) {
    static const int den[] = {500, 165, 2000, 7, 3, 9999};
    struct luck_track t = {0};
    double sum = 0, off, worst = 0;
    int i, n, num, got = 0, since = 0;

    for (i = 0; i < 3000000; i++) {
        // somebody who goes to the worst monster after a drop and to the best when none came for long
        n = i % 2 ? wide(6) : since > 300 ? 4
                                         : 5;
        num = 1 + wide(2);
        sum += (double)num / den[n];
        if (luck_track(&t, wide, num, den[n])) got++, since = 0;
        else since++;
        off = got > sum ? got - sum : sum - got;
        if (off > worst) worst = off;
    }
    expect_range("rare: never further off than one drop and a roll", worst, 0.5, 1.0 + 2.0 / 3);
}

static void rare_edges(void) {
    struct luck_track t = {0}, old;
    int i, got = 0;

    for (i = 0; i < 1000; i++) got += luck_track(&t, wide, 0, 100) + luck_track(&t, wide, 1, 0) + luck_track(&t, wide, -1, 5);
    expect("rare: no chance, no drop", got, 0);
    expect("rare: and nothing used up", t.mark, 0);
    for (i = got = 0; i < 1000; i++) got += luck_track(&t, wide, 5, 5);
    expect("rare: a sure thing", got, 1000);

    t.pos = t.mark = 0xffffffffu; // a broken save starts anew
    luck_track(&t, wide, 1, 100);
    expect("rare: a broken one is made anew", t.pos < LUCK_UNIT && t.mark >= 1 && t.mark <= LUCK_UNIT, 1);

    // saved and loaded between any two kills it goes on where it was
    for (i = got = 0; i < 100000; i++) {
        old = t;
        memset(&t, 0xff, sizeof(t));
        t = old;
        got += luck_track(&t, wide, 1, 100);
    }
    expect_range("rare: a new login changes nothing", got, 1000 - 1.1, 1000 + 1.1);
}

int main(void) {
    struct luck_bag bag;
    int i, r, k, hits, run, longest_miss, longest_hit, seen[101];
    long total, want;

    // a zeroed bag (as in a static array) works and every roll is 1..100
    memset(&bag, 0, sizeof(bag));
    memset(seen, 0, sizeof(seen));
    for (i = 0; i < 100000; i++) {
        r = luck_d100(&bag, rnd);
        if (r < 1 || r > 100) {
            expect("roll in 1..100", r, 1);
            break;
        }
        seen[r]++;
    }
    for (i = 1, k = 0; i <= 100; i++) k += seen[i] > 0;
    expect("every number from 1 to 100 comes up", k, 100);

    // each block of ten rolls uses every slice once
    memset(&bag, 0, sizeof(bag));
    for (r = 0; r < 50; r++) {
        int slices[10] = {0};
        for (i = 0; i < 10; i++) slices[(luck_d100(&bag, rnd) - 1) / 10]++;
        for (i = 0, k = 0; i < 10; i++) k += slices[i] == 1;
        if (k != 10) {
            expect("ten rolls cover the ten slices", k, 10);
            break;
        }
    }
    expect("bag blocks checked", r, 50);

    // fixed chance 71 (70% like die(1,100) < 71): exactly 7 hits per bag,
    // misses never run past 6, hits never past 14
    memset(&bag, 0, sizeof(bag));
    run = longest_miss = longest_hit = 0;
    for (r = 0; r < 2000; r++) {
        hits = 0;
        for (i = 0; i < 10; i++) {
            int h = luck_hit(&bag, rnd, 71);
            hits += h;
            if (h) {
                run = run > 0 ? run + 1 : 1;
                if (run > longest_hit) longest_hit = run;
            } else {
                run = run < 0 ? run - 1 : -1;
                if (-run > longest_miss) longest_miss = -run;
            }
        }
        if (hits != 7) {
            expect("hits in a bag at 70%", hits, 7);
            break;
        }
    }
    expect("bags at 70% all had 7 hits", r, 2000);
    checks++;
    if (longest_miss > 6) {
        printf("FAIL longest miss streak at 70%%: %d, want at most 6\n", longest_miss);
        failures++;
    }
    checks++;
    if (longest_hit > 14) {
        printf("FAIL longest hit streak at 70%%: %d, want at most 14\n", longest_hit);
        failures++;
    }

    // changing chances (as in real fights): the hit rate still matches the
    // sum of the odds, (chance - 1) / 100 per roll as with die(1, 100) < chance
    memset(&bag, 0, sizeof(bag));
    total = want = 0;
    for (i = 0; i < 200000; i++) {
        int chance = 5 + rnd(91); // 5..95
        total += luck_hit(&bag, rnd, chance);
        want += chance - 1;
    }
    expect_range("hit rate with changing chances", (double)total / 200000.0, want / 20000000.0 - 0.005,
                 want / 20000000.0 + 0.005);

    // edge chances behave like the old roll: below 2 never hits, above 100 always
    memset(&bag, 0, sizeof(bag));
    for (i = 0, k = 0; i < 1000; i++) k += luck_hit(&bag, rnd, 1);
    expect("chance 1 never hits", k, 0);
    for (i = 0, k = 0; i < 1000; i++) k += luck_hit(&bag, rnd, 101);
    expect("chance 101 always hits", k, 1000);

    rare_drops(20);
    rare_drops(500);
    rare_each();
    rare_mixed();
    rare_edges();

    if (failures) {
        printf("%d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("luck: %d checks passed\n", checks);
    return 0;
}
