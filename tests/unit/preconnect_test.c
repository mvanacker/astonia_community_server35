/*
 * Unit test for src/preconnect_logic.c: which exit is hinted, pass checks,
 * and the EXT_SV_AREA payload layout (docs/protocol.md, "Area pre-connect").
 */

#include <stdio.h>
#include <string.h>

#include "preconnect_logic.h"

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

static struct pc_exit door(int x, int y, int area) {
    struct pc_exit e;

    memset(&e, 0, sizeof(e));
    e.x = x;
    e.y = y;
    e.area = area;
    e.tx = 100;
    e.ty = 200;
    return e;
}

static void test_pick(void) {
    struct pc_exit ex[4];
    struct pc_who w = {50, 50, 10, 0, 0};

    ex[0] = door(50 + PC_RADIUS, 50, 3); // east, exactly at the radius: inside
    ex[1] = door(55, 55, 4); // 5 tiles diagonal
    ex[2] = door(50, 50 - PC_RADIUS - 1, 5); // north, one past the radius: outside
    ex[3] = door(45, 50, 6); // 5 tiles west, ties with ex[1]

    expect("nearest exit wins, first on a tie", pc_pick_exit(ex, 4, &w, PC_RADIUS), 1);
    expect("exit exactly at the radius", pc_pick_exit(ex, 1, &w, PC_RADIUS), 0);
    expect("exit beyond the radius", pc_pick_exit(ex + 2, 1, &w, PC_RADIUS), -1);
    expect("no exits", pc_pick_exit(ex, 0, &w, PC_RADIUS), -1);

    // a closer exit the player may not pass is skipped for one it may
    ex[1].min_level = 20;
    ex[3].max_level = 5;
    expect("exits the player is too low or too high for are skipped", pc_pick_exit(ex, 4, &w, PC_RADIUS), 0);
    w.level = 20;
    expect("level 20 may use the min-level 20 exit", pc_pick_exit(ex, 4, &w, PC_RADIUS), 1);

    // standing on the exit
    w.x = 50 + PC_RADIUS;
    w.y = 50;
    expect("standing on the exit", pc_pick_exit(ex, 4, &w, PC_RADIUS), 0);
}

static void test_may_pass(void) {
    struct pc_exit e = door(1, 1, 3);
    struct pc_who w = {1, 1, 30, 0, 0};

    expect("plain exit", pc_may_pass(&e, &w), 1);
    e.archonly = 1;
    expect("arch-only exit, no arch", pc_may_pass(&e, &w), 0);
    w.arch = 1;
    expect("arch-only exit, arch", pc_may_pass(&e, &w), 1);
    e.archonly = 0;
    e.branonly = 1;
    expect("Brannington exit, arch who never saw the transport", pc_may_pass(&e, &w), 0);
    w.bran = 1;
    expect("Brannington exit, arch who saw it", pc_may_pass(&e, &w), 1);
    w.arch = 0;
    expect("Brannington exit, saw it but no arch", pc_may_pass(&e, &w), 0);
    e.branonly = 0;
    e.max_level = 30;
    expect("max level 30 at level 30", pc_may_pass(&e, &w), 1);
    w.level = 31;
    expect("max level 30 at level 31", pc_may_pass(&e, &w), 0);
}

static void test_pass(void) {
    struct pc_pass row;
    unsigned char rnd[PC_PASS_LEN];
    char pass[PC_PASS_LEN + 1];
    int n;
    const unsigned int ip = 0x0100007f;

    memset(&row, 0, sizeof(row));
    strcpy(row.name, "Godtest");
    row.to_area = 3;
    row.to_mirror = 1;
    row.ip = ip;
    row.expires = 1000;

    expect("good pass", pc_check_pass(&row, "Godtest", ip, 3, 1, 990), PC_OK);
    expect("name is case-insensitive", pc_check_pass(&row, "godtest", ip, 3, 1, 990), PC_OK);
    expect("still good at its last second", pc_check_pass(&row, "Godtest", ip, 3, 1, 1000), PC_OK);
    expect("unknown pass", pc_check_pass(NULL, "Godtest", ip, 3, 1, 990), PC_BAD_UNKNOWN);
    expect("expired", pc_check_pass(&row, "Godtest", ip, 3, 1, 1001), PC_BAD_EXPIRED);
    expect("other area", pc_check_pass(&row, "Godtest", ip, 4, 1, 990), PC_BAD_AREA);
    expect("other mirror", pc_check_pass(&row, "Godtest", ip, 3, 2, 990), PC_BAD_AREA);
    expect("other character", pc_check_pass(&row, "Smoketest", ip, 3, 1, 990), PC_BAD_NAME);
    expect("other address", pc_check_pass(&row, "Godtest", ip + 1, 3, 1, 990), PC_BAD_IP);
    row.used = 1;
    expect("used before", pc_check_pass(&row, "Godtest", ip, 3, 1, 990), PC_BAD_USED);

    for (n = 0; n < PC_PASS_LEN; n++) rnd[n] = (unsigned char)(n * 37 + 255);
    pc_make_pass(rnd, pass);
    expect("a made pass is well-formed", pc_pass_wellformed(pass, (int)strlen(pass)), 1);
    expect("too short", pc_pass_wellformed("abc", 3), 0);
    expect("upper case is not allowed", pc_pass_wellformed("ABCDEFGHIJKLMNOP", 16), 0);
    expect("quote is not allowed", pc_pass_wellformed("abcdefghijklmno'", 16), 0);
    expect("letters and digits", pc_pass_wellformed("abc123def456ghi7", 16), 1);
}

