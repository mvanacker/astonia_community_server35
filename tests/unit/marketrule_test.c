/*
 * Unit test for src/marketrule.c: what the market takes, what counts as
 * alike, and how prices are made. Moving goods and gold is tested in
 * exchange_test.c, and playing it through in the smoke test (market()).
 */

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "server.h"
#include "drvlib.h"
#include "item_id.h"
#include "marketrule.h"
#include "nolimit.h"
#include "skill.h"

struct skill skill[V_MAX] = {[V_HP] = {"Hitpoints"}, [V_WIS] = {"Wisdom"}, [V_ARMOR] = {"Armor"}, [V_ATTACK] = {"Attack"}, [V_PARRY] = {"Parry"}};

int item_full(const struct item *in) { return nolimit_on ? 1000 : in->complexity; } // economy_test.c has the real one

static int failures = 0, checks = 0;

static void expect(const char *what, long long got, long long want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %lld, want %lld\n", what, got, want);
    failures++;
}

static int same(const struct item *a, const struct item *b) {
    unsigned char ka[MARKET_KEY], kb[MARKET_KEY];

    market_key(ka, a);
    market_key(kb, b);
    return !memcmp(ka, kb, MARKET_KEY);
}

static struct item thing(const char *name, int driver) {
    struct item in;

    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_TAKE | IF_USE;
    strcpy(in.name, name);
    in.driver = driver;
    in.sprite = 100;
    in.value = 50;
    return in;
}

static struct item silver(int type, unsigned int n) {
    struct item in = thing(type == 1 ? "Silver" : "Gold", IDR_ENHANCE);

    in.drdata[0] = type;
    memcpy(in.drdata + 1, &n, sizeof(n));
    in.value = n * (type == 1 ? 10 : 25);
    in.sprite = type == 1 ? 51054 : 51053;
    return in;
}

static void alike(void) {
    struct item a = thing("Healing Potion", IDR_POTION), b = a, s, p;
    int n;
    static const struct {
        const char *what;
        size_t at;
    } differs[] = {
        {"its text", offsetof(struct item, description)}, {"its look", offsetof(struct item, sprite)}, {"what merchants pay", offsetof(struct item, value)}, {"the lowest level", offsetof(struct item, min_level)}, {"the highest level", offsetof(struct item, max_level)}, {"the class", offsetof(struct item, needs_class)}, {"a requirement", offsetof(struct item, mod_index)}, {"its strength", offsetof(struct item, quality)}, {"how complex it is", offsetof(struct item, complexity)}, {"what it does", offsetof(struct item, driver)}, {"what is left in it", offsetof(struct item, drdata) + 3}, {"its ID", offsetof(struct item, ID)},
    };

    a.mod_index[0] = V_WIS, a.mod_value[0] = 2;
    b = a;
    b.carried = 7, b.x = 3, b.y = 4, b.contained = 9, b.serial = 1234, b.expire_sn = 5;
    strcpy(b.name + 20, "left over");
    expect("where it was says nothing", same(&a, &b), 1);
    b = a;
    b.mod_index[0] = 0, b.mod_value[0] = 0, b.mod_index[3] = V_WIS, b.mod_value[3] = 2;
    expect("nor the order of its bonuses", same(&a, &b), 1);
    b.mod_value[3] = 3;
    expect("a higher bonus", same(&a, &b), 0);
    for (n = 0; n < (int)(sizeof(differs) / sizeof(differs[0])); n++) {
        b = a;
        ((unsigned char *)&b)[differs[n].at] ^= 1;
        expect(differs[n].what, same(&a, &b), 0);
    }

    b = a;
    b.flags |= IF_NOENHANCE;
    expect("can't be enhanced", same(&a, &b), 0);

    // finished potions: what went in can't be seen, how long it lasts can
    a = thing("Magical Potion", IDR_FLASK);
    a.drdata[0] = 2, a.drdata[2] = 1, a.drdata[3] = 20, a.drdata[15] = 1;
    b = a;
    b.drdata[15] = 0, b.drdata[16] = 1;
    expect("potions of other flowers", same(&a, &b), 1);
    b.drdata[3] = 30;
    expect("a potion that lasts longer", same(&a, &b), 0);
    a.drdata[2] = b.drdata[2] = 0;
    b.drdata[3] = a.drdata[3];
    expect("unfinished ones do differ", same(&a, &b), 0);

    // stacks
    a = silver(1, 1), b = silver(1, 4711);
    expect("two stacks of silver", same(&a, &b), 1);
    expect("units", market_units(&b), 4711);
    p = b;
    strcpy(p.name, "Pile of Silver"), strcpy(p.description, "whatever"), p.sprite = 9;
    expect("a pile is silver, too", same(&a, &p), 1);
    s = silver(2, 4711);
    expect("gold isn't", same(&a, &s), 0);
    expect("pooled", market_pooled(&a), 1);
    market_unit(&p, &b);
    expect("one unit", market_units(&p), 1);
    expect("is worth", p.value, 10);
    market_stack(&s, &p, 1234567);
    expect("many units", market_units(&s), 1234567);
    expect("are worth", s.value, 12345670);
    expect("say so", strcmp(s.description, "1,234,567 units of Silver."), 0);
    expect("and are still silver", same(&a, &s), 1);
    b = silver(1, 0);
    expect("nothing is nothing", market_units(&b), 0);

    // what the crafts take
    a = thing("Hide", IDR_CRAFT), a.ID = IID_CRAFT_HIDE, a.drdata[0] = 1, a.value = 20;
    b = a, b.drdata[0] = 25, b.value = 500, strcpy(b.description, "25 Hides.");
    expect("two stacks of hides", same(&a, &b), 1);
    expect("hides", market_units(&b), 25);
    market_unit(&p, &b);
    expect("one hide is worth", p.value, 20);
    expect("and says so", strcmp(p.description, "1 Hide."), 0);
    b.ID = IID_CRAFT_PART;
    expect("demon parts aren't hides", same(&a, &b), 0);
    expect("they are material", market_category(&b), MARKET_MATERIALS);
    a.ID = b.ID = IID_CRAFT_BOOK;
    expect("recipe books are read, not counted", market_units(&b), 1);
    expect("each has its recipe", same(&a, &b), 0);
    expect("and lies with the scrolls", market_category(&b), MARKET_SCROLLS);

    // gear
    a = thing("Ring", 0);
    a.flags |= IF_WNLRING;
    expect("piece by piece", market_pooled(&a), 0);
    b = a;
    b.quality = 50, b.value = 500;
    expect("same piece, worn", same(&a, &b), 1);
}

