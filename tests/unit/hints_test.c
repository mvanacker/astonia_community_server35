/*
 * Unit test for src/hints.c and src/macro.c: every hint comes once, only to
 * those it is for, in the right order, short, in the words of our client; and
 * the Macro Daemon leaves newcomers alone.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "hints.h"
#include "macro.h"

static int failures, checks;

static void expect(const char *what, int nr, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s (%d): got %d, want %d\n", what, nr, got, want);
    failures++;
}

static int has(const char *text, const char *word) {
    int len = strlen(word);

    for (; *text; text++) {
        int n;

        for (n = 0; n < len && tolower((unsigned char)text[n]) == word[n]; n++);
        if (n == len) return 1;
    }
    return 0;
}

static int id_of(const struct hints_ppd *p, int level, int hero, unsigned int moments) {
    int nr = hint_pick(p, level, hero, moments);

    return nr < 0 ? -1 : hint[nr].id;
}

static void test_table(void) {
    static const char *not_ours[] = {"f11", "f1", "bottom left", "blue orb", "left-click", "shift and left", "todays", "account", "password", "hand to hand", "--"};
    unsigned int used[2] = {0, 0};
    int n, w, level, hero;

    for (n = 0; n < hints; n++) {
        const char *t = hint[n].text;

        expect("id fits into what is saved", n, hint[n].id >= 0 && hint[n].id < 64, 1);
        expect("id is used once", n, used[hint[n].id / 32] >> hint[n].id % 32 & 1, 0);
        used[hint[n].id / 32] |= 1u << hint[n].id % 32;

        expect("opens the help window", n, t[0] == '#' && isalpha((unsigned char)t[1]), 1);
        expect("is short", n, strlen(t) <= 230, 1);
        expect("only the welcome has a name in it", n, strchr(t, '%') != NULL, hint[n].moment == HN_LOGIN);
        for (w = 0; w < (int)(sizeof(not_ours) / sizeof(not_ours[0])); w++) expect(not_ours[w], n, has(t, not_ours[w]), 0);
        if (has(t, "enhancement") || has(t, "your orb") || has(t, "pentagram") || has(t, "silver")) expect("what belongs to Aston waits", n, hint[n].from >= 8, 1);

        for (level = 1, w = 0; level <= 20; level++)
            for (hero = HINT_FIGHTER; hero <= HINT_MAGE; hero++) {
                struct hints_ppd p = {0};
                int i;

                for (i = 0; i < n; i++) hint_mark(&p, i); // those before it were shown
                w |= hint_pick(&p, level, hero, hint[n].moment) == n;
            }
        expect("somebody can get it", n, w, 1);
    }
}

// Everything at once for a character who rises from level 1 to 20
static void test_once(void) {
    int hero, level, nr, n;

    for (hero = HINT_FIGHTER; hero <= HINT_MAGE; hero++) {
        struct hints_ppd p = {0};
        int count[64] = {0};

        for (level = 1; level <= 20; level++) {
            while ((nr = hint_pick(&p, level, hero, ~0u)) >= 0) {
                count[hint[nr].id]++;
                expect("is for him", nr, !hint[nr].hero || hint[nr].hero == hero, 1);
                expect("not too early", nr, level >= hint[nr].from, 1);
                hint_mark(&p, nr);
                if (count[hint[nr].id] > 1) break;
            }
        }
        for (n = 0; n < hints; n++) expect("once, and only his", n, count[hint[n].id], !hint[n].hero || hint[n].hero == hero);
    }
}

static void test_order(void) {
    struct hints_ppd p = {0};

    expect("nothing to say", 0, id_of(&p, 1, HINT_FIGHTER, 0), -1);
    expect("welcome first", 0, id_of(&p, 1, HINT_FIGHTER, HN_LOGIN | HN_QUEST | HN_QUIET), 0);
    expect("no welcome for the experienced", 0, id_of(&p, 3, HINT_FIGHTER, HN_LOGIN), -1);
    expect("danger before a tip on keys", 0, id_of(&p, 1, HINT_FIGHTER, HN_WOODS | HN_WARCRY | HN_PAIR), 1);
    expect("a mage gets no Warcry", 0, id_of(&p, 1, HINT_MAGE, HN_WARCRY), -1);
    expect("two are no danger later", 0, id_of(&p, HINT_LEVEL_PAIR + 1, HINT_MAGE, HN_PAIR), -1);
    expect("no word from Aston at level 7", 0, id_of(&p, 7, HINT_MAGE, HN_ASTON), -1);
    expect("but at 8", 0, id_of(&p, 8, HINT_MAGE, HN_ASTON), 16);
    p.off = 1;
    expect("off is off", 0, id_of(&p, 1, HINT_FIGHTER, ~0u), -1);
}

static void test_macro(void) {
    struct macro_ppd p = {0};
    int now = 1000000, n;

    for (n = 0; n < MACRO_PLAYED / 2; n++) macro_played(&p, ++now);
    expect("half the time played", 0, p.played, MACRO_PLAYED / 2 - 1);
    now += 60 * 60 * 24;
    macro_played(&p, now);
    expect("a day away doesn't count", 0, p.played, MACRO_PLAYED / 2 - 1);
    expect("too new", 0, macro_may_ask(&p, 60, now), 0);
    for (n = 0; n < MACRO_PLAYED; n++) {
        macro_played(&p, ++now);
        macro_played(&p, now); // more than one look a second
    }
    expect("counts no further", 0, p.played, MACRO_PLAYED);
    expect("level 14", 0, macro_may_ask(&p, 14, now), 0);
    expect("level 15", 0, macro_may_ask(&p, 15, now), 1);
    p.nextcheck = now + 1;
    expect("not before it is time", 0, macro_may_ask(&p, 15, now), 0);

    expect("the first miss is free", 0, macro_miss(&p), 0);
    expect("the second isn't", 0, macro_miss(&p), 1);
    expect("nor the third", 0, macro_miss(&p), 1);
    expect("and his karma is the daemon's business", 0, p.karma, 0);
}

int main(void) {
    test_table();
    test_once();
    test_order();
    test_macro();
    printf("%d checks, %d failed\n", checks, failures);
    return failures > 0;
}
