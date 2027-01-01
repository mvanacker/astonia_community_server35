/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * No limit on raised skills and on what an item gives (Astonia 4). 3.5 stops
 * raising at 100 and items at +20. With the switch on, no_skill_limit in the
 * config, both go on for ever, only the experience and the level an item asks
 * for hold them back; and differences between high skills count in proportion,
 * so that the 10 to 90 percent of skilldiff2percent() are as far apart for a
 * character of 118 as for one of 50. With it off everything is as in 3.5.
 *
 * With it stones, orbs and items also have a strength only and no complexity:
 * a stone is as strong as its kind and the demon who had it, without chance,
 * and an item shows its condition. item_full() (tool.c) says what 100% are.
 *
 * Every number is here. tests/unit/nolimit_test.c, docs/skill-limit.md
 */

#ifndef NOLIMIT_H
#define NOLIMIT_H

#define RAISE_MAX 100 // the limit with the switch off,
#define RAISE_MAX_EARLY 50 // and for who is no arch, always
#define PROFESSION_MAX 50 // professions have their own, always
#define PROFESSION_MAX_EARLY 25
#define RAISE_NO_LIMIT 600 // more than the exp of level 200 buys: no limit

#define PLUS_MAX 20 // what an orb gives an item at most with the switch off
#define ITEM_LEVEL_MAX 200 // with it on: no orb makes an item that nobody could wear

// Up to here on average (the skills of about level 50) a difference between
// two skills counts as it is, above it the same share of it as of the skills.
#define SKILL_SCALE 250
#define MELEE_SKILLS 3 // offense and defense are made of so many skills

#define STONE_STEP 1 // % a magic stone has more per level of the demon above the first of its kind

extern int nolimit_on; // the switch

int raise_limit(int v, int arch); // highest raised value of a skill, attribute or power
int plus_allowed(int plus); // may an item have this +?
int item_level_of(int plus); // level an item asks for with one stat at this +

// Strength of a magic stone. kind: drdata[0] of the four stones, 0x15 to 0x18.
// level: of the demon who had it, 0 for the least of the kind. 0: no such stone.
int stone_strength(int kind, int level);

int skill_difference(int a, int b); // a - b, for skilldiff2percent()
int melee_difference(int offense, int defense); // the same for combat_hit_chance()

#endif
