/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Higher limits on raised skills and none on what an item gives (Astonia 4).
 * 3.5 stops raising at 100 and items at +20. With the switch on, no_skill_limit
 * in the config, skills go to 120, and for a character with CF_LIMITLESS as far
 * as his experience (a boss of version 4.1 is to give that); items go as far as
 * the level they ask for; and differences between high skills count in proportion,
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

struct item;

#define RAISE_MAX 100 // the limit with the switch off,
#define RAISE_MAX_NEW 120 // and with it on, unless CF_LIMITLESS lifts it,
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

// How many points of an item's strength a unit of silver or gold makes, in
// percent. Gear needs more strength than before, because stronger stones are
// put in where it costs the most; so the mines take about as long as they did.
#define METAL_PERCENT 250

// Gear found has this share of the best + that somebody of the monster's
// level could wear. 0: +1 from everybody, as in 3.5.
#define DROP_PERCENT 70

#define LORD_ESSENCES 1 // in the rare essence of a demon lord. 3 is proposed, docs/skill-limit.md

// What merchants see in strength, in silver pieces: in orbs 1 a point, about
// what the best stones are worth themselves (3.5: 10), in gear 10 for what
// any +1 found has and a tenth above it. Else every stone would be worth ten
// times more as soon as it is in an orb, and good drops would be money.
// An item whose strength comes from such a time has IF_NEWWORTH and is counted
// that way for good, whatever the switch says later.
#define VALUE_PLAIN 275

extern int nolimit_on; // the switch

int raise_limit(int v, unsigned long long flags); // highest raised value of a skill, attribute or power for a character with these flags
int plus_allowed(int plus); // may an item have this +?
int item_level_of(int plus); // level an item asks for with one stat at this +

// Strength of a magic stone. kind: drdata[0] of the four stones, 0x15 to 0x18.
// level: of the demon who had it, 0 for the least of the kind. 0: no such stone.
int stone_strength(int kind, int level);

int metal_strength(int units); // what so much silver or gold adds
int metal_units(int strength); // how much is needed for it

int drop_plus(int level, int stats); // + of gear with so many stats, found with a monster of this level
int lord_essences(void);
int orb_value(int strength, int new_worth);
int gear_value(int strength, int new_worth);
void strength_convert(struct item *in); // a stone or an orb from before the switch. Doing it twice changes nothing
void set_worth(struct item *in); // the value of an orb or gear, after its strength has changed

int skill_difference(int a, int b); // a - b, for skilldiff2percent()
int melee_difference(int offense, int defense); // the same for combat_hit_chance()

#endif
