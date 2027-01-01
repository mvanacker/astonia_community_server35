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
#include "depot.h"
#include "recoveryrule.h"
#include "earrings.h"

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

static int v1_type = 1; // 1: slay demons, 3: find silver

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
        if (n == nr - 1) p[-5] = v1_type, p[-4] = left, p[-3] = level, p[-2] = points, p[-1] = exp;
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
    struct mission_rest rest = {0};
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
    mission_pay(&done, 0, 0, &rest, &r);
    number("pays the exp he was promised", r.exp, 6000);
    number("and the points", r.points, 10);

    b = v1_save(7, 0, 63, 13, 75 * 63, 1);
    m = migrated("version 1, solved but not handed in", &b);
    number("is solved", mission_solved(&m->mis), 1);
    memset(&rest, 0, sizeof(rest));
    mission_pay(&m->mis, 0, 0, &rest, &r);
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

    v1_type = 3;
    b = v1_save(4, 1000, 0, 10, 6000, 0); // 1000 to 2000 per 10 levels: level 30 at least
    m = migrated("version 1, running silver mission", &b);
    number("silver in all", m->mis.count, 6000);
    number("already found", m->mis.done, 5000);
    number("points stay with it", m->military_pts, 1500);
    done = m->mis;
    number("silver from every part still counts", mission_dig(&done, 10, 400) + mission_dig(&done, 80, 600), 1000);
    number("then it is solved", mission_solved(&done), 1);
    memset(&rest, 0, sizeof(rest));
    mission_pay(&done, 0, 0, &rest, &r);
    number("at least the exp he was promised, 1 per unit", r.exp >= 6000, 1);
    number("and the points he was promised", r.points, 10);

    b = v1_save(1, 0, 0, 1, 18, 1);
    m = migrated("version 1, solved silver mission", &b);
    number("is solved", mission_solved(&m->mis), 1);
    memset(&rest, 0, sizeof(rest));
    mission_pay(&m->mis, 0, 0, &rest, &r);
    number("and pays its point", r.points, 1);

    b = v1_save(5, 40000, 0, 25, 40800, 0); // the largest there could be, level 102
    m = migrated("version 1, the largest silver mission", &b);
    number("silver dug", m->mis.done, 800);
    number("counted as the last part", m->mis.level, 80);

    b = v1_save(5, 500, 0, 25, 400, 0);
    m = migrated("version 1, damaged silver mission", &b);
    number("is dropped", m->mis.count, 0);

    v1_type = 2;
    b = v1_save(1, 5, 11, 3, 100, 0);
    m = migrated("version 1, ratling mission", &b);
    number("nobody ever got one, dropped", m->mis.count, 0);
    v1_type = 1;

    b = v1_save(4, 120, 40, 10, 6000, 0);
    b.ppd_len -= 4;
    expect("version 1, data cut off", save_load_check(1, &b), "cut off");
}

// ----- version 2: weapons as the 3.5 server made them -----

static struct item sword_35(int value, int defense) {
    struct item in;

    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_WNRHAND | IF_SWORD;
    strcpy(in.name, "Sword");
    in.mod_index[0] = V_WEAPON, in.mod_value[0] = value;
    in.mod_index[1] = V_DEFENSE, in.mod_value[1] = defense;
    return in;
}

static void is_sword(const char *what, const struct item *in, int points, int need) {
    number(what, in->mod_value[0], points * 20);
    number(what, in->mod_index[1], -V_SWORD);
    number(what, in->mod_value[1], need);
}

