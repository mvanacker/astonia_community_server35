/*
 * Unit test for src/save.c: which saved character rows load, and why the
 * others are refused.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "save.h"
#include "drdata.h"
#include "military.h"

static int failures = 0, checks = 0;

static void expect(const char *what, const char *got, const char *want_part) {
    checks++;
    if (!want_part && !got) return;
    if (want_part && got && strstr(got, want_part)) return;
    printf("FAIL %s: got %s, want %s\n", what, got ? got : "OK", want_part ? want_part : "OK");
    failures++;
}

static void number(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

// ----- version 1: the governor's mission as the 3.5 server saved it -----

enum { V1_SIZE = 172 }; // master_state, points, exp given, mission_yday, 7 missions of 5 ints, took, took_yday, solved, solved_yday

static struct save_blobs v1_save(int nr, int left, int level, int points, int exp, int solved) {
    static struct character c;
    static int ppd[100];
    int *p = ppd, n;

    memset(&c, 0, sizeof(c));
    c.flags = CF_USED | CF_PLAYER | CF_WARRIOR;

    *p++ = DRD_RANK_PPD, *p++ = 4, *p++ = 11; // a record before it
    *p++ = DRD_MILITARY_PPD, *p++ = V1_SIZE;
    *p++ = 2, *p++ = 1500, *p++ = 77777, *p++ = 200;
    for (n = 0; n < 7; n++) {
        *p++ = 1, *p++ = 100 + n, *p++ = 60 + n, *p++ = 7 + n, *p++ = (100 + n) * (60 + n);
        if (n == nr - 1) p[-4] = left, p[-3] = level, p[-2] = points, p[-1] = exp;
    }
    *p++ = nr, *p++ = 200, *p++ = solved, *p++ = 199;
    *p++ = DRD_FIRSTKILL_PPD, *p++ = 8, *p++ = 123, *p++ = 456; // and one after it

    return (struct save_blobs){(unsigned char *)&c, sizeof(c), NULL, 0, (unsigned char *)ppd, (p - ppd) * 4};
}

static const struct military_ppd *migrated(const char *what, struct save_blobs *b) {
    int *p = (int *)b->ppd, size = sizeof(struct military_ppd) / 4;

    expect(what, save_load_check(1, b), NULL);
    number("the record before is untouched", p[0] == DRD_RANK_PPD && p[1] == 4 && p[2] == 11, 1);
    number("mission record: ID", p[3], DRD_MILITARY_PPD);
    number("mission record: size", p[4], sizeof(struct military_ppd));
    p += 5 + size;
    number("the record after has moved up", p[0] == DRD_FIRSTKILL_PPD && p[1] == 8 && p[2] == 123 && p[3] == 456, 1);
    number("nothing is left over", b->ppd_len, (5 + size + 4) * 4);
    return (struct military_ppd *)(b->ppd + 20);
}

static void test_missions(void) {
    const struct military_ppd *m;
    struct save_blobs b;
    int points_rest = 0, pay_rest = 0;
    struct mission_reward r;
    struct mission done;

    b = v1_save(4, 120, 40, 10, 150 * 40, 0);
    m = migrated("version 1, running mission", &b);
    number("points", m->military_pts, 1500);
    number("exp given", m->normal_exp, 77777);
    number("demons in all", m->mis.count, 150);
    number("already slain", m->mis.done, 30);
    number("demon level", m->mis.level, 40);
    done = m->mis;
    done.done = done.count;
    mission_pay(&done, 0, &points_rest, &pay_rest, &r);
    number("pays the exp he was promised", r.exp, 6000);
    number("and the points", r.points, 10);

    b = v1_save(7, 0, 63, 13, 75 * 63, 1);
    m = migrated("version 1, solved but not handed in", &b);
    number("is solved", mission_solved(&m->mis), 1);
    points_rest = pay_rest = 0;
    mission_pay(&m->mis, 0, &points_rest, &pay_rest, &r);
    number("exp of a short insane one", r.exp, 4725);
    number("points of a short insane one", r.points, 13);

    b = v1_save(0, 0, 0, 0, 0, 0);
    m = migrated("version 1, no mission", &b);
    number("no mission", m->mis.count, 0);
    number("points without a mission", m->military_pts, 1500);

    b = v1_save(2, 120, 0, 8, 150, 0);
    m = migrated("version 1, damaged mission", &b);
    number("a damaged mission is dropped", m->mis.count, 0);
    number("the points stay", m->military_pts, 1500);

    b = v1_save(4, 120, 40, 10, 6000, 0);
    b.ppd_len -= 4;
    expect("version 1, data cut off", save_load_check(1, &b), "cut off");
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

    test_missions();

    // the newer-version check also applies to new characters
    b = (struct save_blobs){(unsigned char *)&newflags, sizeof(newflags), itm, 8, itm, 24};
    expect("new character, newer version", save_load_check(SAVE_VERSION + 1, &b), "newer");

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
