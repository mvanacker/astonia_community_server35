/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Kinds of pentagram demons, Astonia 4: small ones in packs, big ones with a
 * heavy blow that can be stepped out of, casters that keep their distance.
 * A demon is made from its zone template (penterN) and then changed into its
 * kind, so level, class (missions, first kills) and loot stay those of the
 * template.
 *
 * One pentagram calls one group. All rules and numbers are in demonkind.c
 * (pure, tests/unit/demonkind_test.c), read by tools/builds/demons.py too.
 * The game's side is demonkind_hook.c, the behaviour is in pents.c.
 */

#ifndef DEMONKIND_H
#define DEMONKIND_H

#define DEMONKIND_NONE 0 // 3.5's demon
#define DEMONKIND_SMALL 1
#define DEMONKIND_BIG 2
#define DEMONKIND_CASTER 3
#define DEMONKINDS 4

#define DEMONKIND_GROUP 3 // most demons one pentagram calls

// 3.5's demon, and what clients see that didn't say they know the kinds
#define DEMON_SPRITE 27

struct demonkind_rule {
    int sprite; // 703-705 are kept for fire demons, 706-708 for ice demons
    int hp; // percent of the template's
    int mana; // percent of the template's, 0: no fireballs
    int weapon; // added to the weapon value, 20 are one point
    int speed; // added to the Speed from attributes, instead of the speed skill
    int attack; // percent of the template's, 0: hits like a mage
    int worth; // kill exp in percent of the demon's level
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

// Change raised values (ch.value[1]) of a template demon to those of a kind.
void demonkind_values(int kind, short *value);

// Kill exp of a demon of this kind that would pay score as 3.5's demon.
int demonkind_worth(int kind, int score);

// The sprite a client gets for a character or a body lying on the ground.
int demonkind_look(int sprite, int knows);
int demonkind_look_body(int sprite, int knows);
int demonkind_is_sprite(int sprite); // a demon of the pentagrams, any kind

// ----- the heavy blow -----
#define SMASH_TICKS 42 // from the first move to the impact: enough for two steps
#define SMASH_PAUSE 144 // ticks from one to the next
#define SMASH_RADIUS 1 // around the tile the victim stood on

// Damage before armor, in POWERSCALE, of somebody of this level whose average ordinary blow does blow.
int demonkind_smash(int blow, int level);

// ----- casters -----
#define CASTER_NEAR 3 // steps, closer than this he backs off
#define CASTER_FAR 8 // steps, further than this he comes closer
#define CASTER_BACKOFF 48 // ticks he backs off at most
#define CASTER_STAND 144 // ticks before he may do so again: until then he can be caught

// May he back off at this tick? *from is when he last began to, 0 for never; starts a new retreat if he may.
int demonkind_may_backoff(int *from, int now);

// ----- the game's side, demonkind_hook.c -----
struct demonkind_data { // DRD_DEMONKIND, on the demon
    int kind;
    int smashed; // tick of the last heavy blow
    int backoff; // tick at which he began to back off
    int mate[DEMONKIND_GROUP - 1], serial[DEMONKIND_GROUP - 1]; // the others of his group
};

void demonkind_make(int cn, int kind); // cn is on the map, with the template's values
void demonkind_mates(const int *cn, int cnt); // these came together
int demonkind_of(int cn);
int demonkind_score(int cn, int score); // demonkind_worth() for a character
int demonkind_counts(int cn); // does this death count for a mission? One group counts once, with its last demon
void demonkind_knows(int nr, const unsigned char *data, int len); // EXT_CL_KINDS

#endif