static void accepts(void) {
    static const struct {
        unsigned long long flag;
        int code;
    } no[] = {{IF_MONEY, MARKET_MONEY}, {IF_QUEST, MARKET_QUEST}, {IF_LABITEM, MARKET_QUEST}, {IF_BONDTAKE, MARKET_BOUND_CHAR}, {IF_BONDWEAR, MARKET_BOUND_CHAR}, {IF_BONDACCOUNT, MARKET_BOUND_ACCOUNT}, {IF_GIFT, MARKET_GIFT}, {IF_NODROP, MARKET_SPECIAL}, {IF_NODEPOT, MARKET_SPECIAL}, {IF_NOJUNK, MARKET_SPECIAL}, {IF_PLAYERBODY, MARKET_SPECIAL}};
    struct item a = thing("Ruby", 0), b;
    char what[40];
    int n;

    expect("a ruby", market_accepts(&a), MARKET_OK);
    for (n = 0; n < (int)(sizeof(no) / sizeof(no[0])); n++) {
        b = a;
        b.flags |= no[n].flag;
        snprintf(what, sizeof(what), "flag %llx", no[n].flag);
        expect(what, market_accepts(&b), no[n].code);
        expect("has a reason", market_refusal(no[n].code)[0] != 0, 1);
    }
    b = a, b.armory = 5;
    expect("lent by a clan", market_accepts(&b), MARKET_CLAN);
    b = a, b.flags &= ~IF_TAKE;
    expect("a wall", market_accepts(&b), MARKET_SPECIAL);
    b = a, b.content = 3;
    expect("a chest", market_accepts(&b), MARKET_SPECIAL);
    b = thing("Torch", IDR_TORCH);
    expect("a torch", market_accepts(&b), MARKET_OK);
    b.drdata[0] = 1;
    expect("a burning one", market_accepts(&b), MARKET_LIT);
    b = silver(1, 0);
    expect("an empty stack", market_accepts(&b), MARKET_SPECIAL);
    memset(&b, 0, sizeof(b));
    expect("nothing", market_accepts(&b), MARKET_NOTHING);
}

static int has_line(const struct item *in, int type, const char *text) {
    struct market_line l[MARKET_LINES];
    int n, cnt = market_lines(l, in);

    for (n = 0; n < cnt; n++)
        if (l[n].type == type && !strcmp(l[n].text, text)) return 1;
    return 0;
}

