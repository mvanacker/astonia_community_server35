/*
 * Unit test for src/gearrule.c: which stat can be welded onto which item, what
 * it costs, and what unbinding takes away. With the real special_item.c.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "bondrule.h"
#include "gearrule.h"
#include "item_id.h"
#include "nolimit.h"
#include "special_item.h"

#define ME 7

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

static struct item gear(unsigned long long flags, int plus, int s1, int s2, int s3) {
    struct item in;
    int stat[3] = {s1, s2, s3}, n, cnt = 0;

    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_TAKE | flags;
    for (n = 0; n < 3; n++) {
        if (stat[n] == -1) continue;
        in.mod_index[cnt] = stat[n], in.mod_value[cnt] = plus, cnt++;
    }
    in.complexity = plus * (plus + 1) * 125 * cnt * (cnt == 3 ? 4 : cnt);
    in.quality = in.complexity * 11 / 10;
    in.value = in.quality * 10;
    return in;
}

#define RING (IF_WNLRING | IF_WNRRING)

static int try(struct item keep, struct item donor, int stat, int any) {
    return weld_check(&keep, &donor, stat, any, ME);
}

static void test_check(void) {
    struct item att = gear(RING, 10, V_ATTACK, -1, -1), par = gear(RING, 10, V_PARRY, -1, -1), x;

    expect("attack and parry", try(att, par, V_PARRY, 0), GEAR_OK);
    expect("a stat the donor doesn't have", try(att, par, V_TACTICS, 0), GEAR_NOT_THERE);
    expect("no such stat", try(att, par, -1, 0), GEAR_NOT_THERE);
    expect("the item itself", weld_check(&att, &att, V_ATTACK, 0, ME), GEAR_NO_ITEMS);
    expect("nothing there", weld_check(&att, NULL, V_ATTACK, 0, ME), GEAR_NO_ITEMS);
    expect("the same stat twice", try(att, att, V_ATTACK, 0), GEAR_HAS_IT);
    expect("another +", try(att, gear(RING, 9, V_PARRY, -1, -1), V_PARRY, 0), GEAR_PLUS);
    expect("no stat on the kept one", try(gear(RING, 0, -1, -1, -1), par, V_PARRY, 0), GEAR_NO_STATS);
    expect("nor at a shrine", try(gear(IF_WNHEAD, 0, -1, -1, -1), par, V_PARRY, 1), GEAR_NO_STATS);
    expect("no such combination", try(att, gear(RING, 10, V_BLESS, -1, -1), V_BLESS, 0), GEAR_COMBINATION);
    expect("another slot", try(gear(IF_WNEARRINGS, 10, V_ATTACK, -1, -1), par, V_PARRY, 0), GEAR_SLOT);
    expect("another slot at a shrine", try(gear(IF_WNEARRINGS, 10, V_ATTACK, -1, -1), par, V_PARRY, 1), GEAR_OK);
    expect("a third stat", try(gear(RING, 10, V_ATTACK, V_PARRY, -1), gear(RING, 10, V_IMMUNITY, -1, -1), V_IMMUNITY, 0), GEAR_OK);
    expect("a fourth", try(gear(RING, 10, V_ATTACK, V_PARRY, V_IMMUNITY), gear(RING, 10, V_TACTICS, -1, -1), V_TACTICS, 0), GEAR_FULL);

    x = att, x.mod_index[1] = V_IMMUNITY, x.mod_value[1] = 9;
    expect("stats at different +", try(x, par, V_PARRY, 0), GEAR_UNEVEN);
    x = par, bond_item(&x, ME);
    expect("a bound donor", try(att, x, V_PARRY, 0), GEAR_OK);
    x = par, bond_item(&x, 8);
    expect("somebody else's donor", try(att, x, V_PARRY, 0), GEAR_NOT_YOURS);

    // what orbs refuse is refused here too, and whatever has a life of its own
    static const unsigned long long no[] = {IF_NOENHANCE, IF_QUEST, IF_LABITEM, IF_BONDTAKE, IF_BONDWEAR};
    for (int n = 0; n < 5; n++) {
        x = par, x.flags |= no[n];
        expect("special donor", try(att, x, V_PARRY, 1), GEAR_SPECIAL);
        x = att, x.flags |= no[n];
        expect("special item", try(x, par, V_PARRY, 1), GEAR_SPECIAL);
    }
    x = par, x.driver = 5;
    expect("a tool", try(att, x, V_PARRY, 1), GEAR_SPECIAL);
    x = par, x.ID = IID_HARDKILL;
    expect("a hard killer is gear", try(att, x, V_PARRY, 1), GEAR_OK);
    x = par, x.ID = 12345;
    expect("an item with a purpose isn't", try(att, x, V_PARRY, 1), GEAR_SPECIAL);
    x = gear(IF_WNLHAND | IF_SHIELD, 10, V_PARRY, -1, -1);
    expect("shields", try(att, x, V_PARRY, 1), GEAR_LEFT_HAND);
    x = par, x.flags &= ~RING;
    expect("nothing to wear", try(att, x, V_PARRY, 1), GEAR_SPECIAL);

    // weapon skills only on their weapon, as when an item is made
    x = gear(IF_WNRHAND | IF_SWORD, 10, V_ATTACK, -1, -1);
    x.mod_index[4] = V_WEAPON, x.mod_value[4] = 60;
    expect("sword skill on a sword", try(x, gear(IF_WNRHAND | IF_SWORD, 10, V_SWORD, -1, -1), V_SWORD, 0), GEAR_OK);
    expect("two-handed skill on a sword", try(x, gear(IF_WNRHAND | IF_TWOHAND, 10, V_TWOHAND, -1, -1), V_TWOHAND, 0), GEAR_COMBINATION);
    x.mod_index[1] = V_ARMOR, x.mod_value[1] = 5, x.mod_index[2] = V_LIGHT, x.mod_value[2] = 5, x.mod_index[3] = V_DEFENSE, x.mod_value[3] = -5;
    expect("no room on the item", try(x, gear(IF_WNRHAND | IF_SWORD, 10, V_SWORD, -1, -1), V_SWORD, 0), GEAR_FULL);
}

static void test_apply(void) {
    struct item a = gear(RING, 10, V_ATTACK, -1, -1), b = gear(RING, 10, V_PARRY, -1, -1), c = gear(RING, 10, V_ATTACK, V_PARRY, V_IMMUNITY);
    int quality = a.quality + b.quality, stat[MAXMOD];

    weld_apply(&a, &b, V_PARRY);
    expect("two stats", gear_stats(&a, stat), 2);
    expect("old one first", stat[0] == V_ATTACK && stat[1] == V_PARRY, 1);
    expect("at the same +", gear_plus(&a), 10);
    expect("worth what went in, no more", a.quality, quality);
    weld_apply(&a, &c, V_IMMUNITY);
    expect("a third of a triple", a.quality, quality + c.quality / 3);
    expect("three", gear_stats(&a, stat), 3);
    expect("value", a.value, a.quality * 10);
}

// The level of the result ends where anybody can wear it
static void test_level(void) {
    int plus, n;
    struct item a, b;

    nolimit_on = 1;
    for (plus = 30, n = 0; plus < 60; plus++) {
        a = gear(RING, plus, V_ATTACK, -1, -1), b = gear(RING, plus, V_PARRY, -1, -1);
        expect("two stats up to level 200", weld_check(&a, &b, V_PARRY, 0, ME), item_level_of(plus) + plus <= ITEM_LEVEL_MAX ? GEAR_OK : GEAR_TOO_HIGH);
        a = gear(RING, plus, V_ATTACK, V_IMMUNITY, -1);
        expect("three", weld_check(&a, &b, V_PARRY, 0, ME), item_level_of(plus) + 2 * plus <= ITEM_LEVEL_MAX ? GEAR_OK : GEAR_TOO_HIGH);
        n += weld_check(&a, &b, V_PARRY, 0, ME) == GEAR_OK;
    }
    expect("three of +38 are for level 199", n, 9);
    nolimit_on = 0;
}

static void test_orb(void) {
    struct item in = gear(IF_WNHEAD, 0, -1, -1, -1);

    expect("a first stat", orb_check(&in, V_PARRY, ME), GEAR_OK);
    orb_apply(&in, V_PARRY);
    expect("at +1", gear_plus(&in), 1);
    expect("as good as found", in.quality == 275 && in.complexity == 250 && in.value == 2750, 1);
    in = gear(RING, 2, V_ATTACK, V_PARRY, -1);
    expect("not above +1", orb_check(&in, V_IMMUNITY, ME), GEAR_TOO_STRONG);
    in = gear(RING, 1, V_ATTACK, V_PARRY, -1);
    expect("a third", orb_check(&in, V_IMMUNITY, ME), GEAR_OK);
    orb_apply(&in, V_IMMUNITY);
    expect("the others stay", in.mod_value[0] == 1 && in.mod_value[1] == 1 && in.mod_value[2] == 1, 1);
    expect("no fourth", orb_check(&in, V_TACTICS, ME), GEAR_FULL);
    expect("no second time", orb_check(&in, V_PARRY, ME), GEAR_HAS_IT);

    nolimit_on = 1;
    in = gear(RING, 10, V_ATTACK, V_PARRY, -1);
    expect("without the limits above +1, for a price", orb_check(&in, V_IMMUNITY, ME), GEAR_OK);
    expect("eight times a single +10", orb_price(&in, V_IMMUNITY), 110000);
    orb_apply(&in, V_IMMUNITY);
    expect("three at +10", gear_plus(&in) == 10 && gear_stats(&in, (int[MAXMOD]){0}) == 3, 1);
    // a gift stays worth nothing and bound, whatever the stones put into it
    in = gear(RING, 10, V_ATTACK, -1, -1);
    in.flags |= IF_GIFT;
    bond_item(&in, ME);
    orb_apply(&in, V_PARRY);
    expect("a gift takes the orb, too", orb_check(&in, V_PARRY, ME), GEAR_HAS_IT);
    expect("and is worth nothing", in.value > 0 && !item_price(&in), 1);
    expect("nor can it be unbound", unbind_check(&in, ME), GEAR_GIFT);
    nolimit_on = 0;
}

static void test_unbind(void) {
    struct item in = gear(RING, 10, V_ATTACK, V_PARRY, -1);
    int quality = in.quality;

    expect("not bound", unbind_check(&in, ME), GEAR_NOT_BOUND);
    bond_item(&in, ME);
    expect("bound to another", unbind_check(&in, 8), GEAR_NOT_YOURS);
    expect("mine", unbind_check(&in, ME), GEAR_OK);
    in.needs_class = 8 | 1;
    unbind_apply(&in, UNBIND_LOSS_PERCENT);
    expect("+10 becomes +7", gear_plus(&in), 7);
    expect("free", bond_allows(&in, 8) && !(in.flags & IF_BONDACCOUNT), 1);
    expect("not only for arches, still for warriors", in.needs_class, 1);
    expect("worth less", in.quality < quality * 6 / 10 && in.quality > quality * 4 / 10, 1);
    expect("repair costs too", in.complexity < in.quality && in.value == in.quality * 10, 1);

    in = gear(RING, 1, V_ATTACK, -1, -1);
    bond_item(&in, ME);
    expect("+1 has nothing to give", unbind_check(&in, ME), GEAR_TOO_WEAK);
    expect("+2 to +1", unbind_plus(2, UNBIND_LOSS_PERCENT), 1);
    expect("+4 to +3", unbind_plus(4, UNBIND_LOSS_PERCENT), 3);
    expect("+5 to +3", unbind_plus(5, UNBIND_LOSS_PERCENT), 3);
    expect("+20 to +15", unbind_plus(20, UNBIND_LOSS_PERCENT), 15);
}

static void test_numbers(void) {
    int n;

    for (n = 1; n <= 20; n++) {
        expect("a weld costs something", weld_essence(n) >= max(1, weld_essence(n - 1)), 1);
        expect("so does unbinding", unbind_essence(n) >= max(1, unbind_essence(n - 1)), 1);
        // unbinding and enhancing again must not be a way to more
        expect("unbinding loses", n < 2 || (unbind_plus(n, UNBIND_LOSS_PERCENT) < n && unbind_plus(n, UNBIND_LOSS_PERCENT) > 0), 1);
    }
    expect("+10", weld_essence(10), 5);
    expect("+20", weld_essence(20), 16);
    expect("beyond", weld_essence(25), 16);
    expect("deeper shrines are better", shrine_orb_strength(46) > shrine_orb_strength(12) && shrine_orb_strength(12) > 0, 1);
}

// Which combinations can't be reached a stat at a time? For the docs.
static void test_reachable(void) {
    int n, m, k, missing = 0, triples = 0;

    for (n = 0; n < special_items; n++) {
        const int *s = special_item[n].mod_index;
        unsigned long long flag = special_item[n].needflag;
        int ok = 0;

        if (s[2] == -1) continue;
        triples++;
        for (m = 0; m < 3; m++) {
            struct item keep = gear(IF_WNRHAND | flag, 10, s[m], s[(m + 1) % 3], -1), donor = gear(IF_WNRHAND | flag, 10, s[(m + 2) % 3], -1, -1);
            struct item one = gear(IF_WNRHAND | flag, 10, s[m], -1, -1), two = gear(IF_WNRHAND | flag, 10, s[(m + 1) % 3], -1, -1);

            k = weld_check(&keep, &donor, s[(m + 2) % 3], 0, ME);
            expect("the last step is always allowed", k, GEAR_OK);
            if (!weld_check(&one, &two, s[(m + 1) % 3], 0, ME)) ok = 1;
        }
        if (!ok) {
            missing++;
            fprintf(stderr, "not from single stats: %s\n", special_item[n].name);
        }
    }
    fprintf(stderr, "%d of %d three-stat items can't be made from three single ones\n", missing, triples);
}

static void test_caps(void) {
    int level, d;

    static const int lab[][2] = {{10, 4}, {15, 5}, {20, 7}, {25, 8}, {30, 10}};
    for (level = 0; level < 5; level++) expect("part of the labyrinth", cap_in_lab(lab[level][0]), lab[level][1]);
    expect("depth 46", cap_in_dungeon(46), 15);
    expect("the deepest ones cap nothing", cap_in_dungeon(63) == 20 && cap_in_dungeon(99) == 20, 1);
    for (d = 1; d < 120; d++) expect("deeper is never less, and always something", cap_in_dungeon(d) >= max(1, cap_in_dungeon(d - 1)), 1);
}

int main(void) {
    test_check();
    test_apply();
    test_level();
    test_orb();
    test_unbind();
    test_numbers();
    test_reachable();
    test_caps();
    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
