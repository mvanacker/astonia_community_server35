/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Group loot (Astonia 4): when a member of a party (party.h) kills a monster,
 * every member who gets exp for the kill finds loot of his own in the body.
 * Everybody opens it himself and sees only his own share. docs/looting.md has
 * the rules with their numbers.
 *
 * Who may take from a body is decided in one place, container_for() in
 * container.c. A share is a container of its own, so an item lies in exactly
 * one of them, and what happens to the party later changes nothing.
 *
 * In a kill without a party, or with nobody else near, the body holds what the
 * monster carried, except for rare things: whoever slays it rolls for those
 * with his own luck (rareluck.h), as every member of a party does. What the
 * monster was made with counts only if no player killed it.
 */

#ifndef LOOTSHARE_H
#define LOOTSHARE_H

#include "party.h"

// Percent of the usual chance (and of the money) each member gets when 1, 2,
// 3 ... share. The total must grow with every member.
#define LOOTSHARE_PERCENT {100, 90, 82, 75, 69, 64}

#define LOOTSHARE_ITEMS 75 // percent of the area's items in use: above, nothing is made for the others any more
#define LOOTSHARE_BAG 16174 // sprite of what lies on the ground when a monster leaves no body: a bag

#define LOOT_GEAR 5 // one thing in so many of "special_prob" is gear with a stat, the others are potions

#define MAXLOOTRAND 10 // "ritem" lines in a monster's template

// what a monster's template says about chance
struct loot_table {
    int item[MAXLOOTRAND], prob[MAXLOOTRAND]; // template number, of 10000
    int special_prob, special_str; // 1 of special_prob
};

enum {
    LOOT_NONE, // came to the monster some other way: exists once
    LOOT_FIXED, // every monster of this kind carries it: its gear, a key
    LOOT_ROLLED, // "ritem"
    LOOT_SPECIAL, // "special_prob": a potion
    LOOT_RARE // gear with a stat from there, or demon armor: a player's own luck decides
};

// Monster cn was made with item in. tmp: the item's template, 0: copy it as it is.
void loot_mark(int in, int cn, int kind, int tmp);

// What the others roll, if a driver changed what the template gives a monster.
enum {
    LOOTSRC_TEMPLATE,
    LOOTSRC_NOTHING, // it carries nothing: all but the first of a group of demons
    LOOTSRC_DENSE // the first: the template, and what demonkind.h adds
};
void loot_source(int cn, int source);

// For the drivers of monsters that leave no body but drop item[30], when they
// are created: sets CF_ITEMDEATH if there is something to drop.
void loot_on_ground(int cn);

int lootshare_percent(int members);
int lootshare_quest(const struct item *in); // a quest item: rolled once, and then for everybody
int lootshare_whole(const struct item *in); // LOOT_FIXED for every member, not at his percentage: needed to go on, or a stone

// death.c. Monster cn dies by co: remember who shares the kill.
void lootshare_kill(int cn, int co);
// The body is about to be made. In a party's kill: takes out of cn what the
// killer doesn't get and rolls the shares of the others. Returns 1 if cn's
// flags were changed so that a bag is made: use LOOTSHARE_BAG.
int lootshare_die(int cn);
// Put the shares of the others into body in, or do away with them (in 0).
void lootshare_body(int in, int cn);

// Bodies in which player cn has or had a share, near him, for his client.
#define LOOTSHARE_EMPTY 0 // nothing (more) for him
#define LOOTSHARE_LOOT 1
#define LOOTSHARE_TRASH 2 // only things he calls trash (lootrule.h)

struct lootshare_view {
    int in, state;
};
int lootshare_near(int cn, int dist, int trash, struct lootshare_view *list, int max);

#endif
