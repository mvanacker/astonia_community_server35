/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * What comes out of a flask (was in alchemy.c), without any world state. Used
 * by the flask itself and by the crafts window (craft.c). docs/crafts.md,
 * unit test: tests/unit/craftrule_test.c, which compares every mix with 3.5's.
 */

#ifndef POTIONRULE_H
#define POTIONRULE_H

struct item;

// Ingredients by drdata[0] of IID_ALCHEMY_INGREDIENT
#define POTION_FLOWERS 7 // 1..7: wis, int, agi, str, life, spirit, endurance
#define POTION_MUSHROOM 8 // 8..16, the stronger the higher
#define POTION_MUSHROOMS 9
#define POTION_BERRY 17 // 17..20: 60, 10, 20 and 30 minutes
#define POTION_BERRIES 4
#define POTION_STONE 21 // 21..24: fire, ice, earth, hell
#define POTION_TYPES 25 // size of the arrays n below, n[0] is not used
#define POTION_MOST 9 // in the largest flask

struct potion_sky {
    int fullmoon, newmoon, solstice, equinox, hour;
    int skill; // of the alchemist, 0 .. 25
};

struct potion {
    short stat[3], val[3]; // stat -1: none
    int power, duration; // minutes
    int value;
    int arch; // for arches only, there is a stone in it
};

struct potion_recipe {
    const char *name;
    unsigned char flower[POTION_FLOWERS];
    short stat[3]; // -1: none
    int divi, value;
};

extern const struct potion_recipe potion_recipe[]; // the order is saved, only ever add at the end
extern const int potion_recipes;
extern const char *const potion_ingredient[POTION_TYPES];

int potion_find(const unsigned char *n); // which recipe has exactly these flowers, -1: none
int potion_power(const unsigned char *n, const struct potion_sky *sky); // of the mushrooms alone, -1: none in it
int potion_duration(const unsigned char *n, double *divi); // -1: no berry in it
int potion_mix(const unsigned char *n, const struct potion_sky *sky, struct potion *p); // 0: nothing useful

void potion_fill(struct item *in, const struct potion *p); // the flask holds it now
void potion_empty(struct item *in); // and now it's empty

#endif
