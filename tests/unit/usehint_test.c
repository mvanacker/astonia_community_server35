/*
 * Unit test for src/usehint.c: what a right click on an item really does.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "drvlib.h"
#include "item_id.h"
#include "usehint.h"

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

static struct item thing(int driver, unsigned long long flags) {
    struct item in;

    memset(&in, 0, sizeof(in));
    in.driver = driver;
    in.flags = IF_USED | IF_TAKE | flags;
    return in;
}

static int count(int driver, int at, unsigned int n) {
    struct item in = thing(driver, IF_USE);

    memcpy(in.drdata + at, &n, sizeof(n));
    return use_hint(&in, 0);
}

int main(void) {
    struct item in = thing(0, 0);

    expect("a magic stone or a plain key", use_hint(&in, 1), USE_PLAIN);
    in = thing(0, IF_WNHEAD);
    expect("a helmet", use_hint(&in, 1), USE_PLAIN);
    in = thing(0, IF_USE);
    expect("a key with IF_USE and no driver", use_hint(&in, 1), USE_NOTHING);
    in = thing(1017, IF_USE);
    expect("an identity tag", use_hint(&in, 1), USE_NOTHING);
    in = thing(IDR_POTION, IF_USE);
    expect("a potion", use_hint(&in, 1), USE_PLAIN);
    in = thing(IDR_TORCH, IF_USE | IF_WNLHAND);
    expect("a torch", use_hint(&in, 1), USE_PLAIN);
    in = thing(IDR_ENCHANTITEM, IF_USE);
    expect("an orb", use_hint(&in, 0), USE_ONTO);
    expect("an orb without limits", use_hint(&in, 1), USE_ORB);
    in = thing(IDR_SKILLORB, IF_USE);
    expect("an Orb of Parry", use_hint(&in, 1), USE_ONTO);
    in = thing(IDR_ASSEMBLE, IF_USE);
    expect("a part of a key", use_hint(&in, 1), USE_ONTO);
    in = thing(IDR_SHRIKEAMULET, IF_USE);
    expect("a part of the amulet", use_hint(&in, 1), USE_ONTO);

    expect("silver", count(IDR_ENHANCE, 1, 300), USE_SPLIT);
    expect("one silver", count(IDR_ENHANCE, 1, 1), USE_ONTO);
    expect("essences", count(IDR_ESSENCE, 0, 2), USE_SPLIT);
    expect("one essence", count(IDR_ESSENCE, 0, 1), USE_ONTO);
    expect("salt", count(IDR_NOMADSTACK, 0, 70000), USE_SPLIT);
    expect("hides", count(IDR_CRAFT, 0, 25), USE_SPLIT);
    expect("one hide", count(IDR_CRAFT, 0, 1), USE_ONTO);
    in = thing(IDR_CRAFT, IF_USE);
    in.ID = IID_CRAFT_BOOK, in.drdata[0] = 5;
    expect("a recipe book is read", use_hint(&in, 1), USE_PLAIN);
    expect("a chip", count(IDR_DEMONCHIP, 0, 1), USE_ONTO);

    in = thing(IDR_FLASK, IF_USE);
    in.drdata[0] = 1;
    expect("an empty flask", use_hint(&in, 1), USE_ONTO);
    in.drdata[1] = 2;
    expect("a flask with two flowers is shaken", use_hint(&in, 1), USE_PLAIN);
    in.drdata[1] = 0, in.drdata[2] = 1;
    expect("a finished potion is drunk", use_hint(&in, 1), USE_PLAIN);

    expect("the bits are free", (int)((IF_WEAR | IF_USE) >> USE_SHIFT & 7), 0);
    printf("use hints: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
