/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Kinds of pentagram demons, Astonia 4: small ones in packs, big ones with a
 * heavy blow that can be stepped out of, casters that keep their distance.
 * A demon is made from its zone template (penterN) and then changed into its
 * kind, so level, class (missions, first kills) and loot stay those of the
 * template.
 *
 * One pentagram calls one group, more demons with less life than 3.5's, that
 * pay as in Astonia 3 ("dense pents"). The switch is pents_dense: config
 * dense_pents, env AS35_DENSE_PENTS, /pents for one area. Off: 3.5's one
 * demon per pentagram with 3.5's rules.
 *
 * All rules and numbers are here and in demonkind.c (pure,
 * tests/unit/demonkind_test.c), read by tools/builds/demons.py too. The
 * game's side is demonkind_hook.c, the behaviour is in pents.c.
 */

#ifndef DEMONKIND_H
#define DEMONKIND_H

#define DEMONKIND_NONE 0 // 3.5's demon
#define DEMONKIND_SMALL 1
#define DEMONKIND_BIG 2
#define DEMONKIND_CASTER 3
#define DEMONKIND_ICE 4 // the ice pentagrams' caster: 3.5's ice demon with Freeze, Lightning and Warcry
#define DEMONKIND_LORD 5 // the lord at the end of a governor's mission (missionlord.c), called by no pentagram
#define DEMONKINDS 6

#define DEMONKIND_GROUP 5 // most demons one pentagram calls

// ----- dense pents, the numbers that are not in the tables -----
#define DENSE_REFILL 25 // an empty pentagram calls the next group with one timer call in so many, one every 2 to 7 s
#define CLASSIC_REFILL 35 // 3.5
#define DENSE_ANYSLOT 4 // one magic item in so many is of any slot, armor and weapons included (3.5: jewellery, belt, boots)
#define DENSE_GEAR 2000 // one group in so many carries a piece of demon armor
// ----- more demons for parties (party.h) -----
// Groups a pentagram calls on top of its own one when a member of a party touches it, in percent for 2 to 6 members who are near and
// fighting: 250 is two, and a third every other time. The demons themselves never change. tools/builds/partymore.py says what comes of it.
#define PARTY_MORE {200, 300, 400, 500, 600}
#define MORE_AT_ONCE 150 // percent of the members who fight: so many groups at once, its own included, the others follow when there is room
#define MORE_GROUPS (PARTY_MAX * MORE_AT_ONCE / 100) // so many at most, with party.h
#define MORE_RESERVE 128 // characters kept free: the usual groups come first
#define MORE_IDLE 256 // and so many are left free by pentagrams that fill up untouched, so that there is room for parties in Earth too
#define MORE_STRANGER 26 // nobody else may be this near (a straight tile is 2): demons notice players at 20 and come 3 tiles from the pentagram
#define MORE_WAIT (30 * TICKS) // those still to come don't any more when all have been dead this long
#define MORE_LEAVE (30 * TICKS) // and those who came for a party leave when no player has been within MORE_ALONE this long
#define MORE_ALONE 40 // as far as demons follow somebody

#define DENSE_RESERVE 64 // characters kept free for players and their company: no groups are called beyond that

// 3.5's demon, and what clients see that didn't say they know the kinds
#define DEMON_SPRITE 27
#define FIRE_DEMON_SPRITE 157 // area 8's fire demons and area 37's rock demons have it too
#define ICE_DEMON_SPRITE 39
#define HELL_DEMON_SPRITE 361 // Astonia 3's
#define DEMONKIND_SPRITE 700 // small, big, caster of earth, then of fire (703), then of ice (706)
#define DEMONLORD_SPRITE 709 // the lords of earth, fire (710) and ice (711)
#define HELLKIND_SPRITE 712 // small, big, caster of Hell
#define HELLLORD_SPRITE 715 // and its lord

#define ELITE_SPRITE 720 // elites of the random dungeons: skeleton knight, mage of fire, of lightning, of frost, runner, warded skeleton
#define ELITE_SPRITES 22 // and of the mine: iron golem 726, ember, lodestone and frost golem, tunnel stalker, crystal golem, and its boss, the stone golem, 732; of the robbers' den: 733 to 738, its chief 739 and his two guards

// what a client says it can draw, the byte of EXT_CL_KINDS
#define KNOWS_KINDS 1 // 700 to 708
#define KNOWS_LORDS 2 // the lords' sprites too; clients from before them say 1
#define KNOWS_HELL 3 // Hell's too, 712 to 715; those that don't are shown the kinds and the lord of fire
#define KNOWS_ELITES 4 // the crypt's elites: the knight and the mages, 720 to 723
#define KNOWS_ELITES_2 5 // and the runner and the warded one, 724 and 725
#define KNOWS_MINE 6 // 726 to 732
#define KNOWS_DEN 7 // 733 to 741
#define KNOWS_MOST KNOWS_DEN

struct demonkind_rule {
    int sprite; // for earth demons, 0: none of its own; see demonkind_sprite()
    int hp; // percent of the template's
    int mana; // percent of the template's, 0: no fireballs
    int armor; // added to the armor value, 20 are one point
    int weapon; // added to the weapon value, 20 are one point
    int speed; // added to the Speed from attributes, instead of the speed skill
    int attack; // percent of the template's, 0: hits like a mage
    int worth; // kill exp in percent of Astonia 3's for the level
};

