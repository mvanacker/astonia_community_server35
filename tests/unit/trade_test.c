/*
 * Unit test for src/traderule.c: what may be offered, when somebody may accept,
 * what a change does, and the numbers of room and gold.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "traderule.h"

static int failures = 0, checks = 0;

static void expect(const char *what, long long got, long long want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %lld, want %lld\n", what, got, want);
    failures++;
}

static struct item thing(int nr) {
    struct item in;

    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_TAKE;
    snprintf(in.name, sizeof(in.name), "Thing %d", nr);
    in.serial = 100 + nr;
    in.value = nr;
    return in;
}

static void items(void) {
    static const struct {
        const char *what;
        unsigned long long set, clear;
    } no[] = {
        {"money", IF_MONEY, 0}, {"bound to the account", IF_BONDACCOUNT, 0}, {"bound, taking", IF_BONDTAKE, 0}, {"bound, wearing", IF_BONDWEAR, 0}, {"quest item", IF_QUEST, 0}, {"labyrinth", IF_LABITEM, 0}, {"not to be dropped", IF_NODROP, 0}, {"in the void", IF_VOID, 0}, {"fixed to the ground", 0, IF_TAKE}, {"a free number", 0, IF_USED}};
    struct item in = thing(1), copy;
    int n;

    expect("a thing may be offered", trade_item_refused(&in) == NULL, 1);
    for (n = 0; n < (int)(sizeof(no) / sizeof(no[0])); n++) {
        in = thing(1);
        in.flags = (in.flags | no[n].set) & ~no[n].clear;
        expect(no[n].what, trade_item_refused(&in) != NULL, 1);
    }
    in = thing(1);
    in.armory = 5;
    expect("borrowed", trade_item_refused(&in) != NULL, 1);
    in = thing(1);
    in.content = 5;
    expect("with something in it", trade_item_refused(&in) != NULL, 1);

    in = thing(1);
    trade_item_copy(&copy, &in);
    in.flags |= IF_FORCEUPDATE;
    in.next = &in;
    expect("what only concerns the client or the free list is no change", trade_item_same(&copy, &in), 1);
    in.drdata[7]++;
    expect("any other byte is", trade_item_same(&copy, &in), 0);
    in = thing(1);
    in.mod_value[2] = 1;
    expect("a bonus is", trade_item_same(&copy, &in), 0);
}

static void accepting(void) {
    struct trade t;
    struct item a = thing(1), b = thing(2);
    int now = 1000;

    trade_begin(&t, now);
    expect("nothing for nothing", trade_may(&t, 0, TRADE_OFFER, t.rev, now), 0);
    expect("offered", trade_put(&t, 0, 30, 11, &a, now), TRADE_DONE);
    expect("the same place again", trade_put(&t, 0, 30, 11, &a, now), TRADE_NOTHING);
    expect("the same item from elsewhere", trade_put(&t, 0, 31, 11, &a, now), TRADE_NOTHING);
    expect("one item", trade_count(&t, 0), 1);
    expect("locked for 3 s", trade_may(&t, 1, TRADE_OFFER, t.rev, now + 3 * 24 - 1), 0);
    now += 3 * 24;
    expect("then not", trade_may(&t, 1, TRADE_OFFER, t.rev, now), 1);
    expect("another revision", trade_may(&t, 1, TRADE_OFFER, t.rev - 1, now), 0);
    expect("the other screen", trade_may(&t, 1, TRADE_SURE, t.rev, now), 0);
    expect("one accepted", trade_yes(&t, 1, now), 0);
    expect("not twice", trade_may(&t, 1, TRADE_OFFER, t.rev, now), 0);

    expect("the other adds something", trade_put(&t, 0, 31, 12, &b, now), TRADE_DONE);
    expect("so nobody has accepted", t.side[0].ok + t.side[1].ok, 0);
    expect("adding is no warning", trade_flags(&t, 1), TRADE_F_GIVES_NOTHING);
    expect("and for him who gives", trade_flags(&t, 0), TRADE_F_GETS_NOTHING);
    expect("marked", t.side[0].place[1].marked, now + 240);

    now += 100;
    trade_yes(&t, 0, now);
    expect("both", trade_yes(&t, 1, now), 1);
    expect("the second screen", t.stage, TRADE_SURE);
    expect("nobody has confirmed", t.side[0].ok + t.side[1].ok, 0);
    expect("locked there too", trade_may(&t, 0, TRADE_SURE, t.rev, now + 71), 0);
    expect("no offer", trade_put(&t, 1, 40, 13, &a, now), TRADE_NOT_NOW);
    expect("nothing taken back", trade_take(&t, 0, 30, now), TRADE_NOT_NOW);
    expect("no gold", trade_gold(&t, 0, 5, 100, now), TRADE_NOT_NOW);
    expect("still two", trade_count(&t, 0), 2);

    now += 100;
    expect("one confirms", trade_yes(&t, 0, now), 0);
    trade_back(&t, now);
    expect("back", t.stage, TRADE_OFFER);
    expect("nobody has accepted there", t.side[0].ok + t.side[1].ok, 0);
    expect("nothing changed yet", trade_flags(&t, 1), TRADE_F_GIVES_NOTHING);
    expect("taken back", trade_take(&t, 0, 31, now), TRADE_DONE);
    expect("warned twice", trade_flags(&t, 1), TRADE_F_GIVES_NOTHING | TRADE_F_TOOK_BACK | TRADE_F_CHANGED);
    expect("the empty place is marked", t.side[0].place[1].marked, now + 240);
    now += 100;
    trade_yes(&t, 0, now);
    trade_yes(&t, 1, now);
    expect("the warning stays on the second screen", trade_flags(&t, 1), TRADE_F_GIVES_NOTHING | TRADE_F_TOOK_BACK | TRADE_F_CHANGED);
    now += 100;
    trade_yes(&t, 1, now);
    expect("both confirmed", trade_yes(&t, 0, now), 1);
}

static void looking(void) {
    struct trade t;
    struct item a = thing(1), b = thing(2);
    int now = 1000;

    trade_begin(&t, now);
    trade_put(&t, 0, 30, 11, &a, now);
    trade_gold(&t, 1, 500, 500, now);
    now += 100;
    trade_yes(&t, 0, now);
    trade_yes(&t, 1, now);
    expect("unchanged", trade_look(&t, 0, 0, 11, &a, now) + trade_look(&t, 0, 1, 0, &a, now) + trade_look_gold(&t, 1, 500, now), 0);
    a.mod_value[0] = 5;
    expect("its content", trade_look(&t, 0, 0, 11, &a, now), 1);
    expect("back to the first screen", t.stage, TRADE_OFFER);
    expect("still on offer as it is now", t.side[0].place[0].copy.mod_value[0], 5);
    expect("and warned", trade_flags(&t, 1) & (TRADE_F_TOOK_BACK | TRADE_F_CHANGED), TRADE_F_TOOK_BACK | TRADE_F_CHANGED);
    a.serial++;
    expect("the number used for something else", trade_look(&t, 0, 0, 11, &a, now), 1);
    expect("is off the table", trade_count(&t, 0), 0);
    trade_put(&t, 0, 30, 11, &a, now);
    expect("another item there", trade_look(&t, 0, 0, 12, &b, now), 1);
    expect("gone", trade_count(&t, 0), 0);
    trade_put(&t, 0, 30, 11, &a, now);
    a.flags |= IF_BONDACCOUNT;
    trade_look(&t, 0, 0, 11, &a, now);
    expect("bound in the meantime", trade_count(&t, 0), 0);
    expect("less gold", trade_look_gold(&t, 1, 300, now), 1);
    expect("so much is left", t.side[1].gold, 300);
}

static void numbers(void) {
    struct trade t;
    struct item in = thing(1);
    int n;

    trade_begin(&t, 0);
    for (n = 0; n < TRADE_PLACES; n++) expect("room for 12", trade_put(&t, 0, 30 + n, 50 + n, &in, 0), TRADE_DONE);
    expect("not for 13", trade_put(&t, 0, 60, 80, &in, 0), TRADE_FULL);
    expect("more than he has", trade_gold(&t, 1, 501, 500, 0), TRADE_TOO_MUCH);
    expect("a negative number is a huge one", trade_gold(&t, 1, (unsigned int)-1, 500, 0), TRADE_TOO_MUCH);
    expect("also with a full purse", trade_gold(&t, 1, (unsigned int)-1, (unsigned int)-1, 0), TRADE_TOO_MUCH);
    expect("all he has", trade_gold(&t, 1, 500, 500, 0), TRADE_DONE);
    expect("the same", trade_gold(&t, 1, 500, 500, 0), TRADE_NOTHING);
    expect("none", trade_gold(&t, 1, 0, 500, 0), TRADE_DONE);

    expect("a full backpack, one for one", trade_room(0, 1, 1), 1);
    expect("a full backpack, two for one", trade_room(0, 1, 2), 0);
    expect("gold", trade_gold_fits(100, 50, 70), 1);
    expect("more than he has", trade_gold_fits(100, 101, 500), 0);
    expect("to the limit", trade_gold_fits(1000000000, 0, 1000000000), 1);
    expect("over it", trade_gold_fits(1000000000, 0, 1000000001), 0);
    expect("who has too much may still give", trade_gold_fits(3000000000u, 100, 50), 1);
    expect("but not get", trade_gold_fits(3000000000u, 0, 1), 0);
}

int main(void) {
    items();
    accepting();
    looking();
    numbers();
    printf("trade rules: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