static void test_weapons(int version) {
    static struct character c;
    static struct item itm[4];
    static unsigned char ppd[12 + 8 + sizeof(struct depot_ppd) + 8 + sizeof(struct recovery_ppd) + 12];
    static struct depot_ppd depot;
    static struct recovery_ppd recovery;
    struct save_blobs b;
    unsigned char *p = ppd;
    int head[3];

    memset(&c, 0, sizeof(c));
    c.flags = CF_USED | CF_PLAYER | CF_WARRIOR;
    c.item[6] = 1, c.item[30] = 2, c.item[31] = 3, c.citem = 4;

    itm[0] = sword_35(420, -3); // plain, mithril, tier 2
    itm[1] = sword_35(450, -9); // enhanced, mithril, tier 5
    itm[1].mod_index[2] = V_ATTACK, itm[1].mod_value[2] = 12;
    itm[1].quality = 900, itm[1].complexity = 800;
    strcpy(itm[1].name, "Sword of the Lion");
    itm[2] = sword_35(84, 0); // the hardsword, already with its requirement
    itm[2].mod_index[1] = -V_SWORD, itm[2].mod_value[1] = 70;
    memset(itm + 3, 0, sizeof(itm[3])); // no weapon
    itm[3].flags = IF_USED | IF_WNBODY;
    itm[3].mod_index[0] = V_ARMOR, itm[3].mod_value[0] = 200;

    memset(&depot, 0, sizeof(depot));
    depot.gold = 1234;
    depot.itm[MAXDEPOT - 1] = sword_35(496, -19); // steel, tier 10
    memset(&recovery, 0, sizeof(recovery));
    recovery.slot[RECOVERY_MAX - 1].id = 7;
    recovery.slot[RECOVERY_MAX - 1].item = sword_35(404, -1);

    head[0] = DRD_RANK_PPD, head[1] = 4, head[2] = 11; // 12 bytes, and the records after it
    memcpy(p, head, 12), p += 12;
    head[0] = DRD_CHARDEPOT_PPD, head[1] = sizeof(depot);
    memcpy(p, head, 8), memcpy(p + 8, &depot, sizeof(depot)), p += 8 + sizeof(depot);
    head[0] = DRD_RECOVERY_PPD, head[1] = sizeof(recovery);
    memcpy(p, head, 8), memcpy(p + 8, &recovery, sizeof(recovery)), p += 8 + sizeof(recovery);
    head[0] = DRD_FIRSTKILL_PPD, head[1] = 4, head[2] = 456;
    memcpy(p, head, 12), p += 12;

    b = (struct save_blobs){(unsigned char *)&c, sizeof(c), (unsigned char *)itm, sizeof(itm), ppd, p - ppd};
    expect("weapons of an old save", save_load_check(version, &b), NULL);

    is_sword("plain sword", itm, 24, 10);
    is_sword("enhanced sword", itm + 1, 54, 40);
    number("enhanced sword keeps its mod", itm[1].mod_index[2] == V_ATTACK && itm[1].mod_value[2] == 12, 1);
    number("enhanced sword keeps its quality", itm[1].quality == 900 && itm[1].complexity == 800, 1);
    number("enhanced sword keeps its name", strcmp(itm[1].name, "Sword of the Lion"), 0);
    is_sword("hardsword", itm + 2, 84, 70);
    number("armor is untouched", itm[3].mod_value[0], 200);

    memcpy(&depot, ppd + 20, sizeof(depot));
    memcpy(&recovery, ppd + 20 + sizeof(depot) + 8, sizeof(recovery));
    is_sword("sword in the depot", depot.itm + MAXDEPOT - 1, 100, 90);
    number("gold in the depot", depot.gold, 1234);
    is_sword("destroyed sword", &recovery.slot[RECOVERY_MAX - 1].item, 8, 1);
    memcpy(head, p - 12, 12);
    number("the record after is untouched", head[0] == DRD_FIRSTKILL_PPD && head[2] == 456, 1);

    b.ppd_len -= 4;
    expect("weapons, data cut off", save_load_check(2, &b), "cut off");
}

// ----- before version 4 nothing was bound, however much it was enhanced -----

static struct item old_ring(int strength) {
    struct item in;
    int n;

    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_TAKE | IF_WNLRING | IF_BONDTAKE;
    in.ownerID = 4711;
    in.mod_index[0] = V_ATTACK, in.mod_value[0] = strength;
    in.quality = 9000, in.complexity = 8000;
    in.sprite = 77;
    in.bond_account = 1; // whatever may have been in the spare numbers
    in.armory = 5, in.loan = 6;
    for (n = 0; n < (int)(sizeof(in.dummy) / sizeof(in.dummy[0])); n++) in.dummy[n] = 7 + n;
    return in;
}

static void is_free(const char *what, const struct item *got, int strength) {
    struct item want = old_ring(strength);

    want.bond_account = want.armory = want.loan = 0;
    memset(want.dummy, 0, sizeof(want.dummy));
    number(what, memcmp(got, &want, sizeof(want)), 0);
}

