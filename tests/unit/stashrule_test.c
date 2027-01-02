/*
 * Unit test for src/stashrule.c: what fits into a stash, how many tabs there
 * are, and how 3.5's depot of 120 places becomes one. That nothing is doubled
 * or lost on the way through the database is in exchange_test.c.
 */

#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "depot.h"
#include "stashrule.h"

#undef calloc // the server bans it in favour of xcalloc
#undef free
void *xcalloc(int size, int ID) { return calloc(1, size); }
void xfree(void *ptr) { free(ptr); }
int item_full(const struct item *in) { return in->complexity; } // tool.c has the real one

static int failures = 0, checks = 0;

static void expect(const char *what, long long got, long long want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %lld, want %lld\n", what, got, want);
    failures++;
}

static struct item thing(const char *name, int value) {
    struct item in;

    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_TAKE;
    strcpy(in.name, name);
    in.value = value;
    return in;
}

static void accepts(void) {
    struct item in = thing("Sword", 10);

    expect("a sword goes in", stash_accepts(&in), STASH_YES);
    in.flags |= IF_BONDACCOUNT;
    expect("bound to the account too", stash_accepts(&in), STASH_YES);
    in.flags |= IF_BONDTAKE;
    expect("bound to the character not", stash_accepts(&in), STASH_NO_ITEM);
    in.flags = IF_USED | IF_QUEST;
    expect("nor a quest item", stash_accepts(&in), STASH_NO_ITEM);
    in.flags = IF_USED | IF_NODEPOT;
    expect("nor what may not", stash_accepts(&in), STASH_NO_ITEM);
    in.flags = IF_USED | IF_MONEY;
    expect("gold goes to the bank", stash_accepts(&in), STASH_IS_MONEY);
}

static void tabs(void) {
    struct stash st;
    struct item in = thing("Ring", 1);
    int tab = -1, place = -1, n;

    memset(&st, 0, sizeof(st));
    expect("free tabs", stash_usable(&st), STASH_FREE);
    expect("all shown", stash_shown(&st), STASH_FREE);
    st.bought = 3;
    expect("and bought ones", stash_usable(&st), STASH_FREE + 3);
    stash_set(stash_tab(&st, 6), 59, &in);
    st.bought = 1;
    expect("fewer than before", stash_usable(&st), STASH_FREE + 1);
    expect("what lies beyond stays in sight", stash_shown(&st), 7);
    stash_set(st.tab[6], 59, NULL);
    expect("until it is empty", stash_shown(&st), STASH_FREE + 1);
    st.bought = 1000;
    expect("there is an end", stash_usable(&st), STASH_TABS);
    expect("no tab beyond", stash_tab(&st, STASH_TABS) == NULL && stash_tab(&st, -1) == NULL, 1);

    for (n = 0; n < STASH_SIZE; n++)
        if (n != 7) stash_set(stash_tab(&st, 0), n, &in);
    expect("one place left", stash_room(&st, 0, 0, &tab, &place) && tab == 0 && place == 7, 1);
    stash_set(st.tab[0], 7, &in);
    expect("none", stash_room(&st, 0, 0, &tab, &place), 0);
    expect("but in the next tab", stash_room(&st, 0, 1, &tab, &place) && tab == 1 && place == 0, 1);
    expect("places taken", stash_used(st.tab[0]), STASH_SIZE);
    expect("no tab, nothing in it", stash_used(NULL), 0);
}

static void numbers(void) {
    struct stash_tab tab;
    struct item in = thing("Ring", 1), other = thing("Ring", 2);
    unsigned int nr;

    memset(&tab, 0, sizeof(tab));
    in.carried = 17, in.x = 3;
    stash_set(&tab, 0, &in);
    nr = tab.nr[0];
    in.carried = 18, in.x = 0;
    stash_set(&tab, 1, &in);
    expect("the number doesn't depend on who carried it", tab.nr[1], nr);
    expect("nor on reading it again", stash_number(tab.itm), nr);
    stash_set(&tab, 2, &other);
    expect("another item has another", tab.nr[2] != nr && nr, 1);
    stash_set(&tab, 0, NULL);
    expect("an empty place has none", tab.nr[0], 0);
    stash_sort(&tab);
    expect("sorted by value, numbers go along", tab.itm[0].value == 2 && tab.nr[0] == stash_number(tab.itm) && tab.nr[1] == nr && !tab.nr[2], 1);
}

static void names(void) {
    char to[STASH_NAME + 1];

    stash_name(to, "  Orbs and stones  ", 19);
    expect("blanks around it go", strcmp(to, "Orbs and stones"), 0);
    stash_name(to, "\260c3Red\nline\177", 13);
    expect("no colour codes or line ends", strcmp(to, "c3Redline"), 0);
    stash_name(to, "abcdefghijklmnopqrstuvwxyz", 26);
    expect("cut to its length", strlen(to), STASH_NAME);
    stash_name(to, "abc", 2);
    expect("not read beyond its end", strcmp(to, "ab"), 0);
}

// 3.5's depot, full and with gaps
static void old_depot(void) {
    static struct depot_ppd old;
    struct stash st;
    struct item in = thing("Cup", 5);
    int n;

    for (n = 0; n < MAXDEPOT; n++) {
        if (n % 7 == 3) continue;
        old.itm[n] = thing("Thing", n + 1);
    }
    old.gold = 123456;
    old.payment_tokens = 2;
    old.grave_items = 1;

    memset(&st, 0, sizeof(st));
    expect("all of it has room", stash_from_depot(&st, &old), 0);
    for (n = 0; n < MAXDEPOT; n++) {
        int is = st.tab[n / STASH_SIZE]->itm[n % STASH_SIZE].value;

        if (is != (int)old.itm[n].value) break;
    }
    expect("everything lies where it lay", n, MAXDEPOT);
    expect("in the first two tabs", st.changed, 3);
    expect("gold, tokens and the grave keeper's note", st.gold == 123456 && st.tokens == 2 && st.graves == 1 && st.head, 1);

    // an older server was started in between and made a new one
    memset(&old, 0, sizeof(old));
    old.itm[0] = in;
    old.itm[3] = in;
    old.gold = INT_MAX;
    expect("a second one fits too", stash_from_depot(&st, &old), 0);
    expect("into empty places", st.tab[0]->itm[0].value == 1 && st.tab[0]->itm[3].value == 5 && stash_used(st.tab[0]) + stash_used(st.tab[1]) == MAXDEPOT - 17 + 2, 1);
    expect("gold has an end", st.gold, INT_MAX);

    for (n = 0; n < STASH_TABS * STASH_SIZE; n++) stash_set(stash_tab(&st, n / STASH_SIZE), n % STASH_SIZE, &in);
    expect("what has no room is counted", stash_from_depot(&st, &old), 2);
}

int main(void) {
    accepts();
    tabs();
    numbers();
    names();
    old_depot();
    printf("stash rules: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
