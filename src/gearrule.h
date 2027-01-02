/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Force weld, unbinding and the shrines of enhancement (Astonia 4): the rules
 * and every number, without any world state (unit test:
 * tests/unit/gearrule_test.c). What the player sees is in gearsmith.c,
 * docs/forceweld.md explains it.
 */

#ifndef GEARRULE_H
#define GEARRULE_H

struct item;

// ---- the numbers ----

#define WELD_MAX_PLUS 20 // the last line of the price table
#define WELD_PARTS 26 // above it (nolimit.h): + x (+ + 1) / this, 17 at +21, 35 at +30
#define WELD_MAX_STATS 3 // on one item
#define WELD_SHRINE_PERCENT 100 // what a weld at a shrine costs, compared to the smith
#define WELD_SHRINE_DEPTH 52 // welding shrines from this depth on weld, the ones above enhance an orb
#define UNBIND_LOSS_PERCENT 25 // of the + of every stat, rounded up; less with a master enhancer (craftrule.h)
#define UNBIND_PLUS_PER_ESSENCE 5 // one essence per 5 of the +, rounded up
#define ORB_SHRINE_PER_DEPTH 100 // strength an orb gains per depth of the shrine

// How much a worn item can give to one stat in the random dungeons and the
// labyrinth: what an item for a character this many levels above (or, if
// negative, below) the depth or the part of the labyrinth may have.
#define CAP_DUNGEON_LEVELS 0
#define CAP_LAB_LEVELS 0

int cap_in_dungeon(int depth);
int cap_in_lab(int level);

int weld_essence(int plus); // Demon Essences for a weld of items at this +
int unbind_essence(int plus);
int unbind_plus(int plus, int loss); // what is left of a stat
int shrine_orb_strength(int depth);

// ---- the rules ----

int is_gear_stat(int v); // a stat that orbs raise, not armor, weapon value, light and so on
int gear_stats(const struct item *in, int stat[]); // fills in up to MAXMOD, returns how many
int gear_plus(const struct item *in); // the + if all its stats have the same, 0: no stats, -1: they differ
int gear_highest(const struct item *in);

enum {
    GEAR_OK,
    GEAR_NO_ITEMS,
    GEAR_SPECIAL, // quest items, tools, items bound to one character
    GEAR_LEFT_HAND,
    GEAR_NOT_YOURS,
    GEAR_SLOT,
    GEAR_NO_STATS,
    GEAR_UNEVEN,
    GEAR_PLUS,
    GEAR_NOT_THERE, // the donor doesn't have this stat
    GEAR_HAS_IT,
    GEAR_FULL,
    GEAR_COMBINATION,
    GEAR_NOT_BOUND,
    GEAR_TOO_WEAK,
    GEAR_TOO_STRONG, // enhanced before all its stats were there
    GEAR_TOO_HIGH, // for a level nobody has
    GEAR_GIFT, // can't be unbound or lent
};
const char *gear_text(int code); // tells the player why not

int gear_normal(const struct item *in, unsigned int account); // GEAR_OK if it is gear like any other and the account may have it

// Can stat go from donor to keep, both held by an account?
int weld_check(const struct item *keep, const struct item *donor, int stat, int any_slot, int account);
void weld_apply(struct item *keep, const struct item *donor, int stat); // binding, name and level come after

// Can an orb of one skill (skillorb.c) put stat on the item? It has none of it,
// and what normal orbs refuse is refused here too.
int orb_check(const struct item *in, int stat, int account);
int orb_plus(const struct item *in); // the + it gets: that of the lowest stat the item has, at least 1
// Strength it takes in magic stones: what orbs of enhancement would have cost
// more with this stat on the item from the start. 0 while no stat is above +1;
// above that it works only without the limits (nolimit.h).
int orb_price(const struct item *in, int stat);
void orb_apply(struct item *in, int stat); // binding, name and level come after

int unbind_check(const struct item *in, int account);
void unbind_apply(struct item *in, int loss); // name and level come after

#endif
