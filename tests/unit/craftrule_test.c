/*
 * Unit test for src/craftrule.c and src/potionrule.c: what a flask gives is
 * what 3.5 gave, recipes, prices against the templates in zones/, names.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "tool.h"
#include "potionrule.h"
#include "craftrule.h"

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

int elog(const char *format, ...) { return 0; }

// ----- every mix -----

// A sum over what comes out of 4.9 million mixes. The code of 3.5 (alchemy.c
// before this) gave the same, compared one by one, except for Agility,
// Strength and Life, which was Hand to Hand.
#define SUM_35 0xc80ac1ceu
#define RECIPES_35 39

static unsigned int sum = 2166136261u;
static long long mixes, potions;

static void add(unsigned int v) { sum = (sum ^ v) * 16777619u; }

static void mix(const unsigned char *n, const struct potion_sky *sky) {
    struct potion p;
    int k, ok = potion_mix(n, sky, &p);

    mixes++;
    potions += ok;
    if (n[3] == 1 && n[4] == 1 && n[5] == 1 && n[1] + n[2] + n[6] + n[7] == 0) return;
    if (!ok) {
        add(77);
        return;
    }
    for (k = 0; k < 3; k++) add(p.stat[k]), add(p.val[k]);
    add(p.value), add(p.duration), add(p.arch);
}

static void all_mixes(unsigned char *n, int type, int left, const struct potion_sky *sky) {
    int k;

    if (type == POTION_TYPES) {
        mix(n, sky);
        return;
    }
    for (k = 0; k <= left; k++) {
        n[type] = k;
        all_mixes(n, type + 1, left - k, sky);
    }
    n[type] = 0;
}

static void test_mixes(void) {
    static const int skill[] = {0, 5, 10, 15, 20, 25};
    unsigned char n[POTION_TYPES];
    int when, z, r, a, b, c, d;

    for (when = 0; when < 7; when++)
        for (z = 0; z < 6; z++) {
            struct potion_sky sky = {.solstice = when == 1, .equinox = when == 2, .fullmoon = when == 3, .newmoon = when == 4, .hour = when == 5 ? 0 : when == 6 ? 12 : 7, .skill = skill[z]};

            memset(n, 0, sizeof(n));
            all_mixes(n, 1, z == 0 || z == 5 ? 5 : 4, &sky);
            for (r = 0; r < RECIPES_35; r++) // a large flask: two mushrooms, a berry, a stone
                for (a = 8; a < 17; a++)
                    for (b = 8; b < 17; b++)
                        for (c = 17; c < 21; c++)
                            for (d = 20; d < 25; d++) {
                                memset(n, 0, sizeof(n));
                                memcpy(n + 1, potion_recipe[r].flower, POTION_FLOWERS);
                                n[a]++, n[b]++, n[c]++;
                                if (d > 20) n[d]++;
                                mix(n, &sky);
                            }
        }
    check(sum == SUM_35, "%lld mixes, %lld potions: sum %08x instead of %08x", mixes, potions, sum, SUM_35);
}

static void test_flask(void) {
    struct potion_sky sky = {.hour = 7, .skill = 25};
    struct item in;
    struct potion p;
    unsigned char n[POTION_TYPES] = {0};

    memcpy(n + 1, potion_recipe[1].flower, POTION_FLOWERS);
    n[12] = n[17] = 1;
    check(potion_find(n) == 1, "the flowers say which recipe");
    check(potion_mix(n, &sky, &p) && p.duration == 60, "an hour");
    memset(&in, 0, sizeof(in));
    in.drdata[0] = 3;
    potion_fill(&in, &p);
    check(in.drdata[2] == 1 && in.drdata[3] == 60 && in.mod_index[0] == V_TWOHAND && in.mod_value[0] == p.val[0], "the flask has it");
    potion_empty(&in);
    check(in.drdata[0] == 3 && !in.drdata[2] && !in.mod_value[0] && !in.needs_class, "and is empty again");
    n[17] = 0;
    check(!potion_mix(n, &sky, &p), "nothing without a berry");
}

// ----- recipes -----

static int find(const char *text, int *used) {
    static char line[100];
    const char *word[20];
    int words = 0;
    char *p;

    strcpy(line, text);
    for (p = strtok(line, " "); p; p = strtok(NULL, " ")) word[words++] = p;
    return craft_recipe_find(word, words, used);
}

static void test_recipes(void) {
    struct craft_record r = {0};
    int n, m, used, potion;
    char text[120];

    check(potion_recipes < CRAFT_GEAR && CRAFT_GEAR + craft_gears <= CRAFT_RECIPES, "there is room in the record");
    for (n = -5; n < 200; n++) {
        if (!craft_recipe_ok(n)) {
            check(!craft_learn(&r, n, CRAFT_ALL) && !craft_knows(&r, n), "%d is no recipe", n);
            continue;
        }
        check(!craft_knows(&r, n) && craft_learn(&r, n, CRAFT_ALL) && craft_knows(&r, n) && !craft_learn(&r, n, CRAFT_ALL), "%s is learnt once", craft_recipe_name(n));
        check(craft_recipe_price(n) >= 50, "%s has a price", craft_recipe_name(n));
        check(craft_recipe_craft(n) > CRAFT_NONE && craft_recipe_craft(n) < CRAFTS, "%s belongs to a craft", craft_recipe_name(n));
        potion = n < CRAFT_GEAR && potion_recipe[n].stat[1] == -1;
        sprintf(text, "%s%s edyak x3", potion ? "potion " : "", craft_recipe_name(n));
        check((m = find(text, &used)) == n, "%s is found by its name, not %s", text, craft_recipe_name(m));
        for (m = 0; n < CRAFT_GEAR && m < n; m++) check(memcmp(potion_recipe[n].flower, potion_recipe[m].flower, POTION_FLOWERS), "%s and %s are the same flowers", craft_recipe_name(n), craft_recipe_name(m));
    }
    memset(&r, 0, sizeof(r));
    for (n = 0; n < craft_gears; n++) {
        check(craft_gear[n].tiers == 1 || n < 16, "there is room in the message for the tiers of %s", craft_gear[n].name);
        for (m = 1; m <= craft_gear[n].tiers; m++) {
            check(craft_tier(&r, n) == m - 1 && craft_learn(&r, CRAFT_GEAR + n, m) && craft_tier(&r, n) == m && craft_knows(&r, CRAFT_GEAR + n), "%s up to tier %d", craft_gear[n].name, m);
            check(!craft_learn(&r, CRAFT_GEAR + n, m) && !craft_learn(&r, CRAFT_GEAR + n, m - 1), "once");
            check(craft_knows_all(&r, CRAFT_GEAR + n) == (m == craft_gear[n].tiers), "the best tier is all of it");
        }
        check(craft_gear[n].tiers == 1 || !(n & 1) || craft_tier(&r, n - 1) == craft_gear[n - 1].tiers, "the neighbour keeps his");
    }
    check(!r.mastery && !r.dug, "nothing else of the record changes");
    check(find("#68 3", &used) == 68 && used == 1 && find("#63", NULL) == -1, "or by its number");
    check(find("fire", &used) != -1 && used == 1 && !strcmp(craft_recipe_name(find("fire edyak azmey", &used)), "Fire"), "one skill without 'potion'");
    check(!strcmp(craft_recipe_name(find("fire immunity", &used)), "Fire and Immunity") && used == 2, "without 'and'");
    check(find("dagger", &used) >= CRAFT_GEAR && find("potion dagger", &used) < CRAFT_GEAR, "a dagger is a weapon");
    check(!strcmp(craft_recipe_name(find("two-handed sword 3", &used)), "Two-Handed Sword") && used == 2, "two-handed swords");
    check(find("", &used) == -1 && find("x3", &used) == -1 && find("claws", &used) == -1, "no such recipe");
}

// ----- gear -----

// needs and skills of a template, straight from zones/
static int template(const char *name, char *out, size_t size) {
    static const char *const file[] = {"armor", "weapons", "cloth", "ring", "earrings"};
    char path[80], line[200], start[80];
    FILE *fp;
    size_t n;
    int found = 0;

    out[0] = 0;
    sprintf(start, "%s:", name);
    for (n = 0; n < ARRAYSIZE(file) && !found; n++) {
        sprintf(path, "zones/generic/%s.itm", file[n]);
        if (!(fp = fopen(path, "r"))) continue;
        while (fgets(line, sizeof(line), fp)) {
            if (!strncmp(line, start, strlen(start))) found = 1;
            else if (found && line[0] == ';') break;
            if (found && strlen(out) + strlen(line) < size) strcat(out, line);
        }
        fclose(fp);
    }
    return found;
}

static void test_gear(void) {
    struct item in;
    int g, t, k, need[MATS], more[MATS], sum;
    char name[60], text[2000], other[2000], who[80];

    for (g = 0; g < craft_gears; g++) {
        for (t = 1; t <= craft_gear[g].tiers; t++) {
            snprintf(name, sizeof(name), craft_gear[g].item, t);
            check(template(name, text, sizeof(text)), "there is no %s in zones/generic", name);
            check(!strstr(text, "driver=") && !strstr(text, "IF_NOENHANCE"), "%s is a plain base", name);
            for (k = 1; k <= 3 && craft_gear[g].tiers > 1; k++) { // every quality
                static const char *const needs[] = {"req_index=V_SWORD", "req_index=V_TWOHAND", "req_index=V_DAGGER", "req_index=V_STAFF", "mod_index=V_SPEED"};
                static const int value[] = {-V_SWORD, -V_TWOHAND, -V_DAGGER, -V_STAFF, V_SPEED};
                char *p;
                int w, mods = 0;

                name[strlen(name) - 1] = '0' + k;
                if (!template(name, other, sizeof(other))) continue;
                memset(&in, 0, sizeof(in));
                for (w = 0; w < 5; w++)
                    if ((p = strstr(other, needs[w])) && (p = strstr(p, "_value="))) in.mod_index[mods] = value[w], in.mod_value[mods++] = atoi(p + 7);
                check(mods == 1 && craft_gear_tier(&in, g) == t, "%s is of tier %d, not %d", name, t, craft_gear_tier(&in, g));
            }
            check((strstr(text, "needs_class=1") != NULL) <= (craft_gear[g].craft == CRAFT_SMITH), "%s: metal is a smith's", name);
            craft_price(g, t, need);
            for (k = sum = 0; k < MATS; k++) sum += need[k];
            check(sum > 0, "%s costs something", name);
            check((craft_gear[g].craft == CRAFT_SMITH) == (need[MAT_SILVER] > 0), "%s: silver is for smiths", name);
            check(craft_value(g, t) * 2 < need[MAT_SILVER] * 10 + need[MAT_HIDE] * 20 + need[MAT_PART] * 50, "%s: making it and selling it is no income", name);
            if (t > 1) {
                craft_price(g, t - 1, more);
                for (k = 0; k < MATS; k++) check(more[k] <= need[k], "%s costs more than the tier below", name);
            }
        }
    }

    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_TAKE | IF_WNHEAD;
    check(craft_gear_like(&in) == 8, "a hat");
    in.needs_class = 1;
    check(craft_gear_like(&in) == 0, "a helmet");
    in.driver = 5;
    check(craft_gear_like(&in) == -1, "nothing that does something");
    in.driver = 0, in.flags = IF_USED | IF_TAKE | IF_WNRHAND | IF_WNTWOHANDED | IF_STAFF;
    check(craft_gear_like(&in) == 7, "a staff");
    in.flags |= IF_QUEST;
    check(craft_gear_like(&in) == -1, "no quest items");
    in.flags = IF_USED | IF_TAKE | IF_WNLHAND;
    check(craft_gear_like(&in) == -1, "no torches");

    check(!craft_signature(&in, who, sizeof(who)), "not made by anybody");
    craft_sign(&in, 0, 3, "Anabsolutelymuchtoolongnameforaplayerhere");
    check(craft_signature(&in, who, sizeof(who)) && !strncmp(who, "Forged by Anabsolutely", 22) && strlen(who) < 45 && in.value == craft_value(0, 3), "signed: %s", who);
    craft_sign(&in, 8, 1, "Anna");
    check(craft_signature(&in, who, sizeof(who)) && !strcmp(who, "Made by Anna."), "signed: %s", who);
}

static void test_mining(void) {
    int n;

    check(!craft_mining(0) && !craft_mining(-5) && craft_mining(1 << 30) == MINER_MOST, "the ends");
    for (n = 1; n <= MINER_MOST; n++) check(craft_mining(craft_walls(n)) == n && craft_mining(craft_walls(n) - 1) == n - 1, "level %d after %d walls", n, craft_walls(n));
    check(craft_is_animal("Wolf") && craft_is_animal("Swamp Beast King") && !craft_is_animal("Werewolf") && !craft_is_animal("Wolfgang"), "animals");
}

int main(void) {
    test_mixes();
    test_flask();
    test_recipes();
    test_gear();
    test_mining();
    printf("crafts: %d checks, %lld mixes, %d failures\n", checks, mixes, failures);
    return failures != 0;
}
