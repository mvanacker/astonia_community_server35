/*
 * Earrings instead of capes (docs/earrings.md) in the real server: what an
 * old cape becomes, every item that was one, who may wear what, drops, welds
 * and orbs, the daemon that looks for Elias, and the look of an arch. Built
 * by tests/unit/earrings_test.sh, needs a finished `make`.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// the labyrinth is a library: this program has its own copy
#define driver lab5_driver
#define ch_driver lab5_ch_driver
#define it_driver lab5_it_driver
#define ch_died_driver lab5_ch_died_driver
#define ch_respawn_driver lab5_ch_respawn_driver
#include "../../src/lab5.c"
#undef driver
#undef ch_driver
#undef it_driver
#undef ch_died_driver
#undef ch_respawn_driver

#include "earrings.h"
#include "effect.h"
#include "gearrule.h"
#include "item_id.h"
#include "los.h"
#include "mem.h"
#include "path.h"
#include "sector.h"
#include "special_item.h"
#include "timer.h"
#include "worn.h"

extern int maxchars, maxitem, maxeffect;
int init_container(void);
int init_prof(void);

static int failures, checks;
static const char *where = "";

static void check(int ok, const char *what) {
    checks++;
    if (ok) return;
    failures++;
    printf("FAIL %s: %s\n", where, what);
}

static int mod(const struct item *in, int v) {
    int n;

    for (n = 0; n < MAXMOD; n++)
        if (in->mod_index[n] == v) return in->mod_value[n];
    return 0;
}

// every cape of 3.5: as it was saved, and the numbers it had (the price of an enhanced one is its quality times 10)
static const struct was {
    const char *template, *name, *description;
    int sprite, value, armor, stat, strength, need, need_strength;
    unsigned int ID;
    unsigned long long flags;
} cape[] = {
    {"brass_earrings", "Cape", "A brown cape.", 50124, 5, 30, 0, 0, 0, 0, 0, 0},
    {"copper_earrings", "Cape", "A blue cape.", 50125, 5, 30, 0, 0, 0, 0, 0, 0},
    {"ad_earrings1", "Cape", "A black cape", 10432, 2500, 30, 0, 0, 0, 0, 0, 0},
    {"ad_earrings2", "Cape", "A cape", 10456, 2500, 30, 0, 0, 0, 0, 0, 0},
    {"ad_earrings3", "Cape", "A cape", 10454, 2500, 30, 0, 0, 0, 0, 0, 0},
    {"demon_earrings1", "Cape", "A cape made of demon wings.", 53002, 4000, 30, 0, 0, 0, 0, 0x010000A8, IF_NOENHANCE},
    {"demon_earrings2", "Cape", "A cape made of a demon's tail.", 53031, 4000, 30, 0, 0, 0, 0, 0x010000A9, IF_NOENHANCE},
    {"demon_earrings3", "Cape", "A cape made of a demon's tail.", 53030, 4000, 30, 0, 0, 0, 0, 0x010000AA, IF_NOENHANCE},
    {"treasure_30", "Cape", "A Cape of Extremely Weak Magic Shield.", 50124, 2750, 30, V_MAGICSHIELD, 1, 0, 0, 0, 0},
    {"treasure_31", "Cape", "A Cape of Extremely Weak Parry.", 50125, 2750, 30, V_PARRY, 1, 0, 0, 0, 0},
    {"ice_earrings1", "Ice Cape", "", 50506, 1, 30, V_COLD, 1, V_DEMON, 33, 0, IF_QUEST},
    {"ice_earrings2", "Ice Cape", "", 50506, 1, 30, V_COLD, 2, V_DEMON, 42, 0, IF_QUEST},
    {"ice_earrings3", "Ice Cape", "", 50506, 12, 30, V_COLD, 3, V_DEMON, 58, 0, IF_QUEST | IF_NOENHANCE},
    {"lab2_elias_earrings", "Elias Cape", "This is a part of Elias heritage.", 10432, 0, 0, 0, 0, 0, 0, 0x02000002, IF_LABITEM | IF_QUEST},
};

static void old_texts(struct item *in, const char *name, const char *description, int sprite) {
    memset(in->name, 0, sizeof(in->name));
    memset(in->description, 0, sizeof(in->description));
    snprintf(in->name, sizeof(in->name), "%s", name);
    snprintf(in->description, sizeof(in->description), "%s", description);
    in->sprite = sprite;
}

// everything but the three things that may change
static int same_rest(const struct item *a, const struct item *b) {
    struct item x = *a, y = *b;

    old_texts(&x, "", "", 0);
    old_texts(&y, "", "", 0);
    return !memcmp(&x, &y, sizeof(x));
}

static void every_cape(void) {
    struct item old, in;
    int n, item;

    for (n = 0; n < ARRAYSIZE(cape); n++) {
        const struct was *w = cape + n;

        where = w->template;
        if (!(item = create_item(w->template))) {
            check(0, "exists");
            continue;
        }
        check(it[item].sprite == EARRINGS_SPRITE && strstr(it[item].name, "Earrings"), "is a pair of earrings");
        check(it[item].value == w->value && it[item].ID == w->ID, "costs as much and has the same ID");
        check((it[item].flags & ~IF_USED) == (IF_TAKE | IF_WNEARRINGS | w->flags), "has the same flags");
        check(mod(it + item, V_ARMOR) == w->armor && mod(it + item, w->stat) == w->strength && mod(it + item, -w->need) == w->need_strength, "has the same stats and needs the same");

        old = it[item];
        old_texts(&old, w->name, w->description, w->sprite);
        old.quality = 77, old.bond_account = 5, old.flags |= IF_BONDACCOUNT, old.armory = 3, old.loan = 9;
        in = old;
        check(earrings_convert(&in), "an old one is converted");
        check(!strcmp(in.name, it[item].name) && !strcmp(in.description, it[item].description) && in.sprite == it[item].sprite, "and looks like a new one");
        check(same_rest(&in, &old), "nothing else of it changes");
        old = in;
        check(!earrings_convert(&in) && !memcmp(&in, &old, sizeof(in)), "only once");
        old = it[item];
        check(!earrings_convert(&old) && !memcmp(&old, it + item, sizeof(old)), "a new one stays as it is");
        destroy_item(item);
    }
}

static void texts(const char *name, const char *description, const char *name2, const char *description2) {
    struct item in;
    char buf[200];

    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_WNEARRINGS;
    old_texts(&in, name, description, 50125);
    earrings_convert(&in);
    snprintf(buf, sizeof(buf), "'%s', '%s' becomes '%s', '%s'", name, description, in.name, in.description);
    check(!strcmp(in.name, name2) && !strcmp(in.description, description2), buf);
    check(!earrings_convert(&in), "and is done");
}

static void enchanted(void) {
    struct item in, old;
    char text[200], want[200];
    int n, s;

    where = "enchanted capes";
    texts("Cape", "Weak Cape of the Mage.", "Earrings", "Weak Earrings of the Mage.");
    texts("Cape", "A plain Cape.", "Earrings", "Plain Earrings."); // had its stats taken off
    texts("Traveler's Cloak", "My cloak, a landscape", "Traveler's Earrings", "My earrings, a landscape");
    texts("Cape", "Capella's cape", "Earrings", "Capella's earrings");

    // whatever drops and orbs can make of one
    for (n = 0; n < special_items; n++) {
        for (s = 1; s <= 20; s++) {
            snprintf(text, sizeof(text), "%sCape of %s%s.", item_strength_text(s), special_item[n].the ? "the " : "", special_item[n].name);
            snprintf(want, sizeof(want), "%sEarrings of %s%s.", item_strength_text(s), special_item[n].the ? "the " : "", special_item[n].name);
            if (strlen(want) >= sizeof(in.description) - 1) check(0, want);
            memset(&in, 0, sizeof(in));
            in.flags = IF_USED | IF_WNEARRINGS;
            in.mod_index[1] = V_ATTACK, in.mod_value[1] = s;
            old_texts(&in, "Cape", text, 50125);
            old = in;
            if (!earrings_convert(&in) || strcmp(in.description, want) || !same_rest(&in, &old)) check(0, text);
            checks++;
        }
    }

    // a text that fills its place, and nothing but letters
    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_WNEARRINGS;
    for (n = 0; n + 5 < sizeof(in.name); n += 5) memcpy(in.name + n, "cape ", 5);
    memset(in.description, 'x', sizeof(in.description));
    in.value = 4711;
    check(earrings_convert(&in) && !in.name[sizeof(in.name) - 1] && !in.description[sizeof(in.description) - 1] && in.value == 4711, "a text that is too long is cut, not written over what follows");

    where = "other things";
    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_QUEST;
    old_texts(&in, "Skin", "The blue skin of a harpy, a cape?", 50125);
    check(!earrings_convert(&in), "what nobody wore in that place stays");
    memset(&in, 0, sizeof(in));
    check(!earrings_convert(&in), "an empty place in a depot stays empty");
}

// ----- wearing them -----

static int player_made(const char *template, unsigned long long flags) {
    int cn = create_char((char *)template, 0), n, in;

    for (n = 0; n < INVENTORYSIZE; n++)
        if ((in = ch[cn].item[n])) {
            ch[cn].item[n] = 0;
            destroy_item(in);
        }
    ch[cn].flags &= ~(CF_WARRIOR | CF_MAGE | CF_MALE | CF_FEMALE | CF_ARCH);
    ch[cn].flags |= CF_USED | CF_ALIVE | CF_PLAYER | flags;
    return cn;
}

static int put_on(int cn, int slot, const char *template) {
    int in = create_item((char *)template);

    it[in].carried = cn;
    return ch[cn].item[slot] = in;
}

static void wearing(void) {
    int cn, in, n, pos;

    where = "the place for earrings";
    cn = player_made("new_warrior_m", CF_WARRIOR | CF_MALE);
    in = create_item("copper_earrings");
    for (pos = n = 0; pos < 12; pos++) n |= can_wear(cn, in, pos) << pos;
    check(n == 1 << WN_EARRINGS && WN_EARRINGS == 2 && IF_WNEARRINGS == 1ull << 14, "where the cloak was, and nowhere else");
    destroy_item(in);

    where = "the Leopard Cloak";
    in = create_item("smuggle_cont3");
    check(!strcmp(it[in].name, "Leopard Cloak") && it[in].ID == IID_STAFF_SMUGGLECAPE && it[in].sprite == 10455 && !(it[in].flags & IF_WEAR), "is still contraband, but nobody wears it");
    it[in].flags |= IF_WNEARRINGS;
    it[in].carried = cn;
    ch[cn].item[WN_EARRINGS] = in;
    for (n = 30; n < INVENTORYSIZE; n++) put_on(cn, n, "torch");
    ch[cn].citem = create_item("torch");
    it[ch[cn].citem].carried = cn;
    update_fix_item(in, cn);
    check(!(it[in].flags & IF_WEAR) && !strcmp(it[in].name, "Leopard Cloak"), "one from before loses only its place");
    check_can_wear_item(cn);
    check(ch[cn].item[WN_EARRINGS] == in && it[in].carried == cn, "worn at login, with a full backpack: it stays where it is");
    destroy_item(ch[cn].item[40]);
    ch[cn].item[40] = 0;
    check_can_wear_item(cn);
    check(!ch[cn].item[WN_EARRINGS] && ch[cn].item[40] == in && it[in].carried == cn, "with room it goes to the backpack");

    where = "Elias' things";
    cn = player_made("new_warrior_m", CF_WARRIOR | CF_MALE);
    check(lab2_deamon_is_elias(cn) == 0, "nothing on: a stranger");
    put_on(cn, WN_HEAD, "lab2_elias_hat");
    put_on(cn, WN_BELT, "lab2_elias_belt");
    put_on(cn, WN_FEET, "lab2_elias_boots");
    check(lab2_deamon_is_elias(cn) == -1, "without the earrings: a masquerade");
    in = put_on(cn, WN_EARRINGS, "lab2_elias_earrings");
    check(can_wear(cn, in, WN_EARRINGS) && lab2_deamon_is_elias(cn) == 1, "all four: Master Elias");
    old_texts(it + in, "Elias Cape", "This is a part of Elias heritage.", 10432);
    update_fix_item(in, cn);
    check(!strcmp(it[in].name, "Elias Earrings") && lab2_deamon_is_elias(cn) == 1, "also with one from before");
}

// ----- drops, welds and orbs -----

static void drops(void) {
    char text[200];
    int n, in, in2, ear, any, other = 0;

    where = "drops";
    for (n = ear = any = 0; n < 12000; n++) {
        if (!(in = create_special_item(20, 1, 10000, 50))) continue;
        if (it[in].flags & IF_WNEARRINGS) {
            ear++;
            if (it[in].sprite != EARRINGS_SPRITE || mod(it + in, V_ARMOR) != 30 || !strstr(it[in].description, "Earrings of ") || !gear_plus(it + in)) other++;
        }
        destroy_item(in);
        if (!(in = create_special_item_any(3, 10000, 50))) continue;
        if (it[in].flags & IF_WNEARRINGS) any++;
        destroy_item(in);
    }
    snprintf(text, sizeof(text), "1 in 6 magic items, as the capes (%d of 12,000)", ear);
    check(ear > 1800 && ear < 2200, text);
    snprintf(text, sizeof(text), "2 in 21 of any slot, as the capes (%d of 12,000)", any);
    check(any > 1000 && any < 1290, text);
    check(!other, "all of them earrings with a stat and the same armor");

    where = "welds and orbs";
    in = create_item("copper_earrings");
    it[in].mod_index[1] = V_ATTACK, it[in].mod_value[1] = 10;
    in2 = create_item("brass_earrings");
    it[in2].mod_index[1] = V_PARRY, it[in2].mod_value[1] = 10;
    old_texts(it + in2, "Cape", "Strong Cape of Parry.", 50124);
    check(weld_check(it + in, it + in2, V_PARRY, 0, 0) == GEAR_OK, "earrings and a pair that was a cape are of the same kind");
    weld_apply(it + in, it + in2, V_PARRY);
    set_item_requirements(in);
    set_item_name(in);
    check(mod(it + in, V_ATTACK) == 10 && mod(it + in, V_PARRY) == 10 && mod(it + in, V_ARMOR) == 30 && strstr(it[in].description, "Earrings of "), "welded");
    destroy_item(in2);
    in2 = create_item("amulet");
    it[in2].mod_index[1] = V_ATTACK, it[in2].mod_value[1] = 10;
    check(weld_check(it + in2, it + in, V_PARRY, 0, 0) == GEAR_SLOT && weld_check(it + in2, it + in, V_PARRY, 1, 0) == GEAR_OK, "onto an amulet only at a shrine");
    destroy_item(in);
    in = create_item("copper_earrings");
    check(orb_check(it + in, V_ATTACK, 0) == GEAR_OK, "an orb of one skill takes them");
    orb_apply(it + in, V_ATTACK);
    set_item_requirements(in);
    set_item_name(in);
    check(mod(it + in, V_ATTACK) == 1 && !strcmp(it[in].name, "Earrings"), "and puts its stat on");
    it[in].mod_index[1] = it[in].mod_value[1] = 0;
    for (n = 0; n < MAXMOD; n++)
        if (it[in].mod_index[n] == V_ATTACK) it[in].mod_index[n] = it[in].mod_value[n] = 0;
    it[in].min_level = 0;
    set_item_name(in);
    check(!strcmp(it[in].description, "Plain Earrings."), it[in].description);
    destroy_item(in);
}

// ----- the cape of an arch -----

// The body sprite says who is an arch, and with it every client draws the
// cape: 65 and so on. Nothing worn in slot 2 changes it.
static void look(void) {
    static const struct {
        unsigned long long class;
        int plain, arch;
    } body[] = {
        {CF_MAGE | CF_MALE, 60, 65},
        {CF_MAGE | CF_FEMALE, 75, 70},
        {CF_WARRIOR | CF_MALE, 85, 80},
        {CF_WARRIOR | CF_FEMALE, 95, 90},
        {CF_WARRIOR | CF_MAGE | CF_MALE, 105, 100},
        {CF_WARRIOR | CF_MAGE | CF_FEMALE, 115, 110},
    };
    unsigned int sprite[WORN_SLOTS] = {0};
    unsigned char power[WORN_SLOTS] = {0}, buf[WORN_WIRE_MAX];
    int n, cn, in;

    where = "the look of an arch";
    for (n = 0; n < ARRAYSIZE(body); n++) {
        cn = player_made("new_warrior_m", body[n].class);
        update_char(cn);
        check(ch[cn].sprite == body[n].plain, "nobody else has a cape");
        put_on(cn, WN_EARRINGS, "copper_earrings");
        update_char(cn);
        check(ch[cn].sprite == body[n].plain, "not with earrings either");
        ch[cn].flags |= CF_ARCH;
        update_char(cn);
        check(ch[cn].sprite == body[n].arch, "an arch has a cape, with earrings on");
        in = ch[cn].item[WN_EARRINGS];
        ch[cn].item[WN_EARRINGS] = 0;
        destroy_item(in);
        update_char(cn);
        check(ch[cn].sprite == body[n].arch, "and without");
    }

    sprite[WN_EARRINGS] = EARRINGS_SPRITE;
    power[WN_EARRINGS] = 20;
    check(worn_encode(buf, 1, sprite, power) == 4, "other players aren't told about earrings");
}

int main(void) {
    maxchars = 384;
    maxitem = 20480;
    maxeffect = 1024;
    areaID = 99;
    areaM = 1;
    srand(1);
    ticker = 100000;

    if (!init_mem() || !init_prof() || !init_log() || !init_sector() || !init_los() || !init_timer() || !init_notify() || !init_create() || !init_lib() || !init_path() || !init_effect() || !init_container()) {
        printf("FAIL the world didn't start\n");
        return 1;
    }

    every_cape();
    enchanted();
    wearing();
    drops();
    look();

    printf("earrings: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
