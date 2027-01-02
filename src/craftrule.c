/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The rules of the crafts, see craftrule.h.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "server.h"
#include "tool.h"
#include "potionrule.h"
#include "craftrule.h"

_Static_assert(sizeof(struct craft_record) == 40, "struct craft_record is a part of struct depot_ppd and can't grow (docs/saves.md)");

const char *const craft_name[CRAFTS] = {"none", "Alchemist", "Smith", "Enhancer"};
const char *const craft_material[MATS] = {"Silver", "Hide", "Demon Part"};

const struct craft_gear craft_gear[] = {
    // name, template, craft, tiers, silver per tier, hides, demon parts, parts per tier
    {"Helmet", "helmet%dq3", CRAFT_SMITH, 10, 120, 0, 0, 0},
    {"Armor", "armor%dq3", CRAFT_SMITH, 10, 240, 0, 0, 0},
    {"Sleeves", "sleeves%dq3", CRAFT_SMITH, 10, 100, 0, 0, 0},
    {"Leggings", "leggings%dq3", CRAFT_SMITH, 10, 100, 0, 0, 0},
    {"Sword", "sword%dq3", CRAFT_SMITH, 10, 200, 0, 0, 0},
    {"Two-Handed Sword", "twohanded%dq3", CRAFT_SMITH, 10, 250, 0, 0, 0},
    {"Dagger", "dagger%dq3", CRAFT_SMITH, 10, 120, 0, 0, 0},
    {"Staff", "staff%dq3", CRAFT_ENHANCER, 10, 0, 0, 10, 5},
    {"Hat", "green_hat", CRAFT_ENHANCER, 1, 0, 20, 0, 0},
    {"Vest", "vest", CRAFT_ENHANCER, 1, 0, 40, 0, 0},
    {"Trousers", "trousers", CRAFT_ENHANCER, 1, 0, 25, 0, 0},
    {"Boots", "boots", CRAFT_ENHANCER, 1, 0, 30, 0, 0},
    {"Belt", "belt", CRAFT_ENHANCER, 1, 0, 20, 0, 0},
    {"Bracelet", "bracelet", CRAFT_ENHANCER, 1, 0, 0, 20, 0},
    {"Amulet", "amulet", CRAFT_ENHANCER, 1, 0, 0, 30, 0},
    {"Earrings", "copper_earrings", CRAFT_ENHANCER, 1, 0, 0, 30, 0},
    {"Ring", "plain_gold_ring", CRAFT_ENHANCER, 1, 0, 0, 25, 0},
};
const int craft_gears = ARRAYSIZE(craft_gear);

static const int material_value[MATS] = {10, 20, 50}; // of one, in silver coins

int craft_recipe_ok(int recipe) {
    return (recipe >= 0 && recipe < potion_recipes) || (recipe >= CRAFT_GEAR && recipe < CRAFT_GEAR + craft_gears);
}

const char *craft_recipe_name(int recipe) {
    if (!craft_recipe_ok(recipe)) return "nothing";
    return recipe >= CRAFT_GEAR ? craft_gear[recipe - CRAFT_GEAR].name : potion_recipe[recipe].name;
}

int craft_recipe_craft(int recipe) {
    if (!craft_recipe_ok(recipe)) return CRAFT_NONE;
    return recipe >= CRAFT_GEAR ? craft_gear[recipe - CRAFT_GEAR].craft : CRAFT_ALCHEMIST;
}

int craft_recipe_price(int recipe) {
    if (recipe >= CRAFT_GEAR) return CRAFT_LESSON_GEAR;
    if (potion_recipe[recipe].stat[2] != -1) return CRAFT_LESSON_POTION * 4;
    if (potion_recipe[recipe].stat[1] != -1) return CRAFT_LESSON_POTION * 2;
    return CRAFT_LESSON_POTION;
}