static void test_payloads(void) {
    unsigned char buf[64];
    static const unsigned char want_hint[PC_HINT_LEN] = {
        1, 0x78, 0x56, 0x34, 0x12, // kind, id
        3, 0, 1, 0, // area, mirror
        0x7f, 0, 0, 1, 0xc1, 0x6b, // server, port 27585
        0xf9, 0, 0xf1, 0, // x 249, y 241
        'a', 'b', 'c', '1', '2', '3', 'd', 'e', 'f', '4', '5', '6', 'g', 'h', 'i', '7',
        0xfd, 0, 0xf1, 0, // exit x 253, y 241
        0x09, 0xff, 0x22, 0xff, // seam offset -247, -222
        3, // paired, with a box
        0xfb, 0, 0xed, 0, 0xfd, 0, 0xf5, 0, 2}; // the passage 251,237 to 253,245 on the east border
    static const struct pc_box box = {251, 237, 253, 245};
    static const unsigned char pos[] = {PC_CL_POS, 0xf6, 0xff, 0x16, 0}; // -10,22
    int x = 0, y = 0;
    static const unsigned char want_depart[PC_DEPART_LEN] = {3, 7, 0, 0, 0, 4, 0, 0x16, 0, 3}; // id 7, arrival 4,22, dir 3
    static const unsigned char want_cancel[PC_CANCEL_LEN] = {2, 7, 0, 0, 0};
    static const unsigned char want_viewer[PC_VIEWER_LEN] = {4, 0xf9, 0, 0xf1, 0};

    expect("hint length", pc_encode_hint(buf, 0x12345678, 3, 1, 0x0100007f, 27585, 249, 241, "abc123def456ghi7", 253, 241, -247, -222, PC_HINT_PAIRED | PC_HINT_BOX, &box, PC_SIDE_E), PC_HINT_LEN);
    expect("hint bytes", memcmp(buf, want_hint, PC_HINT_LEN), 0);
    expect("cancel length", pc_encode_id(buf, PC_KIND_CANCEL, 7), PC_CANCEL_LEN);
    expect("cancel bytes", memcmp(buf, want_cancel, PC_CANCEL_LEN), 0);
    expect("depart length", pc_encode_depart(buf, 7, 4, 22, 3), PC_DEPART_LEN);
    expect("depart bytes", memcmp(buf, want_depart, PC_DEPART_LEN), 0);
    expect("viewer length", pc_encode_viewer(buf, 249, 241), PC_VIEWER_LEN);
    expect("viewer bytes", memcmp(buf, want_viewer, PC_VIEWER_LEN), 0);
    expect("a position is read, beyond the map too", pc_decode_pos(pos, 5, &x, &y) && x == -10 && y == 22, 1);
    expect("a cut one isn't", pc_decode_pos(pos, 4, &x, &y), 0);
    expect("nor another kind", pc_decode_pos(pos + 1, 5, &x, &y), 0);
}

static void add_block(struct pc_exit *ex, int *n, int x0, int y0, int x1, int y1, int area, int tx, int ty) {
    int x, y;

    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) {
            ex[*n] = door(x, y, area);
            ex[*n].tx = tx;
            ex[*n].ty = ty;
            (*n)++;
        }
}

