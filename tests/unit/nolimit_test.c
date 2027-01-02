/*
 * Unit test for src/nolimit.c: how far skills and items go with and without
 * the limit, and what differences between high skills are worth. With the
 * real level2maxitem() and weld prices of src/gearrule.c.
 */

#include <stdio.h>

#include "server.h"
#include "drvlib.h"
#include "gearrule.h"
#include "nolimit.h"
#include "tool.h"

struct item *it;
static int failures, checks;

static void expect(const char *what, int nr, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s (%d): got %d, want %d\n", what, nr, got, want);
    failures++;
}

static void raising(void) {
    int on;

    for (on = 0; on < 2; on++) {
        nolimit_on = on;
        expect("before arch", on, raise_limit(V_FIRE, 0), 50);
        expect("professions", on, raise_limit(V_PROFESSION, CF_ARCH | CF_LIMITLESS), 50);
        expect("professions before arch", on, raise_limit(V_PROFESSION, 0), 25);
    }
    expect("an arch", 1, raise_limit(V_HP, CF_ARCH | CF_PLAYER), 120);
    expect("whose limit was lifted", 1, raise_limit(V_HP, CF_ARCH | CF_LIMITLESS), RAISE_NO_LIMIT);
    expect("not before arch", 1, raise_limit(V_HP, CF_LIMITLESS), 50);
    nolimit_on = 0;
    expect("3.5", 0, raise_limit(V_HP, CF_ARCH | CF_LIMITLESS), 100);
}

static void items(void) {
    int n;

    nolimit_on = 0;
    expect("3.5 stops at +20", 20, plus_allowed(20) && !plus_allowed(21), 1);
    expect("and its table at 76", 50, item_level_of(50), 76);
    expect("the best item", 200, level2maxitem(200), 20);
    expect("a weld beyond the table", 25, weld_essence(25), 16);

    nolimit_on = 1;
    expect("+21", 21, plus_allowed(21), 1);
    expect("the old table stays", 20, item_level_of(20), 63);
    expect("+24", 24, item_level_of(24), 76);
    expect("+30", 30, item_level_of(30), 96);
    expect("+36", 36, item_level_of(36), 116);
    for (n = 1; n < 60; n++) {
        expect("a higher + asks for 1 to 5 levels more", n, item_level_of(n + 1) > item_level_of(n) && item_level_of(n + 1) <= item_level_of(n) + 5, 1);
        expect("there and back", n, level2maxitem(item_level_of(n)), n);
        expect("and not a level earlier", n, level2maxitem(item_level_of(n) - 1), n - 1);
        expect("welds get dearer", n, weld_essence(n + 1) >= weld_essence(n), 1);
    }
    expect("a weld at +30", 30, weld_essence(30), 35);
}

static void differences(void) {
    int a, b;

    nolimit_on = 0;
    expect("3.5: as they are", 0, skill_difference(600, 400), 200);
    expect("offense, too", 0, melee_difference(1500, 1000), 500);

    nolimit_on = 1;
    expect("as they are up to 250", 0, skill_difference(300, 200), 100);
    expect("half at 500", 0, skill_difference(600, 400), 100);
    expect("both ways", 0, skill_difference(400, 600), -100);
    expect("offense up to 750", 0, melee_difference(900, 600), 300);
    expect("half at 1500", 0, melee_difference(1700, 1300), 200);
    for (b = 1; b < 900; b += 7) {
        for (a = 1; a < 900; a++) {
            checks++;
            if (skill_difference(a + 1, b) < skill_difference(a, b) || skill_difference(a, b + 1) > skill_difference(a, b)) expect("more skill is never worse", a, 0, 1);
            if (skill_difference(a, b) != -skill_difference(b, a)) expect("fair", a, 0, 1);
        }
    }
    expect("nothing overflows", 0, skill_difference(30000, 0), 500);
}

