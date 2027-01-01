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
    static const unsigned char want[14] = {0x34, 0x02, 0x12, 0x00, 0x2e, 0x27, 0x00, 0x00, 0x78, 0x56, 0x34, 0x12, 3, 20};
    unsigned int s[WORN_SLOTS], bare[WORN_SLOTS] = {0};
    static const short index[5] = {7, 12, -9, 2, 30}, value[5] = {150, 40, 60, 6, 9}, plain[5] = {150, 0, 0, 0, 0};
    unsigned char buf[WORN_WIRE_MAX], p[WORN_SLOTS] = {0};
    unsigned int sig;
    int n, m;

    // head and body: character, mask, then the sprites in slot order
    memset(s, 0, sizeof(s));
    s[1] = 10030;
    s[4] = 0x12345678;
    p[1] = 3;
    p[4] = 20;
    expect("length with two items", worn_encode(buf, 0x0234, s, p), 14);
    expect("payload bytes", memcmp(buf, want, sizeof(want)), 0);

    // an enchant is a change, and only the highest real one counts
    sig = worn_signature(s, p);
    p[4] = 19;
    expect("an enchant counts", worn_signature(s, p) != sig, 1);
    p[4] = 20;
    expect("power of an enchanted vest", worn_power(index, value, 5), 9);
    expect("power of a plain vest", worn_power(index, plain, 5), 0);

    // necklace, earrings and rings are nobody's business
    sig = worn_signature(s, p);
    s[0] = s[2] = s[9] = s[11] = 999;
    expect("hidden slots are not sent", worn_encode(buf, 0x0234, s, p), 14);
    expect("hidden slots do not count as a change", worn_signature(s, p) == sig, 1);

    memset(p, 0, sizeof(p));

    // every visible slot is noticed, alone, by any sprite, and when swapped
    for (n = 0; n < WORN_SLOTS; n++) {
        if (!(WORN_VISIBLE & (1 << n))) continue;
        memset(s, 0, sizeof(s));
        s[n] = 1;
        expect("putting an item on is a change", worn_signature(s, p) != worn_signature(bare, p), 1);
        sig = worn_signature(s, p);
        s[n] = 0x10001;
        expect("a sprite's high half counts", worn_signature(s, p) != sig, 1);
        for (m = 0; m < n; m++) {
            if (!(WORN_VISIBLE & (1 << m))) continue;
            memset(s, 0, sizeof(s));
            s[n] = 1;
            sig = worn_signature(s, p);
            s[n] = 0;
            s[m] = 1;
            expect("the slot counts", worn_signature(s, p) != sig, 1);
        }
    }

    // nothing on is still sent once, so the client knows this is a player
    expect("bare: only the header", worn_encode(buf, 7, bare, p), 4);
    expect("bare: empty mask", buf[2] | buf[3], 0);
    expect("bare: a signature that means 'sent'", worn_signature(bare, p) != 0, 1);

    // all slots filled fit the buffer
    for (n = 0; n < WORN_SLOTS; n++) s[n] = 0xffffffff;
    expect("all slots", worn_encode(buf, 1, s, p), 4 + 8 * 5);

    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