static void looks(void) {
    struct item a = thing("Ring", 0);

    a.flags |= IF_WNLRING | IF_WNRRING;
    a.mod_index[0] = V_ATTACK, a.mod_value[0] = 10;
    a.mod_index[1] = -V_WIS, a.mod_value[1] = 40;
    a.min_level = 20, a.needs_class = 8;
    a.quality = 900, a.complexity = 1000;
    expect("a worn bonus", has_line(&a, 1, "Attack +9 (base +10)"), 1);
    expect("a requirement", has_line(&a, 2, "Needs Wisdom 40"), 1);
    expect("its level", has_line(&a, 2, "Needs level 20"), 1);
    expect("arches", has_line(&a, 2, "Only for arches"), 1);
    expect("its strength", has_line(&a, 3, "Magic strength 900 of 1,000"), 1);
    expect("jewelry", market_category(&a), MARKET_JEWELRY);
    expect("two places", market_slots(&a), (int)((IF_WNLRING | IF_WNRRING) / IF_WNHEAD));
    a.flags = IF_USED | IF_TAKE | IF_WNRHAND | IF_WNTWOHANDED;
    expect("a sword", market_category(&a), MARKET_WEAPONS);
    expect("slot of two hands", market_slots(&a) >> 12, 1);
    a.flags = IF_USED | IF_TAKE | IF_WNHEAD;
    expect("a helmet", market_category(&a), MARKET_ARMOR);
    a = silver(1, 5);
    expect("silver", market_category(&a), MARKET_MATERIALS);
    a = thing("Potion", IDR_POTION), a.drdata[1] = 32;
    expect("what a potion heals", has_line(&a, 1, "32 hitpoints"), 1);
    expect("potions", market_category(&a), MARKET_POTIONS);
}

// the switch of docs/skill-limit.md: stones and orbs have a strength only, gear a condition
static void strength(void) {
    struct item old = thing("Earth Stone", 0), new, a, b;

    old.ID = IID_ALCHEMY_INGREDIENT, old.drdata[0] = 0x17, old.quality = 23, old.complexity = 31;
    new = old;
    new.quality = new.complexity = 100, new.flags |= IF_NEWWORTH;
    expect("an old stone isn't like a new one", same(&old, &new), 0);
    a = old;
    strength_convert(&a);
    expect("without the switch it stays", same(&old, &a), 1);

    nolimit_on = 1;
    a = old;
    strength_convert(&a);
    expect("converted it is", same(&a, &new), 1);
    b = a;
    strength_convert(&b);
    expect("twice changes nothing", memcmp(&a, &b, sizeof(a)), 0);
    expect("a stone shows its strength", has_line(&a, 1, "Strength 100"), 1);
    b.quality = b.complexity = 101;
    expect("a stronger one isn't like it", same(&a, &b), 0);

    a = thing("Orb", IDR_ENCHANTITEM);
    a.quality = 800, a.complexity = 1200;
    strength_convert(&a);
    expect("an orb shows its strength", has_line(&a, 1, "Strength 1,200"), 1);
    a.complexity = 900;
    expect("and what is different in an old one", has_line(&a, 3, "From before, complexity 900"), 1);

    a = thing("Ring", 0);
    a.flags |= IF_WEAR | IF_WNLRING;
    a.mod_index[0] = V_WIS, a.mod_value[0] = 10, a.quality = 900, a.complexity = 4000;
    expect("gear shows its condition", has_line(&a, 3, "Condition 90%"), 1);
    expect("and what it gives", has_line(&a, 1, "Wisdom +9 (base +10)"), 1);
    b = a;
    b.flags |= IF_NEWWORTH;
    expect("how merchants count is no other piece", same(&a, &b), 1);
    nolimit_on = 0;
}

// Accounts that buy thousands from each other, among honest buyers of 20 at 100 to 139
static void rings(void) {
    static const int ring[] = {2, 3, 4, 6}, honest[] = {0, 1, 4, 40};
    struct market_sale s[46];
    int r, h, up, n, cnt, got, want;
    char what[80];

    for (r = 0; r < 4; r++)
        for (h = 0; h < 4; h++)
            for (up = 0; up < 2; up++) {
                cnt = ring[r] + honest[h];
                for (n = 0; n < cnt; n++) s[n] = (struct market_sale){n + 1, {100 + n, 100 + n}, n < honest[h] ? 100 + n : up ? 50000 : 11, n < honest[h] ? 20 : 100000};
                got = market_suggest(s, cnt, 10);
                if (cnt < MARKET_BUYERS) want = 0;
                else if (ring[r] > honest[h] || (ring[r] == honest[h] && !up)) want = up ? 50000 : 11; // most accounts are theirs
                else want = 100 + (up ? (cnt - 1) / 2 : (cnt - 1) / 2 - ring[r]);
                snprintf(what, sizeof(what), "a ring of %d against %d honest buyers, %s", ring[r], honest[h], up ? "up" : "down");
                expect(what, got, want);
                if (honest[h] > ring[r] && (got < 100 || got > 99 + honest[h])) expect("stays within what the honest ones paid", got, 100);
            }
}