static int to_links(const struct pc_exit *ex, int n, int area, struct pc_link *l) {
    int i;

    for (i = 0; i < n; i++) {
        l[i].area = area;
        l[i].x = ex[i].x;
        l[i].y = ex[i].y;
        l[i].to_area = ex[i].area;
        l[i].tx = ex[i].tx;
        l[i].ty = ex[i].ty;
        l[i].side = ex[i].side;
    }
    return n;
}

// The real Aston (3) / Cameron (1) passage: Aston's east edge has a 3x9
// block of traps to Cameron 7,23; Cameron's west edge a 3x6 block to
// Aston 249,241.
static void test_pairing(void) {
    static struct pc_exit aston[64], cameron[64];
    static struct pc_link la[64], lc[64];
    int na = 0, nc = 0, i, x, y;

    add_block(aston, &na, 251, 237, 253, 245, 1, 7, 23);
    aston[na] = door(100, 100, 12); // a door inland: never paired
    aston[na].tx = 238;
    aston[na++].ty = 243;
    add_block(cameron, &nc, 2, 21, 4, 26, 3, 249, 241);
    pc_group_exits(aston, na);
    pc_group_exits(cameron, nc);
    expect("one passage, one group", aston[na - 2].group, 0);
    expect("the inland door is its own group", aston[na - 1].group, na - 1);

    to_links(aston, na, 3, la);
    to_links(cameron, nc, 1, lc);
    expect("no links yet: nothing paired", pc_pair_exits(aston, na, 3, lc, 0), 0);
    expect("Aston pairs its 27 edge traps", pc_pair_exits(aston, na, 3, lc, nc), 27);
    expect("Cameron pairs its 18 edge traps", pc_pair_exits(cameron, nc, 1, la, na), 18);
    expect("the inland door stays unpaired", aston[na - 1].paired, 0);

    // inner edges meet (Aston x 251, Cameron x 4), middles line up (y 241, 23)
    expect("Aston to Cameron dx", aston[0].dx, -247);
    expect("Aston to Cameron dy", aston[0].dy, -218);
    expect("Cameron to Aston dx (the same seam, reversed)", cameron[0].dx, 247);
    expect("Cameron to Aston dy", cameron[0].dy, 218);
    for (i = 0; i < nc; i++) {
        expect("every trap of a passage has the same offset", cameron[i].dx == 247 && cameron[i].dy == 218, 1);
    }

    pc_arrival(aston + 4, &x, &y); // 252,238
    expect("arrival is the mirrored spot x", x, 5);
    expect("arrival is the mirrored spot y", y, 20);
    pc_arrival(aston + na - 1, &x, &y);
    expect("unpaired exits keep their arrival", x == 238 && y == 243, 1);

    // links from another area or to another area are ignored
    for (i = 0; i < nc; i++) lc[i].area = 5;
    expect("passages of a third area don't pair", pc_pair_exits(aston, na, 3, lc, nc), 0);
    to_links(cameron, nc, 1, lc);

    // arrival too far from the other passage: no pair
    for (i = 0; i < nc; i++) lc[i].tx = 249 - 10;
    expect("an arrival far from our exits doesn't pair", pc_pair_exits(aston, na, 3, lc, nc), 0);
    to_links(cameron, nc, 1, lc);

    // same borders (east meets east): no pair
    for (i = 0; i < nc; i++) lc[i].x += 248;
    expect("passages on the same border don't pair", pc_pair_exits(aston, na, 3, lc, nc), 0);
}

