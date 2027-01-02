/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Gear for new characters (Astonia 4): everybody starts with a plain full set
 * of his class, and gets the next one from Ishtar at levels 3, 5, 10, 15 and
 * 20: jewellery and a weapon for what he trained, armor of better metal,
 * potions and a recall scroll. Each once in a character's life.
 *
 * A gift is bound to the account, is worth nothing, and its
 * bonuses stay below the best a character of that level may wear.
 *
 * It can be enhanced and welded like gear he found. From then on it is his own,
 * and no later gift takes its place.
 *
 * starter.c holds the rules and every number (tests/unit/starter_test.c),
 * starter_hook.c gives the things. docs/starter-gear.md
 */

#ifndef STARTER_H
#define STARTER_H

struct item;

#define STARTER_PIECES 11 // most pieces of gear in one gift
#define STARTER_THINGS 8 // most potions and scrolls

struct starter_ppd {
    int given; // how many of the gifts below he has had or missed, the start counts as the first. 0: a character from before
    int off; // /gifts off: nothing comes and nothing counts as given
};

struct starter_tier {
    int level; // from here on
    int bonus; // on each piece of jewellery, 0: no jewellery
    int metal; // q of the armor and weapon: 1 iron, 2 steel, 3 mithril. 0: none
    int potions, size; // how many and which, potions3 is 64 points
    int recall; // recall_scrollN, good up to level 5 * N
};

extern const struct starter_tier starter_tier[];
extern const int starter_tiers;

// What decides which things fit him
struct starter_hero {
    unsigned long long flags; // CF_WARRIOR, CF_MAGE
    const short *raised; // ch[].value[1]
    int held; // the weapon skill of what he has in his hand, 0: nothing
};

struct starter_piece {
    char base[40]; // item template
    int slot; // WN_
    int stat, bonus; // 0: plain
};

// Which gift is due, as a place in starter_tier[], -1: none. A character from
// before this existed gets the one of his level if he isn't past the last,
// whoever skipped some only the newest.
int starter_due(int level, int given);

// He casts rather than fights with a weapon. A Seyan'Du: whatever he trained more.
int starter_caster(const struct starter_hero *h);

// The gear and the other things (item templates) of a gift, return how many
int starter_gear(const struct starter_hero *h, int tier, struct starter_piece piece[STARTER_PIECES]);
int starter_things(const struct starter_hero *h, int tier, char thing[STARTER_THINGS][40]);

// Make any item a gift: bound and worth nothing
void starter_mark(struct item *in, unsigned int account);
void starter_convert(struct item *in); // the first gifts couldn't be enhanced
int starter_is_gift(const struct item *in); // gear that was given and not worked on, which a better gift replaces

// What he wears is as good as the gift in every respect, so he needs no gift
int starter_as_good(const struct item *worn, const struct item *gift);

// The gift may take its place: it is an older gift, or plain and no better,
// and if it is a weapon, of the same kind
int starter_may_replace(const struct item *worn, const struct item *gift);

// ----- starter_hook.c -----

void starter_new(int cn); // just created, with what zones/generic/player.chr gives him
void starter_check(int cn); // from the player driver: gives what is due, out of combat
void starter_cmd(int cn, const char *cmd); // /gifts on, off

#endif
