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
        0xfd, 0, 0xf1, 0}; // exit x 253, y 241
    static const unsigned char want_depart[PC_DEPART_LEN] = {3, 7, 0, 0, 0};
    static const unsigned char want_viewer[PC_VIEWER_LEN] = {4, 0xf9, 0, 0xf1, 0};

    expect("hint length", pc_encode_hint(buf, 0x12345678, 3, 1, 0x0100007f, 27585, 249, 241, "abc123def456ghi7", 253, 241), PC_HINT_LEN);
    expect("hint bytes", memcmp(buf, want_hint, PC_HINT_LEN), 0);
    expect("depart length", pc_encode_id(buf, PC_KIND_DEPART, 7), PC_DEPART_LEN);
    expect("depart bytes", memcmp(buf, want_depart, PC_DEPART_LEN), 0);
    expect("viewer length", pc_encode_viewer(buf, 249, 241), PC_VIEWER_LEN);
    expect("viewer bytes", memcmp(buf, want_viewer, PC_VIEWER_LEN), 0);
}

int main(void) {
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
