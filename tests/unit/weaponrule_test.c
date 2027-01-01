/*
 * Unit test for the Astonia 3 weapon values: the weapons in zones/ against
 * the numbers of the Astonia 3 server, the conversion of 3.5 weapons
 * (src/weaponrule.c), and who may wear them. The wearing rules are cut out of
 * src/tool.c by run.sh. Run from the top of the repository.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "tool.h"
#include "weaponrule.h"

#undef calloc

struct character *ch;
struct item *it;
int maxchars = 2, maxitem = 3;

int elog(const char *format, ...) {
    return 0;
}
void dlog(int cn, int in, char *format, ...) {
}
static int put_away;
int give_char_item(int cn, int in) {
    put_away = in;
    return 1;
}
int bond_mine(int cn, int in) { // whose it is has its own test
    return 1;
}

#include "weaponrule_cut.inc" // made by run.sh

static int failures = 0, checks = 0;

static void expect(const char *name, const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s, %s: got %d, want %d\n", name, what, got, want);
    failures++;
}

// ----- the weapons of the Astonia 3 server, create_weapons.c -----

static const int tier_skill[10] = {1, 10, 20, 30, 40, 50, 60, 70, 80, 90};
static const struct {
    char *name;
    int skill;
    int value[10][3]; // displayed points: iron, steel, mithril
    int old; // 3.5's V_WEAPON is this + 10 per tier + material
    unsigned long long flag;
} v3[4] = {
    {"dagger", V_DAGGER, {{5, 7, 11}, {15, 17, 21}, {25, 27, 31}, {35, 37, 41}, {45, 47, 51}, {55, 57, 61}, {65, 67, 71}, {75, 77, 81}, {85, 87, 91}, {95, 97, 101}}, 390, IF_DAGGER},
    {"staff", V_STAFF, {{6, 8, 12}, {16, 18, 22}, {26, 28, 32}, {36, 38, 42}, {46, 48, 52}, {56, 58, 62}, {66, 68, 72}, {76, 78, 82}, {86, 88, 92}, {96, 98, 102}}, 394, IF_STAFF},
    {"sword", V_SWORD, {{8, 10, 14}, {18, 20, 24}, {28, 30, 34}, {38, 40, 44}, {48, 50, 54}, {58, 60, 64}, {68, 70, 74}, {78, 80, 84}, {88, 90, 94}, {98, 100, 104}}, 396, IF_SWORD},
    {"twohanded", V_TWOHAND, {{11, 13, 17}, {21, 23, 27}, {31, 33, 37}, {41, 43, 47}, {51, 53, 57}, {61, 63, 67}, {71, 73, 77}, {81, 83, 87}, {91, 93, 97}, {101, 103, 107}}, 402, IF_TWOHAND},
};
static const int material[3] = {-2, 0, 4};

// ----- a small reader for item templates -----

static int index_of(const char *s) {
    static const struct {
        char *name;
        int v;
    } v[] = {{"V_WEAPON", V_WEAPON}, {"V_DEFENSE", V_DEFENSE}, {"V_DAGGER", V_DAGGER}, {"V_STAFF", V_STAFF}, {"V_SWORD", V_SWORD}, {"V_TWOHAND", V_TWOHAND}};
    int n;

    for (n = 0; n < (int)ARRAYSIZE(v); n++)
        if (!strcmp(s, v[n].name)) return v[n].v;
    return V_LIGHT; // some other modifier
}

static struct item template(const char *file, const char *name) {
    struct item in;
    char line[256], word[256], label[80];
    int inside = 0, cnt = 0;
    FILE *fp;

    memset(&in, 0, sizeof(in));
    snprintf(label, sizeof(label), "%s:", name);
    if (!(fp = fopen(file, "r"))) {
        printf("FAIL cannot read %s\n", file);
        exit(1);
    }
    while (fgets(line, sizeof(line), fp)) {
        if (sscanf(line, "%255s", word) != 1) continue;
        if (!strcmp(word, label)) inside = 1;
        else if (inside && word[0] == ';') break;
        else if (inside && !strncmp(word, "mod_index=", 10)) in.mod_index[cnt] = index_of(word + 10);
        else if (inside && !strncmp(word, "req_index=", 10)) in.mod_index[cnt] = -index_of(word + 10);
        else if (inside && (!strncmp(word, "mod_value=", 10) || !strncmp(word, "req_value=", 10))) in.mod_value[cnt++] = atoi(word + 10);
        else if (inside && !strncmp(word, "sprite=", 7)) in.sprite = atoi(word + 7);
        else if (inside && !strcmp(word, "flag=IF_WNRHAND")) in.flags |= IF_WNRHAND;
        else if (inside && !strcmp(word, "flag=IF_DAGGER")) in.flags |= IF_DAGGER;
        else if (inside && !strcmp(word, "flag=IF_STAFF")) in.flags |= IF_STAFF;
        else if (inside && !strcmp(word, "flag=IF_SWORD")) in.flags |= IF_SWORD;
        else if (inside && !strcmp(word, "flag=IF_TWOHAND")) in.flags |= IF_TWOHAND;
    }
    fclose(fp);
    if (!inside) {
        printf("FAIL no %s in %s\n", name, file);
        exit(1);
    }
    return in;
}

static int mod(const struct item *in, int index) {
    int n;

    for (n = 0; n < MAXMOD; n++)
        if (in->mod_value[n] && in->mod_index[n] == index) return in->mod_value[n];
    return 0;
}

static void same_weapon(const char *name, const struct item *in, int points, int skill, int need) {
    expect(name, "weapon value", mod(in, V_WEAPON), points * 20);
    expect(name, "needed skill", mod(in, -skill), need);
    expect(name, "Defense penalty", mod(in, V_DEFENSE), 0);
}

// A weapon as 3.5 made it, from today's template
static struct item old_weapon(int kind, int tier, int quality) {
    struct item in;
    char name[40];

    snprintf(name, sizeof(name), "%s%dq%d", v3[kind].name, tier, quality + 1);
    in = template("zones/generic/weapons.itm", name);
    memset(in.mod_index, 0, sizeof(in.mod_index));
    memset(in.mod_value, 0, sizeof(in.mod_value));
    in.mod_index[0] = V_WEAPON;
    in.mod_value[0] = v3[kind].old + tier * 10 + material[quality];
    in.mod_index[1] = V_DEFENSE;
    in.mod_value[1] = 1 - 2 * tier;
    return in;
}

static void test_tables(void) {
    static const struct {
        char *file, *name;
        int points, skill, need, old, defense;
    } special[] = {
        {"zones/2/below2_generic.itm", "moonie_spear", 31, V_TWOHAND, 20, 446, -9},
        {"zones/2/below2_generic.itm", "treasure_35", 41, V_DAGGER, 30, 398, -1},
        {"zones/2/below2_generic.itm", "treasure_36", 44, V_SWORD, 30, 404, -1},
        {"zones/2/below2_generic.itm", "treasure_40", 5, V_DAGGER, 1, 398, -1},
        {"zones/2/below2_generic.itm", "treasure_53", 5, V_DAGGER, 1, 398, -1},
        {"zones/15/swamp.itm", "hardsword", 84, V_SWORD, 70, 0, 0},
        {"zones/16/forest.itm", "holy_dagger", 61, V_DAGGER, 50, 0, 0},
        {"zones/22/lab5.itm", "lab5_manslayer", 24, V_DAGGER, 1, 0, 0},
        {"zones/22/lab5.itm", "lab5_sword", 34, V_SWORD, 1, 0, 0},
        // not in Astonia 3: worth a sword of their tier
        {"zones/36/Caligar_Weapons.itm", "spear5q1", 48, V_TWOHAND, 40, 444, -9},
        {"zones/36/Caligar_Weapons.itm", "spear6q1", 58, V_TWOHAND, 50, 454, -11},
        {"zones/36/Caligar_Weapons.itm", "spear6q2", 60, V_TWOHAND, 50, 456, -11},
        {"zones/36/Caligar_Weapons.itm", "spear7q2", 70, V_TWOHAND, 60, 466, -13},
    };
    struct item in;
    char name[60];
    int kind, tier, q, n, place;

    for (kind = 0; kind < 4; kind++) {
        for (tier = 1; tier <= 10; tier++) {
            for (q = 0; q < 3; q++) {
                snprintf(name, sizeof(name), "%s%dq%d", v3[kind].name, tier, q + 1);
                in = template("zones/generic/weapons.itm", name);
                same_weapon(name, &in, v3[kind].value[tier - 1][q], v3[kind].skill, tier_skill[tier - 1]);
                expect(name, "counts as made today", weaponrule_convert(&in), 0);

                in = old_weapon(kind, tier, q);
                strcat(name, " from 3.5");
                expect(name, "is converted", weaponrule_convert(&in), 1);
                same_weapon(name, &in, v3[kind].value[tier - 1][q], v3[kind].skill, tier_skill[tier - 1]);
                expect(name, "only once", weaponrule_convert(&in), 0);
            }
        }
    }

    for (n = 0; n < (int)ARRAYSIZE(special); n++) {
        in = template(special[n].file, special[n].name);
        same_weapon(special[n].name, &in, special[n].points, special[n].skill, special[n].need);
        expect(special[n].name, "counts as made today", weaponrule_convert(&in), 0);
        if (!special[n].old) continue;
        weaponrule_need(&in, &place);
        in.mod_value[0] = special[n].old;
        in.mod_index[place] = V_DEFENSE;
        in.mod_value[place] = special[n].defense;
        expect(special[n].name, "3.5's is converted", weaponrule_convert(&in), 1);
        same_weapon(special[n].name, &in, special[n].points, special[n].skill, special[n].need);
    }
}

static void test_convert(void) {
    struct item in, was;

    // enhanced: other mods, their order, name, quality and value stay
    was = old_weapon(2, 2, 2);
    strcpy(was.name, "Sword of the Hawk");
    was.mod_index[2] = V_SWORD, was.mod_value[2] = 9;
    was.mod_index[3] = V_ATTACK, was.mod_value[3] = 9;
    was.mod_index[4] = V_STR, was.mod_value[4] = 9;
    was.quality = 1200, was.complexity = 1000, was.value = 777, was.min_level = 21, was.needs_class = 9;
    in = was;
    expect("enhanced sword", "is converted", weaponrule_convert(&in), 1);
    same_weapon("enhanced sword", &in, 24, V_SWORD, 10);
    in.mod_index[1] = was.mod_index[1], in.mod_value[1] = was.mod_value[1];
    in.mod_value[0] = was.mod_value[0];
    expect("enhanced sword", "nothing else changed", memcmp(&in, &was, sizeof(in)), 0);

    // quest weapons that kept Astonia 3's numbers in 3.5
    in = template("zones/15/swamp.itm", "hardsword");
    in.mod_value[0] = 84;
    expect("old hardsword", "is converted", weaponrule_convert(&in), 1);
    same_weapon("old hardsword", &in, 84, V_SWORD, 70);

    // Ruby's sword: tier 3 by its Defense penalty
    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_WNRHAND | IF_SWORD | IF_NOENHANCE;
    in.sprite = 10384;
    in.mod_index[0] = V_WEAPON, in.mod_value[0] = 430;
    in.mod_index[1] = V_DEFENSE, in.mod_value[1] = -5;
    in.mod_index[2] = V_TACTICS, in.mod_value[2] = 12;
    expect("Ruby's sword", "is converted", weaponrule_convert(&in), 1);
    same_weapon("Ruby's sword", &in, 34, V_SWORD, 20);
    expect("Ruby's sword", "keeps its mod", mod(&in, V_TACTICS), 12);

    // gloves lose their value of 3.5; weaponrule_handless() does the rest
    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_WNRHAND;
    in.sprite = 51617;
    in.mod_index[0] = V_WEAPON, in.mod_value[0] = 375;
    in.mod_index[1] = V_PARRY, in.mod_value[1] = 5;
    expect("gloves", "are converted", weaponrule_convert(&in), 1);
    expect("gloves", "no weapon value", mod(&in, V_WEAPON), 0);
    expect("gloves", "keep their mod", mod(&in, V_PARRY), 5);

    // weapon spells of monsters and anything else stay as they are
    memset(&in, 0, sizeof(in));
    in.flags = IF_USED;
    in.mod_index[0] = V_WEAPON, in.mod_value[0] = 446;
    expect("weapon spell", "stays", weaponrule_convert(&in), 0);

    // outside the dense pentagrams, in the units of 3.5: 396 and a bit for a sword
    expect("a sword of 104 points", "elsewhere", weaponrule_elsewhere(2080, 0), 500);
    expect("no weapon", "elsewhere", weaponrule_elsewhere(0, 0), 0);
    expect("untrained fists", "elsewhere", weaponrule_elsewhere(80, 1), 80);
    expect("trained fists", "elsewhere", weaponrule_elsewhere(1800, 1), 486);

    expect("fists", "untrained", weaponrule_fists(0), 0);
    expect("fists", "81", weaponrule_fists(81), 40 * 20);
    expect("fists", "at most 90", weaponrule_fists(250), 90 * 20);
}

// ----- Hand to Hand is gone (docs/no-hand-to-hand.md) -----

static struct item gloves(const char *name, const char *description, int level, int sprite) {
    struct item in;

    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_TAKE | IF_WNRHAND;
    in.sprite = sprite;
    in.min_level = level;
    strcpy(in.name, name);
    strcpy(in.description, description);
    return in;
}

static void text_is(const char *name, const char *got, const char *want) {
    checks++;
    if (!strcmp(got, want)) return;
    failures++;
    printf("FAIL %s: '%s', not '%s'\n", name, got, want);
}

static void test_handless(void) {
    struct item in, was;
    char name[60];
    int level, tier;

    in = gloves("Pair of Gloves", "A pair of gloves.", 0, 51617);
    expect("plain gloves", "are converted", weaponrule_handless(&in), 1);
    same_weapon("plain gloves", &in, 7, V_DAGGER, 1);
    expect("plain gloves", "picture", in.sprite, 10180);
    expect("plain gloves", "a dagger", (in.flags & IF_WEAPON) == IF_DAGGER, 1);
    text_is("plain gloves", in.name, "Dagger");
    text_is("plain gloves", in.description, "A dagger.");
    expect("plain gloves", "only once", weaponrule_handless(&in), 0);

    // found ones, of every level: the tier never asks for more than the level, and the numbers are those of a dagger made today
    for (level = 0; level < 130; level++) {
        in = gloves("Pair of Gloves", "Strong Pair of Gloves of Parry.", level, 51617);
        in.mod_index[0] = V_PARRY, in.mod_value[0] = 9;
        in.quality = 900, in.complexity = 800, in.value = 77;
        was = in;
        expect("gloves", "are converted", weaponrule_handless(&in), 1);
        tier = min(10, level / 10 + 1);
        snprintf(name, sizeof(name), "dagger%dq2", tier);
        was = template("zones/generic/weapons.itm", name);
        same_weapon(name, &in, mod(&was, V_WEAPON) / WEAPON_POINT, V_DAGGER, mod(&was, -V_DAGGER));
        expect(name, "picture", in.sprite, was.sprite);
        expect(name, "no more than the level", mod(&in, -V_DAGGER) <= max(1, level), 1);
        expect(name, "keeps the stat", mod(&in, V_PARRY), 9);
        expect(name, "keeps what it is worth", in.quality == 900 && in.complexity == 800 && in.value == 77 && in.min_level == level, 1);
        text_is(name, in.description, "Strong Dagger of Parry.");
    }

    // Ruby's
    in = gloves("Gloves", "A pair of gloves, bearing the inscription 'Ruby'.", 25, 51616);
    in.mod_index[2] = V_HAND, in.mod_value[2] = 7;
    in.mod_index[3] = V_STR, in.mod_value[3] = 7;
    expect("Ruby's gloves", "are converted", weaponrule_handless(&in), 1);
    same_weapon("Ruby's gloves", &in, 27, V_DAGGER, 20);
    expect("Ruby's gloves", "Hand to Hand", mod(&in, V_HAND), 0);
    expect("Ruby's gloves", "Dagger", mod(&in, V_DAGGER), 7);
    expect("Ruby's gloves", "Strength", mod(&in, V_STR), 7);
    text_is("Ruby's gloves", in.name, "Dagger");
    text_is("Ruby's gloves", in.description, "A dagger, bearing the inscription 'Ruby'.");

    // the stat on other things
    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_TAKE | IF_WNRRING | IF_WNLRING;
    in.mod_index[0] = V_HAND, in.mod_value[0] = 12;
    strcpy(in.name, "Ring");
    strcpy(in.description, "Strong Ring of Hand to Hand.");
    was = in;
    expect("ring", "is converted", weaponrule_handless(&in), 1);
    expect("ring", "Attack", mod(&in, V_ATTACK), 12);
    text_is("ring", in.description, "Strong Ring of Attack.");
    expect("ring", "only once", weaponrule_handless(&in), 0);
    in = was;
    in.mod_index[1] = V_ATTACK, in.mod_value[1] = 5;
    expect("ring with Attack", "is converted", weaponrule_handless(&in), 1);
    expect("ring with Attack", "Parry", mod(&in, V_PARRY) == 12 && mod(&in, V_ATTACK) == 5, 1);

    in = template("zones/generic/weapons.itm", "sword3q2");
    in.mod_index[2] = V_HAND, in.mod_value[2] = 4;
    expect("sword", "is converted", weaponrule_handless(&in), 1);
    expect("sword", "Sword", mod(&in, V_SWORD), 4);
    expect("sword", "stays what it is", in.sprite == template("zones/generic/weapons.itm", "sword3q2").sprite && mod(&in, -V_SWORD) == 20, 1);

    // spells of monsters, and everything without the skill
    memset(&in, 0, sizeof(in));
    in.flags = IF_USED;
    in.mod_index[0] = V_HAND, in.mod_value[0] = 30;
    expect("equipment spell", "stays", weaponrule_handless(&in), 0);
    in = was = template("zones/generic/weapons.itm", "twohanded5q3");
    expect("two-handed sword", "stays", weaponrule_handless(&in) == 0 && !memcmp(&in, &was, sizeof(in)), 1);
}

static void test_wear(void) {
    ch = calloc(2, sizeof(struct character));
    it = calloc(3, sizeof(struct item));
    ch[1].flags = CF_USED | CF_PLAYER | CF_WARRIOR;
    ch[1].level = 20;

    it[1] = template("zones/generic/weapons.itm", "sword3q2");
    ch[1].value[1][V_SWORD] = 19;
    ch[1].value[0][V_SWORD] = 60;
    expect("sword3q2", "refused at Sword 19, whatever the total", can_wear(1, 1, WN_RHAND), 0);
    ch[1].value[1][V_SWORD] = 20;
    expect("sword3q2", "worn at Sword 20", can_wear(1, 1, WN_RHAND), 1);

    // a weapon in the hand that asks for too much stays there at login
    ch[1].value[1][V_SWORD] = 5;
    ch[1].item[WN_RHAND] = 1;
    put_away = 0;
    check_can_wear_item(1);
    expect("too heavy sword in the hand", "stays at login", ch[1].item[WN_RHAND], 1);
    expect("too heavy sword in the hand", "keeps its requirement", mod(it + 1, -V_SWORD), 20);
    expect("too heavy sword in the hand", "can't be put on again", can_wear(1, 1, WN_RHAND), 0);

    it[1].min_level = 40; // anything else wrong still puts it into the backpack
    check_can_wear_item(1);
    expect("sword of level 40", "taken off at login", ch[1].item[WN_RHAND] == 0 && put_away == 1, 1);
}

int main(void) {
    test_tables();
    test_convert();
    test_handless();
    test_wear();

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
