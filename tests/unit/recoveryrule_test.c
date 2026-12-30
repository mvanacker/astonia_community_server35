/*
 * Unit test for src/recoveryrule.c: which destroyed items are kept, their
 * order, the 30 days, the limit per character and every refusal.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "drvlib.h"
#include "recoveryrule.h"
#include "btrace.h"

#define NOW 1800000000

void btrace(char *msg) {
    printf("btrace: %s\n", msg);
}

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

static struct item gear(const char *metal, int value, int mod, int strength) {
    struct item in;

    memset(&in, 0, sizeof(in));
    strcpy(in.name, "Sword");
    snprintf(in.description, sizeof(in.description), "A Sword made of %s.", metal);
    in.flags = IF_USED | IF_TAKE | IF_WNRHAND | IF_SWORD;
    in.value = value;
    in.mod_index[0] = V_WEAPON;
    in.mod_value[0] = 200;
    in.mod_index[1] = mod;
    in.mod_value[1] = strength;
    in.sprite = 10200;
    return in;
}

static struct item thing(const char *name, int value) {
    struct item in;

    memset(&in, 0, sizeof(in));
    strcpy(in.name, name);
    in.flags = IF_USED | IF_TAKE;
    in.value = value;
    return in;
}

static void worth(void) {
    struct item plain = gear("mithril", 33000, V_WEAPON, 0), good = gear("steel", 100, V_ATTACK, 5), better = good, a, b;

    expect("an enhanced sword before a plain one 300 times its price", recovery_worth(&good) > recovery_worth(&plain), 1);
    better.mod_value[1] = 6;
    expect("a stronger enhancement first", recovery_worth(&better) > recovery_worth(&good), 1);
    better = good;
    better.mod_index[2] = V_STR;
    better.mod_value[2] = 5;
    expect("two enhancements before one", recovery_worth(&better) > recovery_worth(&good), 1);
    better = good;
    better.min_level = 15;
    expect("the higher level needed first", recovery_worth(&better) > recovery_worth(&good), 1);
    a = gear("mithril", 2210, V_WEAPON, 0);
    b = gear("mithril", 680, V_WEAPON, 0);
    expect("of plain things the dearer one", recovery_worth(&a) > recovery_worth(&b), 1);
    better = good;
    better.mod_index[2] = -V_SWORD;
    better.mod_value[2] = 80;
    expect("a requirement is no enhancement", recovery_worth(&better), recovery_worth(&good));
    a = gear("mithril", 2000000000, V_STR, 20);
    a.mod_index[2] = V_WIS;
    a.mod_index[3] = V_INT;
    a.mod_index[4] = V_AGI;
    a.mod_value[2] = a.mod_value[3] = a.mod_value[4] = 20;
    expect("the best item there can be doesn't overflow", recovery_worth(&a), 2000000000);
}

static void keeps(void) {
    static const unsigned long long never[] = {IF_QUEST, IF_LABITEM, IF_MONEY};
    struct item in;
    unsigned int n;

    in = gear("iron", 40, V_WEAPON, 0);
    expect("plain iron", recovery_keeps(&in), 0);
    in = gear("iron", 40, V_STR, 1);
    expect("enhanced iron", recovery_keeps(&in), 1);
    in = gear("mithril", 680, V_WEAPON, 0);
    expect("plain mithril", recovery_keeps(&in), 1);
    in.flags |= IF_BONDTAKE;
    expect("a bonded item", recovery_keeps(&in), 1);
    in = thing("Bottle", 10);
    in.driver = IDR_FLASK;
    expect("an empty flask", recovery_keeps(&in), 0);
    in.drdata[2] = 1;
    expect("a potion", recovery_keeps(&in), 1);
    in = thing("Used Potion", 10);
    expect("a used potion", recovery_keeps(&in), 0);
    in = thing("Key", 0);
    in.ID = 77;
    expect("a key", recovery_keeps(&in), 1);
    for (n = 0; n < sizeof(never) / sizeof(never[0]); n++) {
        in = gear("mithril", 680, V_STR, 5);
        in.flags |= never[n];
        expect("quest and lab items, money", recovery_keeps(&in), 0);
    }
    in = thing("Bomb", 100);
    in.driver = IDR_PALACEBOMB;
    expect("what no save keeps", recovery_keeps(&in), 0);
    in = thing("Bless", 100);
    in.driver = 1001;
    expect("a spell", recovery_keeps(&in), 0);
    in = thing("Chest", 100);
    in.content = 5;
    expect("something with contents", recovery_keeps(&in), 0);
}

static void list_and_limit(void) {
    static struct recovery_ppd ppd;
    struct item in, *back;
    int slots[RECOVERY_MAX], n, cnt;

    memset(&ppd, 0, sizeof(ppd));
    in = gear("mithril", 500, V_STR, 3);
    in.carried = 7;
    in.serial = 99;
    in.quality = 1650;
    in.complexity = 1500;
    in.next = &in;
    expect("keeps a sword", recovery_add(&ppd, &in, 167, NOW), 1);
    back = &ppd.slot[0].item;
    expect("nobody carries it", back->carried, 0);
    expect("no pointer goes into the save", back->next == NULL, 1);
    in.carried = in.serial = 0;
    in.next = NULL;
    expect("everything else is unchanged", memcmp(back, &in, sizeof(in)), 0);

    // more than fit, in a jumbled order: worth 1000 + 0 to 49
    memset(&ppd, 0, sizeof(ppd));
    for (n = 0; n < 50; n++) {
        in = thing("Thing", 1000 + n * 37 % 50);
        recovery_add(&ppd, &in, 0, NOW + n);
    }
    cnt = recovery_list(&ppd, slots);
    expect("no more than the limit", cnt, RECOVERY_MAX);
    for (n = 0; n < cnt; n++) expect("the most valuable stay, best first", ppd.slot[slots[n]].worth, 1049 - n);
    in = thing("Junk", 5);
    expect("what is worth less than all of them isn't kept", recovery_add(&ppd, &in, 0, NOW), 0);
    in = gear("steel", 5, V_STR, 5);
    expect("what is worth more is", recovery_add(&ppd, &in, 0, NOW), 1);
    recovery_list(&ppd, slots);
    expect("and comes first", ppd.slot[slots[0]].item.mod_value[1], 5);

    // old ones go, and make room
    recovery_expire(&ppd, NOW + 49 + RECOVERY_KEEP - 50);
    expect("a second short of 30 days they are there", recovery_list(&ppd, slots), RECOVERY_MAX);
    in = thing("Junk", 5);
    expect("after 30 days even a cheap thing", recovery_add(&ppd, &in, 0, NOW + 49 + RECOVERY_KEEP), 1);
    expect("has the list to itself", recovery_list(&ppd, slots), 1);

    memset(&ppd, 0, sizeof(ppd));
    in = thing("Thing", 100);
    recovery_add(&ppd, &in, 0, NOW);
    recovery_add(&ppd, &in, 0, NOW + 1);
    recovery_list(&ppd, slots);
    expect("of equals the last destroyed first", ppd.slot[slots[0]].time, NOW + 1);
}

static void refusals(void) {
    static struct recovery_ppd ppd, before;
    int ids[RECOVERY_MAX + 1], slots[RECOVERY_MAX], n, price;
    struct item in;

    memset(&ppd, 0, sizeof(ppd));
    for (n = 0; n < 3; n++) {
        in = thing("Thing", 1000 + n);
        recovery_add(&ppd, &in, 100 * (n + 1), NOW);
        ids[n] = n + 1;
    }
    before = ppd;
    expect("nothing named", recovery_check(&ppd, ids, 0, 40, 9999, NOW, slots, &price), RECOVERY_NOTHING);
    expect("too little room", recovery_check(&ppd, ids, 3, 2, 9999, NOW, slots, &price), RECOVERY_NOROOM);
    expect("too little gold", recovery_check(&ppd, ids, 3, 40, 599, NOW, slots, &price), RECOVERY_NOGOLD);
    expect("30 days later", recovery_check(&ppd, ids, 3, 40, 9999, NOW + RECOVERY_KEEP, slots, &price), RECOVERY_GONE);
    ids[2] = 1;
    expect("the same one twice", recovery_check(&ppd, ids, 3, 40, 9999, NOW, slots, &price), RECOVERY_GONE);
    ids[2] = 0;
    expect("ID 0, which free slots have", recovery_check(&ppd, ids, 3, 40, 9999, NOW, slots, &price), RECOVERY_GONE);
    ids[2] = 4;
    expect("one that never was", recovery_check(&ppd, ids, 3, 40, 9999, NOW, slots, &price), RECOVERY_GONE);
    expect("more than one use allows", recovery_check(&ppd, ids, RECOVERY_PER_USE + 1, 99, 9999, NOW, slots, &price), RECOVERY_TOOMANY);
    expect("a refusal changes nothing", memcmp(&ppd, &before, sizeof(ppd)), 0);

    ids[1] = 3;
    expect("room and gold just enough", recovery_check(&ppd, ids, 2, 2, 400, NOW, slots, &price), RECOVERY_OK);
    expect("what the bin paid", price, 400);
    recovery_done(&ppd, slots, 2, NOW);
    expect("the other one stays", recovery_list(&ppd, slots) == 1 && ppd.slot[slots[0]].id == 2, 1);
    ids[0] = 2;
    expect("not again a day later", recovery_check(&ppd, ids, 1, 40, 9999, NOW + RECOVERY_DAY, slots, &price), RECOVERY_WAIT);
    expect("with 29 days to go", recovery_wait(&ppd, NOW + RECOVERY_DAY), 29 * RECOVERY_DAY);

    in = thing("Later", 10);
    recovery_add(&ppd, &in, 0, NOW + 5 * RECOVERY_DAY);
    ids[0] = 4;
    expect("not a second short of 30 days", recovery_check(&ppd, ids, 1, 40, 0, NOW + RECOVERY_PAUSE - 1, slots, &price), RECOVERY_WAIT);
    expect("again after 30 days, with an ID of its own", recovery_check(&ppd, ids, 1, 40, 0, NOW + RECOVERY_PAUSE, slots, &price), RECOVERY_OK);
}

static void numbers(void) {
    int p[RECOVERY_MAX];

    expect("a list and a range", recovery_parse(" 1 3, 5-7", 10, p), 5);
    expect("in that order", p[0] == 0 && p[1] == 2 && p[2] == 4 && p[4] == 6, 1);
    expect("twice counts once", recovery_parse("2 1-3", 10, p), 3);
    expect("all", recovery_parse("all", 4, p), 4);
    expect("none", recovery_parse("  ", 4, p), 0);
    expect("past the end", recovery_parse("5", 4, p), -1);
    expect("0", recovery_parse("0", 4, p), -1);
    expect("backwards", recovery_parse("3-1", 4, p), -1);
    expect("a range without an end", recovery_parse("1-", 4, p), -1);
    expect("a huge number", recovery_parse("99999999999999999999", 4, p), -1);
    expect("words", recovery_parse("allow", 4, p), -1);
    expect("a number and a word", recovery_parse("1 sword", 4, p), -1);
}

int main(void) {
    worth();
    keeps();
    list_and_limit();
    refusals();
    numbers();

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
