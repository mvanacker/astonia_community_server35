/*
 * Unit test for src/lootrule.c: what counts as trash, and which tiles are in
 * reach of a body.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "drvlib.h"
#include "lootrule.h"
#include "btrace.h"

void btrace(char *msg) {
    printf("btrace: %s\n", msg);
}

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

static struct item thing(const char *name, const char *description, unsigned long long flags) {
    struct item in;

    memset(&in, 0, sizeof(in));
    snprintf(in.name, sizeof(in.name), "%s", name);
    snprintf(in.description, sizeof(in.description), "%s", description);
    in.flags = IF_USED | IF_TAKE | flags;
    in.value = 20;
    return in;
}

static struct item sword(const char *metal, int attack) {
    char text[80];
    struct item in;

    snprintf(text, sizeof(text), "A Sword made of %s.", metal);
    in = thing("Sword", text, IF_WNRHAND | IF_SWORD);
    in.mod_index[0] = V_WEAPON;
    in.mod_value[0] = 200;
    in.mod_index[1] = -V_SWORD;
    in.mod_value[1] = 10;
    in.mod_index[2] = V_ATTACK;
    in.mod_value[2] = attack;
    return in;
}

static void trash(void) {
    static const struct {
        unsigned long long flag;
        const char *name;
    } keep[] = {{IF_QUEST, "quest"}, {IF_NOJUNK, "nojunk"}, {IF_BONDTAKE, "bonded"}, {IF_BONDWEAR, "bonded to wear"}, {IF_MONEY, "money"}, {IF_NODROP, "nodrop"}, {IF_LABITEM, "lab"}};
    struct item in;
    unsigned int n;

    in = sword("iron", 0);
    expect("plain iron", loot_trash(&in), LOOT_LOWGEAR | LOOT_NOSTATS);
    in = sword("steel", 3);
    expect("steel with attack", loot_trash(&in), LOOT_LOWGEAR);
    in = sword("mithril", 0);
    expect("plain mithril", loot_trash(&in), LOOT_NOSTATS);
    in = sword("mithril", 1);
    expect("mithril with attack", loot_trash(&in), 0);
    in = sword("a strange metal", 0);
    expect("unknown metal", loot_trash(&in), 0);
    for (n = 0; n < sizeof(keep) / sizeof(keep[0]); n++) {
        in = sword("iron", 0);
        in.flags |= keep[n].flag;
        expect(keep[n].name, loot_trash(&in), 0);
    }
    in = sword("iron", 0);
    in.ID = 5;
    expect("something with an ID", loot_trash(&in), 0);
    in = sword("iron", 0);
    in.value = LOOT_MAXVALUE + 1;
    expect("worth a lot", loot_trash(&in), 0);
    in = sword("iron", 0);
    in.driver = 77;
    expect("gear that does something", loot_trash(&in), 0);
    in = thing("Ring", "A ring made of gold.", IF_WNLRING);
    expect("ring", loot_trash(&in), 0);

    in = thing("Empty Potion", "A small flask made of glass.", IF_USE);
    in.driver = IDR_FLASK;
    in.drdata[0] = 1;
    expect("empty flask", loot_trash(&in), LOOT_FLASKS);
    in.drdata[1] = 2;
    expect("flask with herbs", loot_trash(&in), 0);
    in.drdata[2] = 1;
    expect("magical potion", loot_trash(&in), 0);
    in = thing("Healing Potion", "A potion.", IF_USE);
    in.driver = IDR_POTION;
    expect("healing potion", loot_trash(&in), 0);
    in = thing("Orb of Enhancement", "An orb.", IF_USE);
    in.driver = IDR_ENCHANTITEM;
    expect("orb", loot_trash(&in), 0);

    in = thing("Tooth", "A small tooth from a small bear.", 0);
    expect("small tooth", loot_trash(&in), LOOT_JUNK);
    in.ID = 0x01000001;
    expect("the quest's tooth", loot_trash(&in), 0);
    in = thing("Something", "Nobody knows.", 0);
    expect("unknown thing", loot_trash(&in), 0);
    in.flags = 0;
    expect("no item", loot_trash(&in), 0);
}

// What looting may destroy, with every switch there is unless said otherwise
static void destroys(void) {
    static const unsigned long long keep[] = {IF_QUEST, IF_NOJUNK, IF_BONDTAKE, IF_BONDWEAR, IF_BONDACCOUNT, IF_MONEY, IF_NODROP, IF_LABITEM};
    struct item in, tooth = thing("Tooth", "A small tooth from a small bear.", 0), flask = thing("Empty Potion", "A small flask made of glass.", IF_USE);
    unsigned int n;
    int flags;

    flask.driver = IDR_FLASK;
    for (flags = 0; flags <= LOOT_ALL; flags++) {
        int on = (flags & LOOT_AUTO) && (flags & LOOT_DESTROY);

        expect("a tooth, by its switch alone", loot_destroys(&tooth, flags), on && (flags & LOOT_JUNK));
        expect("a flask, by its switch alone", loot_destroys(&flask, flags), on && (flags & LOOT_FLASKS));
        in = sword("iron", 0);
        expect("plain iron, by either of its two", loot_destroys(&in, flags), on && (flags & (LOOT_LOWGEAR | LOOT_NOSTATS)));
        in = sword("mithril", 0);
        expect("plain mithril", loot_destroys(&in, flags), on && (flags & LOOT_NOSTATS));
        in = sword("steel", 1);
        expect("gear with stats never", loot_destroys(&in, flags), 0);
    }
    for (n = 0; n < sizeof(keep) / sizeof(keep[0]); n++) {
        in = sword("iron", 0);
        in.flags |= keep[n];
        expect("bound, quest and the like never", loot_destroys(&in, LOOT_ALL), 0);
    }
    in = sword("mithril", 0);
    in.value = LOOT_TRIFLE;
    expect("worth a trifle", loot_destroys(&in, LOOT_ALL), 1);
    in.value++;
    expect("worth more", loot_destroys(&in, LOOT_ALL), 0);
    expect("but left on the body", loot_trash(&in) != 0, 1);
    tooth.ID = 0x01000001;
    expect("the quest's tooth", loot_destroys(&tooth, LOOT_ALL), 0);
    in = thing("Something", "Nobody knows.", 0);
    expect("what no switch names", loot_destroys(&in, LOOT_ALL), 0);
}

static int reach_of(const char *rows[LOOT_SIDE], int x, int y) {
    unsigned char blocked[LOOT_SIDE][LOOT_SIDE], reach[LOOT_SIDE][LOOT_SIDE];
    int a, b;

    for (a = 0; a < LOOT_SIDE; a++)
        for (b = 0; b < LOOT_SIDE; b++) blocked[a][b] = rows[a][b] == '#';
    loot_reach(blocked, reach);
    return reach[y][x];
}

static void reach(void) {
    const char *open[LOOT_SIDE] = {".........", ".........", ".........", ".........", ".........", ".........", ".........", ".........", "........."};
    // a wall with a door at the bottom: three steps away behind it is too far to walk round
    const char *wall[LOOT_SIDE] = {".....#...", ".....#...", ".....#...", ".....#...", ".....#...", ".....#...", ".....#...", ".........", "........."};
    const char *corner[LOOT_SIDE] = {".........", ".........", ".........", "....#....", ".....#...", ".........", ".........", ".........", "........."};
    const char *half[LOOT_SIDE] = {".........", ".........", ".........", "....#....", ".........", ".........", ".........", ".........", "........."};

    expect("itself", reach_of(open, 4, 4), 1);
    expect("next to it", reach_of(open, 5, 5), 2);
    expect("the corner", reach_of(open, 8, 0), 5);
    expect("behind a wall", reach_of(wall, 6, 4), 0);
    expect("this side of the wall", reach_of(wall, 4, 2), 3);
    expect("through the door", reach_of(wall, 6, 7), 5);
    expect("the wall itself", reach_of(wall, 5, 4), 0);
    expect("not between two corners", reach_of(corner, 5, 3), 4);
    expect("past one corner", reach_of(half, 5, 3), 2);
}

int main(void) {
    trash();
    destroys();
    reach();
    printf("looting rules: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