static void test_binding(int version) {
    static struct character c;
    static struct item itm[2];
    static unsigned char ppd[8 + sizeof(struct depot_ppd) + 8 + sizeof(struct recovery_ppd) + 12];
    static struct depot_ppd depot;
    static struct recovery_ppd recovery;
    struct save_blobs b;
    unsigned char *p = ppd;
    int head[3];

    memset(&c, 0, sizeof(c));
    c.flags = CF_USED | CF_PLAYER | CF_WARRIOR;
    c.item[0] = 1, c.citem = 2;
    itm[0] = old_ring(12), itm[1] = old_ring(1);
    memset(&depot, 0, sizeof(depot));
    depot.gold = 1234;
    depot.itm[0] = old_ring(3), depot.itm[MAXDEPOT - 1] = old_ring(20);
    memset(&recovery, 0, sizeof(recovery));
    recovery.slot[RECOVERY_MAX - 1].id = 7;
    recovery.slot[RECOVERY_MAX - 1].item = old_ring(9);

    head[0] = DRD_CHARDEPOT_PPD, head[1] = sizeof(depot);
    memcpy(p, head, 8), memcpy(p + 8, &depot, sizeof(depot)), p += 8 + sizeof(depot);
    head[0] = DRD_RECOVERY_PPD, head[1] = sizeof(recovery);
    memcpy(p, head, 8), memcpy(p + 8, &recovery, sizeof(recovery)), p += 8 + sizeof(recovery);
    head[0] = DRD_FIRSTKILL_PPD, head[1] = 4, head[2] = 456;
    memcpy(p, head, 12), p += 12;

    b = (struct save_blobs){(unsigned char *)&c, sizeof(c), (unsigned char *)itm, sizeof(itm), ppd, p - ppd};
    expect("enhanced items of an old save", save_load_check(version, &b), NULL);
    number("no data is lost", b.itm_len == sizeof(itm) && b.ppd_len == p - ppd, 1);
    is_free("a worn +12 is free and else unchanged", itm, 12);
    is_free("what was on the cursor", itm + 1, 1);
    memcpy(&depot, ppd + 8, sizeof(depot));
    memcpy(&recovery, ppd + 8 + sizeof(depot) + 8, sizeof(recovery));
    is_free("the first in the depot", depot.itm, 3);
    is_free("the last in the depot", depot.itm + MAXDEPOT - 1, 20);
    number("gold in the depot", depot.gold, 1234);
    is_free("a destroyed item", &recovery.slot[RECOVERY_MAX - 1].item, 9);
    number("its number", recovery.slot[RECOVERY_MAX - 1].id, 7);
    memcpy(head, p - 12, 12);
    number("the record after is untouched", head[0] == DRD_FIRSTKILL_PPD && head[2] == 456, 1);

    b.ppd_len -= 4;
    expect("cut off", save_load_check(version, &b), "cut off");

    // a save of today keeps its bindings
    itm[0].flags |= IF_BONDACCOUNT, itm[0].bond_account = 42;
    b.ppd_len = 0;
    expect("a save of today", save_load_check(SAVE_VERSION, &b), NULL);
    number("stays bound", (itm[0].flags & IF_BONDACCOUNT) && itm[0].bond_account == 42, 1);
}

// ----- before version 5 earrings were capes -----

static struct item old_cape(const char *description, int strength) {
    struct item in;

    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_TAKE | IF_WNEARRINGS;
    strcpy(in.name, "Cape");
    strcpy(in.description, description);
    in.sprite = 50125;
    in.mod_index[0] = V_ARMOR, in.mod_value[0] = 30;
    in.mod_index[1] = V_ATTACK, in.mod_value[1] = strength;
    in.quality = 9000, in.complexity = 8000;
    in.min_level = 30;
    return in;
}

static void are_earrings(const char *what, const struct item *got, const char *description, int strength) {
    struct item want = old_cape("", strength);

    memset(want.name, 0, sizeof(want.name));
    strcpy(want.name, "Earrings");
    strcpy(want.description, description);
    want.sprite = EARRINGS_SPRITE;
    number(what, !strcmp(got->name, want.name) && !strcmp(got->description, want.description) && got->sprite == want.sprite, 1);
    memcpy(want.name, got->name, sizeof(want.name)); // what follows the text in its place doesn't matter
    memcpy(want.description, got->description, sizeof(want.description));
    number(what, memcmp(got, &want, sizeof(want)), 0);
}