// Only the letters, without "and": "Fire, Shield and Immunity" is "fireshieldimmunity"
static void letters(char *dst, size_t size, const char *src) {
    size_t len = strlen(dst);

    while (*src) {
        while (*src && !isalnum((unsigned char)*src)) src++;
        if (!strncasecmp(src, "and", 3) && !isalnum((unsigned char)src[3])) {
            src += 3;
            continue;
        }
        while (isalnum((unsigned char)*src)) {
            if (len + 1 < size) dst[len++] = tolower((unsigned char)*src);
            src++;
        }
    }
    dst[len] = 0;
}

int craft_recipe_find(const char *const word[], int words, int *used) {
    char said[100], name[100];
    int n, r;

    if (words > 0 && word[0][0] == '#') { // by number, as the window does
        r = atoi(word[0] + 1);
        if (used) *used = 1;
        return craft_recipe_ok(r) ? r : -1;
    }
    for (; words > 0; words--) {
        said[0] = 0;
        for (n = 0; n < words; n++) letters(said, sizeof(said), word[n]);
        if (!said[0]) continue;
        for (r = CRAFT_RECIPES - 1; r >= 0; r--) { // gear first: a Dagger is a weapon, "potion dagger" the other one
            if (!craft_recipe_ok(r)) continue;
            strcpy(name, r < CRAFT_GEAR && potion_recipe[r].stat[1] == -1 ? "potion" : "");
            letters(name, sizeof(name), craft_recipe_name(r));
            if (strcmp(said, name) && strcmp(said, name + (strncmp(name, "potion", 6) ? 0 : 6))) continue;
            if (used) *used = words;
            return r;
        }
    }
    return -1;
}

int craft_knows_all(const struct craft_record *r, int recipe) {
    return craft_recipe_ok(recipe) && (r->recipe[recipe / 32] >> (recipe & 31) & 1);
}

int craft_tier(const struct craft_record *r, int gear) {
    if (gear < 0 || gear >= craft_gears) return 0;
    if (craft_knows_all(r, CRAFT_GEAR + gear)) return craft_gear[gear].tiers;
    return gear < CRAFT_TIERED ? r->tier[gear / 2] >> (gear & 1) * 4 & 15 : 0;
}

int craft_knows(const struct craft_record *r, int recipe) {
    return recipe >= CRAFT_GEAR ? craft_tier(r, recipe - CRAFT_GEAR) > 0 : craft_knows_all(r, recipe);
}

int craft_learn(struct craft_record *r, int recipe) {
    if (!craft_recipe_ok(recipe) || craft_knows_all(r, recipe)) return 0;
    r->version = CRAFT_VERSION;
    r->recipe[recipe / 32] |= 1u << (recipe & 31);
    return 1;
}

int craft_study(struct craft_record *r, int gear, int tier) {
    int shift = (gear & 1) * 4;

    if (gear < 0 || gear >= craft_gears || tier < 1 || craft_tier(r, gear) >= tier) return 0;
    if (tier >= craft_gear[gear].tiers) return craft_learn(r, CRAFT_GEAR + gear);
    r->version = CRAFT_VERSION;
    r->tier[gear / 2] = (r->tier[gear / 2] & ~(15 << shift)) | tier << shift;
    return 1;
}

void craft_price(int gear, int tier, int need[MATS]) {
    const struct craft_gear *g = craft_gear + gear;

    need[MAT_SILVER] = g->silver * tier;
    need[MAT_HIDE] = g->hide;
    need[MAT_PART] = g->part + g->part_tier * tier;
}

int craft_value(int gear, int tier) {
    int need[MATS], n, sum = 0;

    craft_price(gear, tier, need);
    for (n = 0; n < MATS; n++) sum += need[n] * material_value[n];
    return sum / 10;
}