static void stones(void) {
    expect("earth", 7, stone_strength(0x17, 7), 100);
    expect("earth of 38", 38, stone_strength(0x17, 38), 131);
    expect("fire", 39, stone_strength(0x15, 39), 250);
    expect("fire of 70", 70, stone_strength(0x15, 70), 327);
    expect("ice", 71, stone_strength(0x16, 71), 500);
    expect("ice of 102", 102, stone_strength(0x16, 102), 655);
    expect("hell", 103, stone_strength(0x18, 103), 1000);
    expect("hell of 118", 118, stone_strength(0x18, 118), 1150);
    expect("no demon", 0, stone_strength(0x18, 0), 1000);
    expect("no stone", 50, stone_strength(0x14, 50), 0);
}

// Up to about level 50, two skills that are 250 together on average: 3.5 to the point.
static void low_skills(void) {
    int a, b, bad = 0;

    nolimit_on = 1;
    for (a = 0; a <= 500; a++)
        for (b = 0; a + b <= 500; b++) bad += skill_difference(a, b) != a - b;
    for (a = 0; a <= 1500; a++)
        for (b = 0; a + b <= 1500; b++) bad += melee_difference(a, b) != a - b;
    expect("nothing changes for low skills", 0, bad, 0);
}

static void metal_and_drops(void) {
    struct item orb = {0}, ring = {0}, old;
    int n, level, stats, plus;

    nolimit_on = 0;
    expect("3.5's metal", 0, metal_strength(1000), 1000);
    expect("and how much", 0, metal_units(777), 777);
    expect("3.5's drops", 100, drop_plus(100, 1), 1);
    expect("3.5's price", 0, gear_value(25000, 0), 250000);
    expect("of an orb", 0, orb_value(25000, 0), 250000);
    expect("one essence", 0, lord_essences(), 1);

    nolimit_on = 1;
    expect("metal counts more", 0, metal_strength(1000), 10 * METAL_PERCENT);
    for (n = -3; n < 5000; n++) {
        checks++;
        if (metal_strength(metal_units(n)) < n || (n > 0 && metal_strength(metal_units(n) - 1) >= n)) expect("no more than needed", n, metal_units(n), 0);
    }
    expect("nobody's gear", 0, drop_plus(0, 1), 1);
    expect("one stat at 50", 50, drop_plus(50, 1), 11); // of +16
    expect("three stats at 50", 50, drop_plus(50, 3), 7); // of +10
    expect("one stat at 100", 100, drop_plus(100, 1), 21); // of +31
    expect("three stats at 100", 100, drop_plus(100, 3), 13); // of +19
    expect("three stats at 118", 118, drop_plus(118, 3), 15); // of +22
    for (stats = 1; stats <= 3; stats++) {
        for (level = 1; level <= ITEM_LEVEL_MAX + 50; level++) {
            plus = drop_plus(level, stats);
            checks++;
            if (plus > 1 && item_level_of(plus) + (stats - 1) * plus > min(level, ITEM_LEVEL_MAX)) expect("who finds it can wear it", level, plus, 0);
            if (plus < drop_plus(level - 1, stats)) expect("never worse with the level", level, plus, 0);
        }
    }
    expect("a +1 costs what it did", 0, gear_value(275, 1), 2750);
    expect("a good one little more", 0, gear_value(63525, 1), 2750 + 6325);
    for (n = 1; n < 100000; n += 7) {
        checks++;
        if (gear_value(n + 7, 1) < gear_value(n, 1) || gear_value(n, 1) > n * 10) expect("prices", n, gear_value(n, 1), 0);
    }
    expect("an orb", 0, orb_value(25000, 1), 25000);
    // what has strength from then keeps its worth when the switch is off again
    orb.quality = ring.quality = 2000;
    orb.driver = IDR_ENCHANTITEM;
    set_worth(&orb);
    set_worth(&ring);
    nolimit_on = 0;
    old = orb;
    old.flags = 0;
    set_worth(&orb);
    set_worth(&ring);
    set_worth(&old);
    expect("an orb from then", 0, orb.value, 2000);
    expect("a ring from then", 0, ring.value, 2750 + 172);
    expect("3.5's orb", 0, old.value, 20000);
    nolimit_on = 1;
    expect("essences", 0, lord_essences(), LORD_ESSENCES);
}

int main(void) {
    raising();
    low_skills();
    metal_and_drops();
    items();
    differences();
    stones();
    printf("nolimit: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