// amounts: {buyer, {lowest seller, highest seller}, price, units}
static void suggestions(void) {
    struct market_sale s[12] = {{1, {10, 10}, 200, 100}, {2, {10, 11}, 210, 100}, {3, {10, 10}, 220, 100}, {4, {10, 10}, 300, 100}};
    int n;

    expect("the price in the middle", market_suggest(s, 4, 10), 210);
    expect("three buyers are too few", market_suggest(s, 3, 10), 0);
    s[3].buyer = 1;
    expect("also if one comes twice", market_suggest(s, 4, 10), 0);
    s[3].buyer = 4;
    s[1].seller[1] = 10;
    expect("one seller is too few", market_suggest(s, 4, 10), 0);
    s[2].seller[0] = s[2].seller[1] = 9;
    expect("two are enough", market_suggest(s, 4, 10), 210);
    expect("never less than merchants pay", market_suggest(s, 4, 223), 0);
    expect("but as much", market_suggest(s, 4, 221), 210);
    expect("merchants pay 95% at most", market_merchants(221), 209);

    // what somebody paid on several days is one price
    for (n = 0; n < 8; n++) s[n] = (struct market_sale){n < 4 ? n + 1 : 4, {10, 11}, n < 3 ? 100 + n : 50 * (n - 3), n == 7 ? 300 : 100};
    expect("one price for each buyer", market_suggest(s, 8, 10), 101);

    // one unit each from three helpers, and the rest from one
    for (n = 0; n < 4; n++) s[n] = (struct market_sale){n + 1, {10 + n, 10 + n}, 50000, n ? 1 : 100000};
    expect("one buyer and three helpers with one unit each aren't a real amount", market_suggest(s, 4, 10), 0);
    expect("no idea", market_suggest(NULL, 0, 0), 0);
    expect("nothing for merchants", market_merchants(0), 0);
}

static void potions(void) {
    static const int many[9] = {2, 5, 7, 10, 14, 18, 21, 22, 23};
    struct item a = thing("Unfinished Potion", IDR_FLASK);
    int n;

    a.drdata[0] = 3, a.drdata[1] = 7;
    a.drdata[10 + 1] = 2, a.drdata[10 + 8] = 1, a.drdata[10 + 0x14] = 3, a.drdata[10 + 0x17] = 1;
    expect("how full it is", has_line(&a, 3, "7 of 9 ingredients"), 1);
    expect("and with what", has_line(&a, 3, "2 Adygalah, Akond, 3 Dyelshi, Earth Stone"), 1);
    memset(a.drdata + 11, 0, 24);
    a.drdata[1] = 9;
    for (n = 0; n < 9; n++) a.drdata[10 + many[n]] = 1;
    expect("a long list goes on", has_line(&a, 3, "Earth Stone"), 1);
    a.drdata[1] = 0;
    memset(a.drdata + 11, 0, 24);
    expect("an empty one has none", has_line(&a, 3, "0 of 9 ingredients"), 0);
}

static void prices(void) {
    struct market_offer o[4] = {{1, 10, 100, 1}, {2, 11, 250, 50}, {3, 12, 250, 50}, {4, 13, 400, 1000}};
    long long total, cut = 0, n;
    int take[4];

    expect("the cheapest first", market_fill(o, 4, 60, take, &total), 60);
    expect("one", take[0], 1);
    expect("fifty", take[1], 50);
    expect("nine of the newer one", take[2], 9);
    expect("none", take[3], 0);
    expect("cost", total, 100 + 59 * 250);
    expect("more than there is", market_fill(o, 3, 1000, take, &total), 101);
    o[3].price = MARKET_MAX_PRICE, o[3].amount = MARKET_MAX_UNITS;
    market_fill(o + 3, 1, MARKET_MAX_UNITS, take, &total);
    expect("the highest sum fits", total, 100000000ll * 1000000000ll);
    o[3].price = 400, o[3].amount = 1000;

    expect("the cut", market_cut(10000), 500);
    for (n = 1; n <= 1000; n++) cut += market_cut(n * 7) - market_cut((n - 1) * 7);
    expect("one by one it is the same", cut, market_cut(7000));

    expect("a real amount of silver", market_real_amount(10), 50);
    expect("of something dear", market_real_amount(100000), 2);
    expect("of something worthless", market_real_amount(0), 2);

    suggestions();
    rings();
}

int main(void) {
    alike();
    accepts();
    strength();
    potions();
    looks();
    prices();
    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
