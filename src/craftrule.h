/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Crafts (Astonia 4, docs/crafts.md): every number and the rules that need no
 * world. Unit test: tests/unit/craftrule_test.c. What happens in the game is
 * in craft.c, the messages to clients are in craftnet.c.
 */

#ifndef CRAFTRULE_H
#define CRAFTRULE_H

#include <stddef.h>

struct item;

enum { CRAFT_NONE,
       CRAFT_ALCHEMIST,
       CRAFT_SMITH,
       CRAFT_ENHANCER,
       CRAFTS };
extern const char *const craft_name[CRAFTS];

enum { MAT_SILVER, // units, as the Mine gives them
       MAT_HIDE,
       MAT_PART,
       MATS };
extern const char *const craft_material[MATS];

// ---- the numbers ----

#define CRAFT_RANGE 3 // tiles: this near a master lends his mastery
#define CRAFT_LEVEL 20 // for choosing a mastery
#define CRAFT_CHANGES 1 // how often an account can change it
#define CRAFT_CHANGE_ESSENCE 20
#define CRAFT_PROF 25 // what a master counts for, in points of 3.5's professions
#define CRAFT_WELD_PERCENT 75 // of the essences, with a smith
#define CRAFT_UNBIND_LOSS 15 // percent of the +, with an enhancer
#define CRAFT_WEAR 2 // masterwork wears this many times slower
#define CRAFT_HIDE 4 // 1 in so many animals has a hide
#define CRAFT_PART 10 // 1 in so many demons has a part
#define CRAFT_BOOK_ANIMAL 1000
#define CRAFT_BOOK_DEMON 4000
#define CRAFT_MOST 50 // at once
#define CRAFT_LESSON_GEAR 50 // gold, from a professor
#define CRAFT_LESSON_POTION 50 // gold, twice that for two skills and again for three
#define CRAFT_ORBS 0 // 1: an enhancer makes one orb of a skill out of three. Off until the list of orbs is settled

#define MINER_WALLS 8 // mining level n after this many walls times n * n
#define MINER_MOST 25

// ---- what an account knows, in its depot (struct depot_ppd) ----

#define CRAFT_VERSION 1
#define CRAFT_GEAR 64 // recipes: potions from 0 (potionrule.h), gear from here
#define CRAFT_RECIPES 96
#define CRAFT_TIERED 16 // only so many kinds of gear can have tiers

struct craft_record {
    unsigned char version; // 0: never used, all zero
    unsigned char mastery; // CRAFT_...
    unsigned char changes; // of the mastery
    unsigned char miner; // 1: a Miner's points of 3.5 were counted, that happens once
    unsigned int recipe[CRAFT_RECIPES / 32];
    int dug; // walls in the mines
    unsigned char tier[CRAFT_TIERED / 2]; // 4 bits for each of the first kinds of gear: studied up to this tier. Who knows the whole kind has its bit in recipe[]
    int later[3]; // 0, for the gathering skills
};

// The order is saved in recipe[], only ever add at the end.
struct craft_gear {
    const char *name;
    const char *item; // template, with %d for the tier if there are tiers
    int craft;
    int tiers; // 1: only one kind
    short silver; // per tier
    short hide, part;
    short part_tier; // more for every tier
};
extern const struct craft_gear craft_gear[];
extern const int craft_gears;

int craft_recipe_ok(int recipe); // is there one with this number?
const char *craft_recipe_name(int recipe);
int craft_recipe_find(const char *const word[], int words, int *used); // the longest name these words begin with, -1: none
int craft_recipe_craft(int recipe);
int craft_recipe_price(int recipe); // of a lesson, in gold
int craft_knows(const struct craft_record *r, int recipe); // gear: at least one tier of it
int craft_knows_all(const struct craft_record *r, int recipe);
int craft_tier(const struct craft_record *r, int gear); // the highest he can make, 0: none
int craft_learn(struct craft_record *r, int recipe); // the whole kind. 0: he knew
int craft_study(struct craft_record *r, int gear, int tier); // up to this tier. 0: he knew

void craft_price(int gear, int tier, int need[MATS]);
int craft_value(int gear, int tier); // what a shop thinks of it, in silver
int craft_gear_like(const struct item *in); // which kind of gear this is, -1: none of them
int craft_gear_tier(const struct item *in, int gear); // and of which tier

int craft_mining(int dug); // 0 .. MINER_MOST
int craft_walls(int mining); // for this level

// A masterwork base: no stats, slower wear, the maker's name.
#define CRAFT_MAKER 31 // bytes for the name with its 0
void craft_sign(struct item *in, int gear, int tier, const char *maker);
int craft_signature(const struct item *in, char *buf, size_t size); // "Forged by X.", 0: not masterwork

int craft_is_animal(const char *name); // leaves hides

#endif
