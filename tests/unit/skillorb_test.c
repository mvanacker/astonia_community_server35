/*
 * Unit test for src/skillorb.c with the real rules: what the player is shown,
 * that the orb is used up for exactly that and for nothing else, and that
 * every kind of orb fits on something. The world around it is made of stubs.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "bond.h"
#include "drvlib.h"
#include "gearrule.h"
#include "item_id.h"
#include "lootrule.h"
#include "nolimit.h"
#include "recoveryrule.h"
#include "skillorb.h"
#include "special_item.h"
#include "tool.h"

static int failures = 0, checks = 0;

#define check(ok, ...)                     \
    do {                                   \
        checks++;                          \
        if (!(ok)) {                       \
            failures++;                    \
            printf("FAIL %d: ", __LINE__); \
            printf(__VA_ARGS__);           \
            printf("\n");                  \
        }                                  \
    } while (0)

// ----- the world -----

#define CN 1
#define LORD 2

static struct character chars[4];
static struct item items[40];
struct character *ch = chars;
struct item *it = items;
int realtime = 1000000, ticker = 5000, maxitem = 40;

static int made, destroyed, serials;
static char heard[3000];

int log_char(int cn, int type, int dat1, char *format, ...) {
    size_t len = strlen(heard);
    va_list args;

    va_start(args, format);
    vsnprintf(heard + len, sizeof(heard) - len, format, args);
    va_end(args);
    return 1;
}
int trade_locked(int cn, int in) { return 0; }
int trade_refuses(int cn, int in) { return 0; }
int dlog(int cn, int in, char *format, ...) { return 1; }
int elog(const char *format, ...) { return 1; }
void tel(const char *event, const char *format, ...) {}
int look_item(int cn, struct item *in, int slot) { return 1; }
static int enhancer;
int get_support_prof(int cn, int p) { return p == P_ENHANCER ? enhancer : 0; }
int clan_enhance_bonus(int cn) { return 0; }
char *bignumber(int val) {
    static char buf[10][20];
    static int cur;

    cur = (cur + 1) % 10;
    snprintf(buf[cur], sizeof(buf[cur]), "%d", val);
    return buf[cur];
}
int set_item_name(int in) { return 1; }
void item_requirements(struct item *in) {
    in->min_level = gear_highest(in);
    if (gear_highest(in) >= 10) in->needs_class |= 8;
}
void set_item_requirements(int in) { item_requirements(it + in); }
void bond_to(int cn, int in) { bond_item(it + in, ch[cn].sID); }
int remove_item_char(int in) {
    for (int n = 0; n < INVENTORYSIZE; n++) {
        if (ch[CN].item[n] == in) ch[CN].item[n] = 0;
    }
    it[in].carried = 0;
    return 1;
}
void destroy_item(int in) {
    it[in].flags = 0;
    destroyed++;
}
int create_item(char *name) { // zones/generic/skillorb.itm
    int in = ++made;

    memset(it + in, 0, sizeof(*it));
    it[in].flags = IF_USED | IF_TAKE | IF_USE;
    it[in].ID = IID_SKILLORB;
    it[in].driver = IDR_SKILLORB;
    it[in].serial = ++serials;
    return in;
}

// ----- the player -----

#define RINGS (IF_WNLRING | IF_WNRRING)

static void start(void) {
    memset(chars, 0, sizeof(chars));
    made = destroyed = 0;
    ch[CN].flags = CF_USED | CF_PLAYER;
    ch[CN].player = 1;
    ch[CN].sID = 7;
    ch[CN].serial = 1;
    realtime += 1000;
    ticker += 1000;
}

static int orb(int stat, int slot) {
    int in = skillorb_create(stat);

    ch[CN].item[slot] = in;
    it[in].carried = CN;
    return in;
}

static int hold(unsigned long long flags, int s1, int v1, int s2, int v2) {
    int in = ++made;

    memset(it + in, 0, sizeof(*it));
    strcpy(it[in].name, "Ring");
    it[in].flags = IF_USED | IF_TAKE | flags;
    it[in].serial = ++serials;
    it[in].carried = CN;
    it[in].mod_index[0] = s1, it[in].mod_value[0] = v1;
    it[in].mod_index[1] = s2, it[in].mod_value[1] = v2;
    ch[CN].citem = in;
    return in;
}

static const char *use(int in) {
    heard[0] = 0;
    skillorb_driver(in, CN);
    return heard;
}

static void later(void) {
    ticker += 2 * TICKS;
    realtime += 2;
}

#define says(text, part) check(!!strstr(text, part), "'%s' should say '%s'", heard, part)

static void test_use(void) {
    int o, in, o2;

    start();
    o = orb(V_PARRY, 30);
    check(!strcmp(it[o].name, "Orb of Parry") && !strcmp(it[o].description, "Adds +1 Parry to an item without it."), "its name: %s, %s", it[o].name, it[o].description);
    says(use(o), "Take the item");

    in = hold(RINGS, V_ATTACK, 1, 0, 0);
    says(use(o), "Attack +1, Parry +1");
    says(heard, "bound to your account");
    check(!destroyed && it[in].mod_value[1] == 0 && !(it[in].flags & IF_BONDACCOUNT), "only shown");
    use(o);
    check(!destroyed, "a double click is no answer");
    later();
    use(o);
    check(destroyed == 1 && !ch[CN].item[30], "the orb is used up");
    check(it[in].mod_index[1] == V_PARRY && it[in].mod_value[1] == 1 && it[in].mod_value[0] == 1, "one new stat, the old one as it was");
    check((it[in].flags & IF_BONDACCOUNT) && it[in].bond_account == 7, "bound");
    check(ch[CN].citem == in, "still in his hand");

    // for this orb
    start();
    o = orb(V_PARRY, 30), o2 = orb(V_PARRY, 31);
    in = hold(RINGS, V_ATTACK, 1, 0, 0);
    use(o), later();
    says(use(o2), "would have");
    check(!destroyed, "another orb of the same kind asks again");
    later(), use(o2);
    check(destroyed == 1 && ch[CN].item[30] == o && !ch[CN].item[31], "and is the one used up");

    // for this item
    start();
    o = orb(V_PARRY, 30);
    hold(RINGS, V_ATTACK, 1, 0, 0);
    use(o), later();
    in = hold(RINGS, V_ATTACK, 1, 0, 0);
    use(o);
    check(!destroyed, "another ring like it asks again");
    it[in].mod_index[0] = V_TACTICS, later();
    says(use(o), "Tactics +1, Parry +1");
    check(!destroyed, "so does the same one changed");
    realtime += SKILLORB_TIME + 1, later();
    use(o);
    check(!destroyed, "and after a while");
    ch[CN].serial++, later();
    use(o);
    check(!destroyed, "and another character in the same place");

    // a refusal in between takes the offer back
    it[in].flags |= IF_NOENHANCE, later(), use(o);
    it[in].flags &= ~IF_NOENHANCE, use(o);
    check(!destroyed, "asked anew after a refusal");

    it[o].carried = 0, later(), use(o);
    check(!destroyed, "only carried ones work");
}

static void refused(int stat, unsigned long long flags, int s1, int v1, int s2, int v2, const char *why) {
    int o, in;

    start();
    o = orb(stat, 30);
    in = hold(flags, s1, v1, s2, v2);
    for (int n = 0; n < 3; n++) use(o), later();
    says(heard, why);
    says(heard, "still have the orb");
    check(!destroyed && ch[CN].item[30] == o && !(it[in].flags & IF_BONDACCOUNT) && !strstr(heard, "  "), "nothing happens: %s", why);
}

static void test_refusals(void) {
    int o, in;

    refused(V_PARRY, RINGS, V_PARRY, 3, 0, 0, "has Parry already");
    refused(V_BLESS, RINGS, V_ATTACK, 3, 0, 0, "No item like this can have Bless");
    refused(V_PARRY, RINGS, V_ATTACK, 2, 0, 0, "enhanced too far (Attack +2)");
    refused(V_TWOHAND, IF_WNRHAND | IF_SWORD, V_WEAPON, 60, 0, 0, "can't be put on a weapon of this kind");
    refused(V_PARRY, IF_WNLHAND, V_ATTACK, 3, 0, 0, "left hand");
    refused(V_PARRY, RINGS | IF_NOENHANCE, V_ATTACK, 3, 0, 0, "resists");
    refused(V_PARRY, RINGS | IF_QUEST, V_ATTACK, 3, 0, 0, "Only normal gear");
    refused(V_PARRY, RINGS | IF_BONDWEAR, V_ATTACK, 3, 0, 0, "Only normal gear");
    refused(V_PARRY, 0, V_ATTACK, 3, 0, 0, "items you can wear");

    start();
    o = orb(V_TACTICS, 30), in = hold(RINGS, V_ATTACK, 3, V_PARRY, 3);
    it[in].mod_index[2] = V_IMMUNITY, it[in].mod_value[2] = 3;
    says(use(o), "can't hold another stat (Attack +3, Parry +3, Immunity +3)");
    start();
    o = orb(V_PARRY, 30), in = hold(RINGS, V_ATTACK, 3, 0, 0);
    bond_item(it + in, 8);
    says(use(o), "another account");
    start();
    o = orb(V_PARRY, 30), in = hold(RINGS, V_ATTACK, 1, 0, 0);
    bond_item(it + in, 7);
    use(o);
    check(strstr(heard, "Parry +1") && !strstr(heard, "bound to your account"), "no word about binding if it is bound already");
}

static void test_kinds(void) {
    static const int never[] = {V_HAND, V_BARTER, V_REGENERATE, V_PERCEPT, V_STEALTH, V_WHIRLWIND, V_CHARGE, V_BANNER, V_PROFESSION};
    int n, m, in, singles = 0, seen[V_MAX] = {0};

    check(skillorb_cnt == 28, "%d kinds", skillorb_cnt);
    for (n = 0; n < skillorb_cnt; n++) {
        check(!seen[skillorb_stats[n]]++, "twice: %d", skillorb_stats[n]);
        start();
        in = orb(skillorb_stats[n], 30);
        check(skillorb_stat(in) == skillorb_stats[n] && strlen(it[in].name) < 30, "%s", it[in].name);
        m = hold(RINGS, 0, 0, 0, 0);
        use(in), later(), use(in);
        check(destroyed == 1 && gear_plus(it + m) == 1, "%s fits on a plain ring", it[in].name);
    }
    for (n = 0; n < special_items; n++) singles += special_item[n].mod_index[1] == -1;
    for (n = m = 0; n < (int)ARRAYSIZE(never); n++) {
        check(!seen[never[n]], "no orb for %d", never[n]);
        for (int k = 0; k < special_items; k++) m += special_item[k].mod_index[0] == never[n] && special_item[k].mod_index[1] == -1;
    }
    check(singles == skillorb_cnt + m, "every stat items can have is an orb or left out on purpose: %d singles", singles);
    check(!skillorb_create(V_ARMOR) && !skillorb_create(-1), "no orb of armor");
}

// ----- on enhanced gear, without the limits -----

static int stone(int kind, int strength, int slot) {
    int in = ++made;

    memset(it + in, 0, sizeof(*it));
    it[in].flags = IF_USED | IF_TAKE;
    it[in].serial = ++serials;
    it[in].carried = CN;
    if (kind) it[in].ID = IID_ALCHEMY_INGREDIENT, it[in].drdata[0] = kind;
    else it[in].driver = IDR_ENCHANTITEM;
    it[in].quality = it[in].complexity = strength;
    ch[CN].item[slot] = in;
    return in;
}

static int triple(int a, int b, int c, int n) { // what orbs of enhancement cost
    int cost = (a * (a + 1) + b * (b + 1) + c * (c + 1)) * 125;

    return cost * (n == 3 ? 4 : n == 2 ? 2 : 1);
}

static void test_enhanced(void) {
    int o, in, e, s1, s2, s3, v, w;

    nolimit_on = 1;
    for (v = 2; v <= 40; v++) {
        start();
        in = hold(RINGS, V_ATTACK, v, 0, 0);
        check(orb_price(it + in, V_PARRY) == 3 * 125 * v * (v + 1) && orb_plus(it + in) == v, "three times for the second at +%d", v);
        orb_apply(it + in, V_PARRY);
        check(it[in].mod_value[1] == v && it[in].quality == 3 * 125 * v * (v + 1), "which goes in");
        check(orb_price(it + in, V_TACTICS) == 8 * 125 * v * (v + 1), "eight times for the third");
        for (w = 1; w < v; w++) {
            in = hold(RINGS, V_ATTACK, v, V_PARRY, w);
            check(orb_plus(it + in) == w && orb_price(it + in, V_TACTICS) == triple(v, w, w, 3) - triple(v, w, 0, 2), "uneven, +%d and +%d", v, w);
            made = 0;
        }
    }
    start();
    in = hold(RINGS, V_ATTACK, 1, 0, 0);
    check(!orb_price(it + in, V_PARRY), "free at +1");

    // not enough
    start();
    o = orb(V_PARRY, 30), in = hold(RINGS, V_ATTACK, 10, 0, 0);
    s1 = stone(0x16, 500, 31), e = stone(0, 30001, 32);
    says(use(o), "takes 41250 strength");
    says(heard, "they have 30500");
    says(heard, "108 Earth, 43 Fiery, 22 Icy or 11 Hell Stones");
    later(), use(o), later(), use(o);
    check(!destroyed && it[e].quality == 30001 && ch[CN].item[31] == s1 && !it[in].mod_value[1], "nothing is used");

    // enough: small stones first, then the orb for the rest
    s2 = stone(0x17, 100, 33), s3 = stone(0x18, 1000, 34);
    e = stone(0, 40001, 35);
    says(use(o), "Attack +10, Parry +10");
    says(heard, "1 Earth Stone, 1 Icy Stone, 1 Hell Stone and 39650 strength");
    check(!destroyed && it[e].quality == 40001 && it[ch[CN].item[32]].quality == 30001, "only shown");
    e = stone(0x17, 100, 36);
    later();
    says(use(o), "2 Earth Stones");
    check(!destroyed, "another stone in the backpack: shown anew");
    later(), use(o);
    check(destroyed == 5 && !ch[CN].item[30] && !ch[CN].item[31] && !ch[CN].item[33] && !ch[CN].item[34] && !ch[CN].item[36], "orb and stones are gone: %d", destroyed);
    check(it[ch[CN].item[32]].quality == 1 && it[ch[CN].item[35]].quality == 40001 - 39550 + 30000, "the rest from the orbs: %d", it[ch[CN].item[35]].quality);
    check(it[in].mod_value[1] == 10 && it[in].quality == 41250 && it[in].complexity == 41250, "Parry +10");
    (void)s1, (void)s2, (void)s3;

    // stones alone, an Enhancer: one more than fits, never two
    start();
    enhancer = 25;
    o = orb(V_PARRY, 30), in = hold(RINGS, V_ATTACK, 3, 0, 0); // 4500
    for (v = 0; v < 6; v++) stone(0x18, 1000, 31 + v);
    says(use(o), "4500 strength from your backpack: 4 Hell Stones");
    later(), use(o);
    check(destroyed == 5 && it[in].mod_value[1] == 3, "four Hell Stones of an Enhancer, %d", destroyed);
    enhancer = 0;

    nolimit_on = 0;
    start();
    o = orb(V_PARRY, 30), hold(RINGS, V_ATTACK, 10, 0, 0), stone(0, 1000000, 31);
    says(use(o), "enhanced too far");
}

static void test_drop(void) {
    int n, in, cnt[V_MAX] = {0};

    srand(5);
    for (n = 0; n < 28000; n++) {
        start();
        in = skillorb_drop(LORD, CN);
        cnt[skillorb_stat(in)]++;
        if (n == 0) check(ch[LORD].item[30] == in && it[in].carried == LORD, "in his body");
    }
    for (n = 0; n < skillorb_cnt; n++) check(cnt[skillorb_stats[n]] > 850 && cnt[skillorb_stats[n]] < 1150, "all alike: %d of skill %d", cnt[skillorb_stats[n]], skillorb_stats[n]);
    start();
    for (n = 30; n < INVENTORYSIZE; n++) ch[LORD].item[n] = 39;
    check(!skillorb_drop(LORD, CN) && !made, "no room");
}

static void test_worth(void) {
    struct item sword;
    int in;

    start();
    in = orb(V_PARRY, 30);
    memset(&sword, 0, sizeof(sword));
    sword.flags = IF_USED | IF_TAKE | IF_WEAR;
    sword.mod_index[0] = V_ATTACK, sword.mod_value[0] = 10;
    sword.value = 150000, sword.min_level = 30;
    check(!loot_trash(it + in), "never trash");
    check(recovery_keeps(it + in) && recovery_worth(it + in) > recovery_worth(&sword), "kept longer than a ring at +10");
    check(it[in].value == SKILLORB_VALUE, "cheap");
}

int main(void) {
    test_use();
    test_refusals();
    test_kinds();
    test_enhanced();
    test_drop();
    test_worth();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