struct demonkind_group {
    int weight; // of 100
    int kind[DEMONKIND_GROUP]; // DEMONKIND_NONE: nobody
};

extern const struct demonkind_rule demonkind_rule[DEMONKINDS];
extern const struct demonkind_group demonkind_group[];
extern const int demonkind_groups;

// Which group a roll of 0 to 99 calls.
const struct demonkind_group *demonkind_pick(int roll);

// For tests, "/pents group 2 20": a pentagram a god touches calls this group
// (1 is the first of the table) at this level, in place of the one that is
// there. 0: as rolled, for the group or the level. Nobody else's touch and no
// timer is changed. Not saved. Returns 0 if there is no such group.
int demonkind_choose(int group, int level);
const struct demonkind_group *demonkind_chosen(void); // NULL: none, as always without the command
int demonkind_chosen_template(int pentagram); // the number in penter<nr>, -1: as rolled

// The pentagram areas: earth 4, fire 7, ice 9 and Hell. One of another number behaves like no pentagram area at all.
#define HELL_AREA 27
int pent_area(int area);

#define PENTER_LEVEL 5 // the level of a demon penter<nr> is nr and this

// How many groups on top for so many members, roll 0 to 99.
int demonkind_more(int members, int roll);

// Change raised values (ch.value[1]) of a template demon to those of a kind.
void demonkind_values(int kind, short *value);

// Kill exp of a demon of this kind and level for a killer of that level.
int demonkind_exp(int kind, int level, int killer);

// Which of the ten kinds of armor and weapons (armor1q3 ... armor10q3) a demon of this level may carry, as in Astonia 3.
int demonkind_tier(int level);

// Demon armor comes in three strengths, 1 to 3.
int demonkind_gear(int level);

// The sprite of a kind made from a demon with this sprite, unchanged if it is no demon of the pentagrams.
int demonkind_sprite(int sprite, int kind);

// The sprite a client gets for a character or a body lying on the ground. knows: 0, KNOWS_KINDS, KNOWS_LORDS or KNOWS_HELL.
int demonkind_look(int sprite, int knows);
int demonkind_look_body(int sprite, int knows);
int demonkind_is_sprite(int sprite); // a demon of the pentagrams, any kind

// ----- the heavy blow -----
#define SMASH_TICKS 42 // from the first move to the impact: enough for two steps
#define SMASH_PAUSE 144 // ticks from one to the next
#define SMASH_RADIUS 1 // around the tile the victim stood on

// Damage before armor, in POWERSCALE, of somebody of this level whose average ordinary blow does blow.
int demonkind_smash(int blow, int level);

// ----- Hell's bosses, one behind a door in each section -----
#define HELLBOSS_CLASS 404 // to 411, zones/27/hell_boss.chr
#define HELLBOSS_CLASSES 8
#define HELLBOSS_HEALTH 300 // percent of a big one's

// ----- casters -----
#define CASTER_NEAR 3 // steps, closer than this he backs off
#define CASTER_FAR 8 // steps, further than this he comes closer
#define CASTER_BACKOFF 48 // ticks he backs off at most
#define CASTER_STAND 144 // ticks before he may do so again: until then he can be caught

// May he back off at this tick? *from is when he last began to, 0 for never; starts a new retreat if he may.
int demonkind_may_backoff(int *from, int now);

// ----- the game's side, demonkind_hook.c -----
extern int pents_dense; // the switch
extern int party_pents; // more demons for parties. Config party_pents, env AS35_PARTY_PENTS
int pents_dense_here(void); // on, and this is a pentagram area

struct demonkind_data { // DRD_DEMONKIND, on the demon
    int kind;
    int smashed; // tick of the last heavy blow
    int backoff; // tick at which he began to back off
    int mate[DEMONKIND_GROUP - 1], serial[DEMONKIND_GROUP - 1]; // the others of his group
};

void demonkind_make(int cn, int kind); // cn is on the map, with the template's values
void demonkind_boss(int cn); // a big one with more health
void demonkind_mates(const int *cn, int cnt); // these came together
int demonkind_of(int cn);
int demonkind_score(int cn, int score, int killer); // kill exp of a character for a killer of that level, 0 nobody; score: what 3.5 pays
int demonkind_special(int level); // instead of a magic item the template gives: one of any slot now and then, else 0
int demonkind_armor(int level); // now and then a piece of demon armor, else 0
int demonkind_anyslot(int level); // the same two without the dice
int demonkind_piece(int level);
int demonkind_counts(int cn); // does this death count for a mission? One group counts once, with its last demon
// What a big one (his heavy blow) or a caster (distance, fireballs) does before the common driver. Returns 1 if he is acting.
// smashed and backoff are his memory, 0 at first.
int demonkind_fight(int cn, int is_big, int *smashed, int *backoff);
int demonkind_step_away(int cn, int co); // one step back from him, 0: in a corner
void demonkind_knows(int nr, const unsigned char *data, int len); // EXT_CL_KINDS

// Telemetry, one line a minute in the pentagram areas while demons die: docs/telemetry.md "pents"
void pentstat_swing(int cn, int co, int dam, int direct); // cn swung at co
void pentstat_kill(int cn, int killer); // before the exp is given out
void pentstat_more(void); // a group came for a party
void pentstat_flush(void); // write it now
void pentstat_tick(void);

#endif