static void test_earrings(int version) {
    static struct character c;
    static struct item itm[3];
    static unsigned char ppd[8 + sizeof(struct depot_ppd) + 8 + sizeof(struct recovery_ppd) + 12];
    static struct depot_ppd depot;
    static struct recovery_ppd recovery;
    struct character was;
    struct save_blobs b;
    unsigned char *p = ppd;
    int head[3];

    memset(&c, 0, sizeof(c));
    c.flags = CF_USED | CF_PLAYER | CF_WARRIOR;
    c.item[WN_EARRINGS] = 1, c.item[30] = 2, c.citem = 3;
    was = c;
    itm[0] = old_cape("Strong Cape of Attack.", 12); // worn
    itm[1] = old_cape("A Cape of Extremely Weak Attack.", 1);
    itm[2] = old_cape("A blue cape.", 0);
    memset(&depot, 0, sizeof(depot));
    depot.gold = 1234;
    depot.itm[0] = old_cape("Cape of Attack.", 3), depot.itm[MAXDEPOT - 1] = old_cape("Cape of Attack.", 20);
    memset(&recovery, 0, sizeof(recovery));
    recovery.slot[0].item = old_cape("Cape of Attack.", 8);
    recovery.slot[RECOVERY_MAX - 1].id = 7;
    recovery.slot[RECOVERY_MAX - 1].item = old_cape("Cape of Attack.", 9);

    head[0] = DRD_CHARDEPOT_PPD, head[1] = sizeof(depot);
    memcpy(p, head, 8), memcpy(p + 8, &depot, sizeof(depot)), p += 8 + sizeof(depot);
    head[0] = DRD_RECOVERY_PPD, head[1] = sizeof(recovery);
    memcpy(p, head, 8), memcpy(p + 8, &recovery, sizeof(recovery)), p += 8 + sizeof(recovery);
    head[0] = DRD_FIRSTKILL_PPD, head[1] = 4, head[2] = 456;
    memcpy(p, head, 12), p += 12;

    b = (struct save_blobs){(unsigned char *)&c, sizeof(c), (unsigned char *)itm, sizeof(itm), ppd, p - ppd};
    expect("capes of an old save", save_load_check(version, &b), NULL);
    number("no data is lost", b.itm_len == sizeof(itm) && b.ppd_len == p - ppd && !memcmp(&c, &was, sizeof(c)), 1);
    are_earrings("the worn cape", itm, "Strong Earrings of Attack.", 12);
    are_earrings("in the backpack", itm + 1, "Earrings of Extremely Weak Attack.", 1);
    are_earrings("on the cursor", itm + 2, "A pair of copper earrings.", 0);
    memcpy(&depot, ppd + 8, sizeof(depot));
    memcpy(&recovery, ppd + 8 + sizeof(depot) + 8, sizeof(recovery));
    are_earrings("the first in the depot", depot.itm, "Earrings of Attack.", 3);
    are_earrings("the last in the depot", depot.itm + MAXDEPOT - 1, "Earrings of Attack.", 20);
    number("an empty place in the depot", depot.itm[1].flags || depot.itm[1].name[0], 0);
    number("gold in the depot", depot.gold, 1234);
    are_earrings("the first destroyed item", &recovery.slot[0].item, "Earrings of Attack.", 8);
    are_earrings("the last destroyed item", &recovery.slot[RECOVERY_MAX - 1].item, "Earrings of Attack.", 9);
    number("its number", recovery.slot[RECOVERY_MAX - 1].id, 7);
    memcpy(head, p - 12, 12);
    number("the record after is untouched", head[0] == DRD_FIRSTKILL_PPD && head[2] == 456, 1);

    b.ppd_len -= 4;
    expect("capes, cut off", save_load_check(version, &b), "cut off");
}

// ----- the Long Tunnel, area 33, is closed -----

static void test_closed_area(void) {
    static struct character c, was;

    number("the tunnel's players belong to the swamp", save_open_area(33), 15);
    number("others stay where they are", save_open_area(3) == 3 && save_open_area(15) == 15 && save_open_area(0) == 0, 1);

    c.tmpa = 33, c.tmpx = 17, c.tmpy = 124, c.resta = 3, c.restx = 167, c.resty = 188, c.exp = 4711;
    save_leave_closed(&c, 33);
    number("saved in the tunnel: in the hut of the swamp", c.tmpa == 15 && c.tmpx == 225 && c.tmpy == 61, 1);
    number("his rest point stays", c.resta == 3 && c.restx == 167 && c.resty == 188, 1);
    number("and his exp", c.exp, 4711);

    c.tmpa = 3, c.tmpx = 17, c.tmpy = 124; // his row and his blob disagree after a crash
    save_leave_closed(&c, 33);
    number("crashed in the tunnel", c.tmpa == 15 && c.tmpx == 225 && c.tmpy == 61, 1);

    c.tmpa = 1, c.tmpx = 126, c.tmpy = 179, c.resta = 33, c.restx = c.resty = 250;
    save_leave_closed(&c, 1);
    number("a rest point in the tunnel moves", c.resta == 15 && c.restx == 225 && c.resty == 61, 1);
    number("but not the character", c.tmpa == 1 && c.tmpx == 126 && c.tmpy == 179, 1);

    was = c;
    save_leave_closed(&c, 1);
    number("nobody else changes", memcmp(&was, &c, sizeof(c)), 0);
}

int main(void) {
    static struct character c;
    static unsigned char itm[SAVE_ITEM_SIZE * (INVENTORYSIZE + 1)];
    unsigned long long newflags = CF_WARRIOR | CF_MALE;
    struct save_blobs b;

    test_closed_area();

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
    test_weapons(1);
    test_weapons(2);
    for (int version = 1; version <= 3; version++) test_binding(version);
    for (int version = 1; version <= 4; version++) test_earrings(version);

    // the newer-version check also applies to new characters
    b = (struct save_blobs){(unsigned char *)&newflags, sizeof(newflags), itm, 8, itm, 24};
    expect("new character, newer version", save_load_check(SAVE_VERSION + 1, &b), "newer");

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