// Two areas that meet inland: Aston's road to the swamp.
static void test_inland(void) {
    static struct pc_exit aston[8], swamp[8];
    static struct pc_link la[8], ls[8];
    struct pc_who w = {198, 95, 10, 0, 0};
    struct pc_box b;
    int na = 0, ns = 0, i;

    add_block(aston, &na, 194, 85, 197, 85, 15, 249, 249);
    add_block(swamp, &ns, 251, 253, 254, 253, 3, 198, 87);
    pc_group_exits(aston, na);
    pc_group_exits(swamp, ns);
    to_links(aston, na, 3, la);
    to_links(swamp, ns, 15, ls);
    expect("inland and nothing said: no pair", pc_pair_exits(aston, na, 3, ls, ns), 0);
    expect("nor from the other side", pc_pair_exits(swamp, ns, 15, la, na), 0);

    for (i = 0; i < na; i++) aston[i].side = PC_SIDE_N;
    to_links(aston, na, 3, la);
    expect("in the corner of the map the east border is nearer", pc_pair_exits(aston, na, 3, ls, ns), 0);
    for (i = 0; i < ns; i++) swamp[i].side = PC_SIDE_S;
    to_links(swamp, ns, 15, ls);
    expect("a side makes it one", pc_pair_exits(aston, na, 3, ls, ns), 4);
    expect("and for the swamp", pc_pair_exits(swamp, ns, 15, la, na), 4);
    expect("one offset", aston[0].dx == 57 && aston[0].dy == 168 && swamp[0].dx == -57 && swamp[0].dy == -168, 1);
    expect("the side goes into the hint", pc_passage(aston, na, 0, &b), PC_SIDE_N);

    expect("the road is hinted", pc_pick_hint(aston, na, &w) >= 0, 1);
    w.y = 85;
    expect("on the passage too", pc_pick_hint(aston, na, &w) >= 0, 1);
    w.x = 192;
    w.y = 50;
    i = pc_pick_hint(aston, na, &w);
    expect("not in the field the swamp would cover", i, -1);
    w.x = 230;
    w.y = 250;
    expect("a border passage has no such land", pc_pick_hint(swamp, ns, &w) >= 0, 1);

    for (i = 0; i < na; i++) aston[i].side = PC_SIDE_S;
    expect("both in the south: no pair", pc_pair_exits(aston, na, 3, ls, ns), 0);
}

// Which exit is hinted when there is a border nearby, and what a view across it shows.
static void test_seam_view(void) {
    static struct pc_exit ex[64], other[64];
    static struct pc_link l[64];
    struct pc_who w = {48, 23, 10, 0, 0};
    struct pc_box b;
    int n = 0, no = 0, x, y, i, seam;

    add_block(ex, &n, 2, 21, 4, 26, 3, 249, 241);
    ex[n] = door(30, 23, 2);
    seam = n++;
    add_block(other, &no, 251, 237, 253, 245, 1, 7, 23);
    pc_group_exits(ex, n);
    to_links(other, no, 3, l);
    expect("18 paired", pc_pair_exits(ex, n, 1, l, no), 18);

    i = pc_pick_hint(ex, n, &w);
    expect("the border is hinted before the 40 tile view reaches it, past a nearer door", i >= 0 && ex[i].paired, 1);
    w.x = 51;
    expect("not from further than that: the door", pc_pick_hint(ex, n, &w), seam);
    w.x = 34;
    expect("standing at the door it is the door", pc_pick_hint(ex, n, &w), seam);
    w.x = 7;
    i = pc_pick_hint(ex, n, &w);
    expect("at the border the nearest tile of it", ex[i].x, 4);
    w.x = 48;
    w.y = 90;
    expect("nothing far from both", pc_pick_hint(ex, n, &w), -1);

    expect("the passage lies west", pc_passage(ex, n, 5, &b), PC_SIDE_W);
    expect("and has its box", b.x0 == 2 && b.y0 == 21 && b.x1 == 4 && b.y1 == 26, 1);

    pc_eye(&b, 40, 23, &x, &y);
    expect("coming from inland the eye is at the first tile he can cross on", x == 4 && y == 23, 1);
    pc_eye(&b, 40, 90, &x, &y);
    expect("beside the passage at its end", x == 4 && y == 26, 1);
    pc_eye(&b, -200, -200, &x, &y);
    expect("never further in than the passage", x == 2 && y == 21, 1);

    expect("no torch, no light", pc_torch(0, 4, 23, 4, 23, 4, 23), 0);
    expect("his own tile", pc_torch(100, 4, 23, 4, 23, 4, 23), 100);
    expect("falls off like any light", pc_torch(100, 4, 23, 4, 23, 1, 23), 10);
    expect("from further away less", pc_torch(100, 8, 23, 4, 23, 1, 23), 2);
    expect("claiming to be deep inside lights no more than from the passage", pc_torch(100, 1, 23, 4, 23, 1, 23), 10);

    expect("a wait goes on where it was", pc_carry_ticks(60, 0, 24, 240), 60);
    expect("less the time on the way", pc_carry_ticks(60, 1, 24, 240), 36);
    expect("and is over some time", pc_carry_ticks(60, 3, 24, 240), 0);
    expect("a save from long ago", pc_carry_ticks(60, 2000000000, 24, 240), 0);
    expect("nonsense in a save is cut", pc_carry_ticks(1000000, -5, 24, 240), 240);
}

int main(void) {
    test_seam_view();
    test_pairing();
    test_inland();
    test_pick();
    test_may_pass();
    test_pass();
    test_payloads();

    if (failures) {
        printf("%d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("%d checks passed\n", checks);
    return 0;
}
