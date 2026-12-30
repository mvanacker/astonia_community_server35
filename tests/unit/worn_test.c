/*
 * Unit test for src/worn.c: the EXT_SV_WORN payload layout and when a
 * change of gear counts as one.
 */

#include <stdio.h>
#include <string.h>

#include "worn.h"

static int failures = 0, checks = 0;

static void expect(const char *what, long got, long want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %ld, want %ld\n", what, got, want);
    failures++;
}

int main(void) {
    static const unsigned char want[12] = {0x34, 0x02, 0x12, 0x00, 0x2e, 0x27, 0x00, 0x00, 0x78, 0x56, 0x34, 0x12};
    unsigned int s[WORN_SLOTS], bare[WORN_SLOTS] = {0};
    unsigned char buf[WORN_WIRE_MAX];
    unsigned int sig;
    int n, m;

    // head and body: character, mask, then the sprites in slot order
    memset(s, 0, sizeof(s));
    s[1] = 10030;
    s[4] = 0x12345678;
    expect("length with two items", worn_encode(buf, 0x0234, s), 12);
    expect("payload bytes", memcmp(buf, want, sizeof(want)), 0);

    // necklace and rings are nobody's business
    sig = worn_signature(s);
    s[0] = s[9] = s[11] = 999;
    expect("hidden slots are not sent", worn_encode(buf, 0x0234, s), 12);
    expect("hidden slots do not count as a change", worn_signature(s) == sig, 1);

    // every visible slot is noticed, alone, by any sprite, and when swapped
    for (n = 0; n < WORN_SLOTS; n++) {
        if (!(WORN_VISIBLE & (1 << n))) continue;
        memset(s, 0, sizeof(s));
        s[n] = 1;
        expect("putting an item on is a change", worn_signature(s) != worn_signature(bare), 1);
        sig = worn_signature(s);
        s[n] = 0x10001;
        expect("a sprite's high half counts", worn_signature(s) != sig, 1);
        for (m = 0; m < n; m++) {
            if (!(WORN_VISIBLE & (1 << m))) continue;
            memset(s, 0, sizeof(s));
            s[n] = 1;
            sig = worn_signature(s);
            s[n] = 0;
            s[m] = 1;
            expect("the slot counts", worn_signature(s) != sig, 1);
        }
    }

    // nothing on is still sent once, so the client knows this is a player
    expect("bare: only the header", worn_encode(buf, 7, bare), 4);
    expect("bare: empty mask", buf[2] | buf[3], 0);
    expect("bare: a signature that means 'sent'", worn_signature(bare) != 0, 1);

    // all slots filled fit the buffer
    for (n = 0; n < WORN_SLOTS; n++) s[n] = 0xffffffff;
    expect("all slots", worn_encode(buf, 1, s), 4 + 9 * 4);

    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