int craft_gear_like(const struct item *in) {
    int n, metal = 0;

    if (in->driver || (in->flags & (IF_QUEST | IF_LABITEM | IF_NOENHANCE | IF_BONDTAKE | IF_BONDWEAR | IF_MONEY | IF_VOID))) return -1;
    if (!(in->flags & IF_TAKE)) return -1;

    for (n = 0; n < MAXMOD; n++) // plate is heavy, cloth isn't
        if (in->mod_value[n] < 0 && in->mod_index[n] == V_SPEED) metal = 1;
    if (in->needs_class & 1) metal = 1;

    if (in->flags & IF_SWORD) n = 4;
    else if (in->flags & IF_TWOHAND) n = 5;
    else if (in->flags & IF_DAGGER) n = 6;
    else if (in->flags & IF_STAFF) n = 7;
    else if (in->flags & IF_WNRHAND) n = -1;
    else if (in->flags & IF_WNHEAD) n = metal ? 0 : 8;
    else if (in->flags & IF_WNBODY) n = metal ? 1 : 9;
    else if (in->flags & IF_WNARMS) n = metal ? 2 : 13;
    else if (in->flags & IF_WNLEGS) n = metal ? 3 : 10;
    else if (in->flags & IF_WNFEET) n = 11;
    else if (in->flags & IF_WNBELT) n = 12;
    else if (in->flags & IF_WNNECK) n = 14;
    else if (in->flags & IF_WNEARRINGS) n = 15;
    else if (in->flags & (IF_WNLRING | IF_WNRRING)) n = 16;
    else n = -1;

    return n;
}

// A weapon by the skill it asks for, plate by its weight: neither changes when
// it is improved, welded or worn down.
int craft_gear_tier(const struct item *in, int gear) {
    int n, needs = 0, weight = 0, tier;

    if (craft_gear[gear].tiers == 1) return 1;
    for (n = 0; n < MAXMOD; n++) {
        if (in->mod_index[n] == -V_SWORD || in->mod_index[n] == -V_TWOHAND || in->mod_index[n] == -V_DAGGER || in->mod_index[n] == -V_STAFF) needs = in->mod_value[n];
        if (in->mod_index[n] == V_SPEED) weight = -in->mod_value[n];
    }
    if (gear == 0) tier = (weight + 1) / 2;
    else if (gear == 1) tier = (weight + 4) / 5;
    else if (gear < 4) tier = (2 * weight + 2) / 3;
    else tier = needs / 10 + 1;
    return tier < 1 ? 1 : min(tier, craft_gear[gear].tiers);
}

int craft_walls(int mining) { return MINER_WALLS * mining * mining; }

int craft_mining(int dug) {
    int n;

    for (n = 0; n < MINER_MOST && dug >= craft_walls(n + 1); n++);
    return n;
}

void craft_sign(struct item *in, int gear, int tier, const char *maker) {
    in->flags |= IF_MASTERWORK;
    in->value = craft_value(gear, tier);
    memset(in->drdata, 0, sizeof(in->drdata));
    snprintf((char *)in->drdata, CRAFT_MAKER, "%s", maker);
    in->drdata[CRAFT_MAKER] = craft_gear[gear].craft;
}

int craft_signature(const struct item *in, char *buf, size_t size) {
    if (!(in->flags & IF_MASTERWORK)) return 0;
    snprintf(buf, size, "%s by %.*s.", in->drdata[CRAFT_MAKER] == CRAFT_SMITH ? "Forged" : "Made", CRAFT_MAKER - 1, (const char *)in->drdata);
    return 1;
}

int craft_is_animal(const char *name) {
    static const char *const animal[] = {"Wolf", "Dire Wolf", "Bear", "Mama Bear", "Baby Bear", "Forest Bear", "Cave Beast", "Lake Beast", "Swamp Beastling", "Brown Swamp Beast", "Green Swamp Beast", "White Swamp Beast", "Swamp Beast King", "Harpy", "Blue Harpy", "Beast"};
    int n;

    for (n = 0; n < ARRAYSIZE(animal); n++)
        if (!strcasecmp(name, animal[n])) return 1;
    return 0;
}
