/*
 * Tests of the extra fire damage against pentagram demons (src/pentfire.c).
 * Whom it touches, with real characters and real fireballs, is checked in
 * combat_py_test.c.
 */

#include <stdio.h>

#include "../../src/server.h"
#include "../../src/balance.h"
#include "../../src/pentfire.h"

static int failed;

static void expect(const char *what, int got, int want) {
    if (got == want) return;
    printf("%s: got %d, expected %d\n", what, got, want);
    failed = 1;
}

int main(void) {
    int skill, immunity, level, dam, v3, got, last;
    double stren;

    expect("half of it", PENTFIRE_PERCENT, 50);
    expect("equal skill and Immunity 100", pentfire_v3(100, 100), 10 * POWERSCALE);
    expect("20 above", pentfire_v3(120, 100), 16 * POWERSCALE);
    expect("far below", pentfire_v3(100, 200), 0);

    expect("nothing at level 75", pentfire_damage(5000, 200, 200, 75), 5000);
    expect("nor below", pentfire_damage(5000, 200, 200, 7), 5000);
    expect("a quarter at 85", pentfire_damage(5000, 200, 200, 85), 7500); // Astonia 3: 15000
    expect("half at 95", pentfire_damage(5000, 200, 200, 95), 10000);
    expect("no more at 102", pentfire_damage(5000, 200, 200, 102), 10000);
    expect("never less than without", pentfire_damage(800, 100, 190, 95), 800);

    for (skill = 1; skill <= 400; skill += 3) {
        for (immunity = 0; immunity <= 400; immunity += 3) {
            stren = 1.0 + (skill - immunity) / 20.0 + skill / 100.0; // tool.c of Astonia 3
            v3 = (int)((stren < 0 ? 0 : stren) * POWERSCALE + 1e-6) * 5;
            if (pentfire_v3(skill, immunity) != v3) {
                printf("skill %d Immunity %d: %d, Astonia 3 %d\n", skill, immunity, pentfire_v3(skill, immunity), v3);
                return 1;
            }
            for (dam = 400; dam < 130000; dam = dam * 2 + 1) {
                for (level = 1, last = dam; level <= 130; level++) {
                    got = pentfire_damage(dam, skill, immunity, level);
                    if (got < last || got > dam + max(0, v3 - dam) / 2 || (level <= PENTFIRE_FROM && got != dam)) {
                        printf("damage %d skill %d Immunity %d level %d: %d after %d\n", dam, skill, immunity, level, got, last);
                        return 1;
                    }
                    last = got;
                }
            }
        }
    }
    return failed;
}
