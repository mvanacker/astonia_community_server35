/*
 * Unit test for src/options.c: what the client is told is what the character
 * has, in the positive sense, only what applies to him, and nothing the client
 * sends can set anything else. The bytes are those of docs/protocol.md.
 */

#include <stdio.h>
#include <string.h>

#include "options.h"

static int failures, checks;

static void expect(const char *what, int nr, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s (%d): got %d, want %d\n", what, nr, got, want);
    failures++;
}

static int value_of(const struct option_state *s, int id) {
    struct option opt[OPT_MAX];
    int n, cnt = option_list(s, opt);

    for (n = 0; n < cnt; n++)
        if (opt[n].id == id) return opt[n].value;
    return -1;
}

int main(void) {
    static const int first[] = {-1, 1, 1, 10, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 1}; // by id, as in docs/protocol.md
    struct option_state new = {0}, s, was;
    struct option opt[OPT_MAX];
    unsigned char buf[1 + OPT_MAX * OPTION_SIZE];
    int id, other, n, cnt, v;

    expect("ids are for good", 0, OPT_MAX, 15);
    expect("the last id", 0, OPT_FOLLOW, 14);

    // without the skills
    for (id = 1; id < OPT_MAX; id++) {
        n = id == OPT_WARCRY || id == OPT_SHIELD || id == OPT_PULSE || id == OPT_AUTOBLESS || id == OPT_AUTOPULSE;
        expect("what he has no skill for is left out", id, value_of(&new, id), n ? -1 : first[id]);
        was = new;
        if (n) expect("and can't be set", id, option_set(&new, id, 1), 0);
        expect("nothing changed", id, memcmp(&was, &new, sizeof(was)), 0);
    }

    new.warcry = new.shield = new.pulse = new.bless = 1;
    cnt = option_list(&new, opt);
    expect("all of them", 0, cnt, OPT_MAX - 1);
    for (n = 0; n < cnt; n++) {
        id = opt[n].id;
        expect("at first", id, opt[n].value, first[id]);
        expect("one number, else switches", id, opt[n].type, id == OPT_MAXLAG ? OPT_NUMBER : OPT_SWITCH);

        // every value there is, and nothing else moves
        for (v = opt[n].low; v <= opt[n].high; v++) {
            s = new;
            expect("set", id, option_set(&s, id, v), 1);
            for (other = 1; other < OPT_MAX; other++) expect("only that one", other, value_of(&s, other), other == id ? v : first[other]);
        }
        s = new;
        expect("too low", id, option_set(&s, id, opt[n].low - 1), 0);
        expect("too high", id, option_set(&s, id, opt[n].high + 1), 0);
        expect("the lowest short", id, option_set(&s, id, -32768), 0);
        expect("the highest", id, option_set(&s, id, 32767), 0);
        expect("nothing changed", id, memcmp(&s, &new, sizeof(s)), 0);
    }
    for (id = 0; id < 256; id++)
        if (id < 1 || id >= OPT_MAX) expect("no such option", id, option_set(&s, id, 1), 0);

    // the commands count the other way
    s = new;
    s.lost.nolife = s.nomove = s.gifts_off = 1;
    expect("/nolife", 0, value_of(&s, OPT_LIFE), 0);
    expect("/nomove", 0, value_of(&s, OPT_FOLLOW), 0);
    expect("/gifts off", 0, value_of(&s, OPT_GIFTS), 0);

    s.lost.maxlag = 20;
    expect("length", 0, option_pack(&s, buf), 1 + 14 * 8);
    expect("count", 0, buf[0], 14);
    expect("gifts first", 0, !memcmp(buf + 1, "\1\0\0\0\0\0\1\0", 8), 1);
    expect("maxlag", 0, !memcmp(buf + 17, "\3\1\24\0\3\0\24\0", 8), 1);

    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
