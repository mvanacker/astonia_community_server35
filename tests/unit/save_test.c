/*
 * Unit test for src/save.c: which saved character rows load, and why the
 * others are refused.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "save.h"

static int failures = 0, checks = 0;

static void expect(const char *what, const char *got, const char *want_part) {
    checks++;
    if (!want_part && !got) return;
    if (want_part && got && strstr(got, want_part)) return;
    printf("FAIL %s: got %s, want %s\n", what, got ? got : "OK", want_part ? want_part : "OK");
    failures++;
}

int main(void) {
    static struct character c;
    static unsigned char itm[SAVE_ITEM_SIZE * (INVENTORYSIZE + 1)];
    unsigned long long newflags = CF_WARRIOR | CF_MALE;
    struct save_blobs b;

    // a new character as create_character writes it: flags only
    b = (struct save_blobs){(unsigned char *)&newflags, sizeof(newflags), itm, 8, itm, 24};
    expect("new character", save_load_check(1, &b), NULL);
    b.chr_len = 0;
    expect("empty chr blob", save_load_check(1, &b), NULL);

    // a played character with three items, one of them in the hand
    memset(&c, 0, sizeof(c));
    c.flags = CF_USED | CF_PLAYER | CF_WARRIOR;
    c.item[0] = 5;
    c.item[12] = 7;
    c.citem = 9;
    b = (struct save_blobs){(unsigned char *)&c, sizeof(c), itm, 3 * SAVE_ITEM_SIZE, itm, 0};
    expect("played character", save_load_check(SAVE_VERSION, &b), NULL);

    expect("newer version", save_load_check(SAVE_VERSION + 1, &b), "newer");
    expect("version 0", save_load_check(0, &b), "unknown");

    b.chr_len = sizeof(c) - 4;
    expect("short chr blob", save_load_check(SAVE_VERSION, &b), "wrong size");
    b.chr_len = sizeof(c) + 4;
    expect("long chr blob", save_load_check(SAVE_VERSION, &b), "wrong size");
    b.chr_len = sizeof(c);

    b.itm_len = 2 * SAVE_ITEM_SIZE;
    expect("missing item", save_load_check(SAVE_VERSION, &b), "shorter");
    b.itm_len = 0;
    expect("no item data", save_load_check(SAVE_VERSION, &b), "shorter");

    // the newer-version check also applies to new characters
    b = (struct save_blobs){(unsigned char *)&newflags, sizeof(newflags), itm, 8, itm, 24};
    expect("new character, newer version", save_load_check(SAVE_VERSION + 1, &b), "newer");

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
