/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Random dungeons of Astonia 4, docs/random-dungeons.md. Rooms instead of
 * 3.5's maze, a boss at the end, for the group that opened it only.
 *
 * Everything to tune is here and in dungeonrule.c (rewards, monsters, old
 * shrines) and dungeongen.c (types, groups of monsters, room shapes). Those
 * two are pure, plain numbers in and out (tests/unit/dungeon_test.c, and
 * tools/builds/dungeonrate.py reads the numbers). dungeonlive.c and
 * dungeonmob.c are the game's side, part of runtime/14/random.dll. The
 * dungeons of 3.5 (random.c) are still there: config new_dungeons 0.
 */

#ifndef DUNGEON_H
#define DUNGEON_H

#include "party.h"

extern int new_dungeons; // server.c, from the config: 0 leaves area 14 to random.c as it was in 3.5

// ---- size ----
#define DUN_SIZE 34 // tiles a side, walls included
#define DUN_COLS 7 // dungeons in a row, and rows, in area 14
#define DUN_EDGE 2 // the first one starts at this x and y
#define DUN_SLOTS (DUN_COLS * DUN_COLS)

// ---- levels ----
#define DUN_LOWEST 10
#define DUN_TOP 250 // no end for a player: the exp of a character ends below 215. What is saved and sent holds a byte
#define DUN_GATE 99 // behind this boss a gate leads to the Wizard of Yendor

// ---- the boss's door ----
#define DUN_SEAL 60 // percent of the monsters to slay until it opens; who was there for so many is paid in full
#define DUN_ELITE_WEIGHT 3 // an elite counts for so many
#define DUN_LOST_TIME 30 // seconds: a monster that can't be made for so long counts as slain

// ---- time, in seconds ----
#define DUN_EMPTY_TIME 600 // nobody inside for so long: it collapses
#define DUN_DONE_TIME 60 // after all rewards are taken
#define DUN_WAIT_TIME 300 // a member who was in there gets so long to come back for his rewards

// ---- pay ----
#define DUN_RUN_TIME 420 // seconds a run is paid for, what tools/builds/dungeonrate.py says one takes
#define DUN_DEMON_ABOVE 4 // the missions he is compared with are against demons so many levels above the dungeon's, up to the governor's strongest
#define DUN_EXP_MOST 1000000000 // an hour: nobody gets there, but an int ends at twice that
#define DUN_FIRST_LEVEL 10 // the boss pays this part of a level as exp the first time, 3.5's shrine of continuity paid a 6th
#define DUN_FIRST_EXP 200 // percent of a run's exp and points the boss pays the first time, if that is more than that part of a level, and than 5 + level / 3 points
#define DUN_FIRST_SHARE 50 // percent of the full pay from which on the first time counts: below that it pays nothing, and is still to be had. The rare shrines want it too
#define DUN_USUAL 65 // percent of the monsters one slays in a run: what those pay themselves is taken off its exp
#define DUN_POT_LEAST 30 // percent of a run's exp that is left at least
#define DUN_WORTH_BELOW 5 // levels a dungeon may be below one's own and still pay points, strength and orbs in full
#define DUN_WORTH_LESS 5 // percent less for each level below that, so nobody races through easy ones for them
#define DUN_PAY_ABOVE 5 // paid as if the dungeon were at most so many levels above one's own
#define DUN_BOSS_SHARE 50 // percent of a run's exp the boss pays, the elites pay the rest:
#define DUN_ELITES_FULL 3 // the first so many a member helps to slay share it evenly,
#define DUN_ELITES_LATER 3 // and every later one pays so many times less: worth a blow, not worth a search
#define DUN_ORB_RUNS 200 // the boss leaves an orb of one skill once in so many runs; an elite so many times DUN_ELITES_FULL, a later one DUN_ELITES_LATER times that
#define DUN_GEAR_RUNS 12 // an item of any slot the same way. The boss always has one the first time
#define DUN_STONES_PERCENT 60 // of the worth of the stones found in the same time in pentagrams

// ---- the shrine: one of these in so many of 1,000 dungeons, and none in the rest ----
#define DUN_SHRINE_WELD 4
#define DUN_SHRINE_OLD 125 // one of 3.5's that work once; none if the opener has used them all
#define DUN_SHRINE_ARMY 400 // these two pay for the dungeons without them too,
#define DUN_SHRINE_ORB 350 // so over many runs the chances change nothing
#define DUN_WELD_DEPTH 40 // welding only from this level on

// ---- the layout ----
#define DUN_ROOMS 32
#define DUN_PACKS 48
#define DUN_MONSTERS 224 // of one dungeon, with the largest group
#define DUN_PACK_SIZE 14
#define DUN_MARKS 8
#define DUN_DECOS 64
#define DUN_THINGS 6 // sprites of each sort a type has to choose from
#define DUN_DOOR_MIN 2 // tiles a door is wide
#define DUN_DOOR_MAX 3

enum { DUN_WALL,
       DUN_FLOOR,
       DUN_DOOR };

// what a mark is, as sent to clients. 1 was the shrine of experience
enum {
    DUNM_MILITARY = 2,
    DUNM_ORB,
    DUNM_WELD,
    DUNM_OLD,
    DUNM_EXIT,
    DUNM_BOSS,
    DUNM_GATE
};

// kinds of monsters, the rows of dun_kind[]
enum { DUNK_NONE,
       DUNK_SWARM,
       DUNK_PLAIN,
       DUNK_BRUTE,
       DUNK_CASTER,
       DUNK_BOSS,
       // elites, each leads a group
       DUNK_FAST,
       DUNK_KNIGHT, // hard to hit
       DUNK_WARDED, // hard for magic
       DUNK_FIRE, // casters, each strong in one school, so that the usual Immunity is not enough
       DUNK_STORM,
       DUNK_FROST,
       // who stands beside a boss
       DUNK_SHIELD,
       DUNK_ARCHER,
       DUNK_KINDS };

// what lies and stands around
enum { DUND_LIGHT,
       DUND_LITTER, // one steps over it
       DUND_BLOCK, // in the way, but lower than one's eyes: the tile counts as a wall
       DUND_TENT, // 3 x 3 tiles of wall, this is the one in their middle
       DUND_FIRE }; // in the way like a block, and light

struct dun_room {
    unsigned char x1, y1, x2, y2; // inside the walls; of a cave the corners of the smallest rectangle around it
    unsigned char doors, shape;
    unsigned char boss, entrance;
};

struct dun_pack {
    unsigned char room, cnt;
    struct {
        unsigned char x, y, kind;
    } m[DUN_PACK_SIZE];
};

struct dun_mark {
    unsigned char x, y, what;
};

struct dun_layout {
    int type, size; // size: players it is for
    unsigned int seed; // the one that made it, after those that were refused
    int tries; // layouts refused before this one
    unsigned char tile[DUN_SIZE][DUN_SIZE]; // [y][x]
    unsigned char zone[DUN_SIZE][DUN_SIZE]; // the room a tile belongs to, from 1 on, 0: none, a door or rock
    int rooms, packs, marks, decos;
    struct dun_room room[DUN_ROOMS];
    struct dun_pack pack[DUN_PACKS];
    struct dun_mark mark[DUN_MARKS]; // the exit and the boss first
    struct {
        unsigned char x, y, what, nr; // DUND_*, which of them
    } deco[DUN_DECOS];
    int monsters; // without the boss
    int units; // what they count for the boss's door, dun_weight()
    int start_x, start_y; // where players arrive
    int seals; // tiles of the only door of the boss's room
    unsigned char seal_x[DUN_DOOR_MAX], seal_y[DUN_DOOR_MAX];
};

enum { DUNL_ROOMS, // rectangles with doors between them
       DUNL_HALLS, // the same, but few and large, with wide doors, tents and crates
       DUNL_CAVES }; // winding tunnels and caves, no doors, dungeoncave.c

// What a type of dungeon is: everything a new one needs, apart from art.
struct dun_type {
    const char *name; // for players, who hear it only inside
    const char *boss_name;
    int boss_element; // LORD_*: whose marked attacks he makes (lordattack.h)
    int calls, helpers; // he calls help so often, at even parts of his life, and so many for one player
    const char *helper; // their template. They are of the kind SWARM
    const char *call; // what he says then
    const char *guard[2]; // who stands beside him from the beginning: kinds SHIELD and ARCHER, NULL: nobody
    int sand; // 1: at half his life he throws sand and runs to another corner
    int layout; // DUNL_*
    int min_rooms, max_rooms;
    int min_room, max_room; // tiles a side, of rectangles
    int wall, walls; // sprites: the first of so many, 9: in squares of 3 x 3 like the floor
    int floor; // the first of 9
    const char *light; // item
    int lights; // of 10 things lying around
    int litter[DUN_THINGS], block[DUN_THINGS]; // sprites, 0: no more
    int blocks; // at most so many of those in a dungeon
    int tent, tents; // sprite of all nine tiles, most of them in a dungeon
    const char *fire; // item, NULL: none
    const struct dun_group *group;
    int groups;
    const char *monster[DUNK_KINDS]; // template of each kind, zones/14
};

struct dun_group {
    int weight; // of 100
    int kind[6]; // DUNK_NONE: nobody
};

extern const struct dun_type dun_type[];
extern const int dun_types;

// extra marks: the shrine, a DUNM_* or 0, and
#define DUNX_GATE 16

// Why a layout was refused, 0: it is good.
enum {
    DUNC_GOOD,
    DUNC_ROOMS, // too few or too many rooms
    DUNC_BOSS, // no fitting room for the boss
    DUNC_CLOSED, // a tile, a shrine or a monster can't be reached
    DUNC_NEAR, // the boss is too near to the entrance
    DUNC_DEADEND, // a long way for nothing
    DUNC_MONSTERS, // too few or too many
    DUNC_EMPTY, // a room without monsters
    DUNC_WAY, // too few or too many of them on the way to the boss
    DUNC_START, // one of them too near to the entrance
    DUNC_SHRINE, // too near to the entrance, or more than one
    DUNC_TIGHT, // too little room to fight the boss
    DUNC_NARROW, // a way of less than 3 tiles, a door of less than 2
    DUNC_ELITES, // too few or too many, or two in one room
    DUNC_CNT
};
extern const char *const dun_check_name[DUNC_CNT];

// ---- what a good layout is ----
#define DUNG_BOSS_WAY 40 // steps from the entrance to the boss at least
#define DUNG_DEADEND 10 // steps into a dead end without a shrine at most, and it is one room
#define DUNG_DEADEND_CAVE 22 // the same with the tunnel that leads to it
#define DUNG_MONSTERS_MIN 60 // for one player
#define DUNG_MONSTERS_MAX 90
#define DUNG_WAY_LEAST 48 // percent of the monsters in the rooms on the shortest way to the boss: about DUN_SEAL,
#define DUNG_WAY_MOST 80 // since some come along from beside it and some are passed
#define DUNG_ELITES 6 // each in a room of its own
#define DUNG_WAY_ELITES 3 // so many of them in rooms on that way,
#define DUNG_WAY_ELITES_MIN 2 // at least these, and no more than
#define DUNG_WAY_ELITES_MAX 4
#define DUNG_START_STEPS 8 // nobody waits closer to the entrance
#define DUNG_SHRINE_STEPS 12 // from the entrance to the shrine
#define DUNG_BOSS_TILES 42 // free tiles in his room

// Makes a layout until one is good. refused[DUNC_CNT] (or NULL) counts the others by reason. 0: none in DUN_TRIES.
#define DUN_TRIES 2000
// The same, a few tries at a time: tries number from to from + tries - 1. 0: none of those
int dun_generate_some(struct dun_layout *l, int type, unsigned int seed, int size, int extra, int from, int tries, int *refused);
int dun_generate(struct dun_layout *l, int type, unsigned int seed, int size, int extra, int *refused);
int dun_make(struct dun_layout *l, int type, unsigned int seed, int size, int extra); // one try, without the check: a DUNC_*
int dun_check(const struct dun_layout *l); // knows nothing of how it was made
int dun_draw_type(int roll); // which type a new dungeon is, all equally often. roll: any number
int dun_roll(int n); // 0 to n - 1, of the seed
int dun_room_at(const struct dun_layout *l, int x, int y); // -1: none
int dun_roomy(const struct dun_layout *l, int nr); // are the ways in this room wide enough? -1: in all of it
int dun_dig_caves(struct dun_layout *l); // dungeoncave.c: tiles, zones, rooms, the boss's with his seal and the entrance with the start. 0: it didn't fit
int dun_steps(const struct dun_layout *l, int x, int y, short dist[DUN_SIZE][DUN_SIZE]); // walking distances from a tile, -1: none; returns the largest

// ---- dungeonrule.c: monsters ----
struct dun_kind {
    int hp; // percent
    int mana; // percent, 0: casts nothing
    int armor, weapon, speed; // added, 20 are one point of armor and weapon
    int attack, parry, immunity; // percent
    int fire, flash, freeze; // percent
};
extern const struct dun_kind dun_kind[DUNK_KINDS];
extern const int dun_size_count[PARTY_MAX + 1], dun_size_hp[PARTY_MAX + 1]; // percent for so many players

int dun_is_elite(int kind);
int dun_weight(int kind); // monsters it counts for on the way to the boss's door

int dun_class(int level); // of a monster, for the first kill of each level (death.c): 500 and on, 701 to 850 above level 100, as 601 to 611 are taken
// Raised values (ch.value[1], only what is in the table) of a monster of this kind, level and group size.
void dun_monster_values(int kind, int level, int size, short *value);

// ---- pay ----
int dun_rate(int level, int have, int worth, int players); // exp an hour of pentagrams with missions gives a member of so many at this level, with "have" military points; worth: percent of the missions' part
int dun_pay_level(int depth, int level);
int dun_need(int monsters); // so many of them (without the boss) open his door
int dun_percent(int slain, int monsters); // of the full pay, for so many slain of so many, the boss included
int dun_run_exp(int depth, int level, int have, int players); // a whole run
int dun_kill_part(int depth, int level, int monsters, int players); // exp a member gets for so many monsters, if so many share them
int dun_pot(int depth, int level, int have, int monsters, int players); // exp of a run without what its monsters pay themselves
int dun_boss_exp(int pot, int percent); // what the boss pays of it every time
int dun_elite_rare(int nth); // the nth elite a member helps to slay (1 is the first): so many times rarer than the boss's are his finds
int dun_elite_exp(int pot, int nth); // and what he pays of it
int dun_first_exp(int depth, int level, int have); // what he pays once, on top
int dun_worth(int depth, int level); // percent, see DUN_WORTH_BELOW
int dun_shrine(int depth, int worth, int old, int roll); // which one a new dungeon has, a DUNM_* or 0. old: there is one left for him; roll: 0 to 99,999
int dun_military(int depth, int level, int players); // points a run is worth, in hundredths
int dun_shrine_military(int depth, int level, int players); // what the shrine of the army gives, in hundredths
int dun_first_military(int depth, int level); // points the boss gives once
int dun_orb_strength(int depth, int level); // for an orb: what a run is worth
int dun_shrine_orb(int depth, int level); // what the shrine of enhancement adds
int dun_level_value(int level);

// ---- old shrines ----
struct dun_old {
    int depth, nr, sprite;
    const char *name;
};
extern const struct dun_old dun_old[];
extern const int dun_olds;
// One of those up to this depth that used (struct shrine_ppd) doesn't have, NULL: none left. roll: any number
const struct dun_old *dun_old_pick(int depth, const unsigned int *used, unsigned int roll);

// ---- who may do what ----
// The highest level somebody may open, from the continuity of the shrines (shrine.h)
int dun_next_level(int continuity);
int dun_may_open(int depth, int continuity);
int dun_unlock(int depth, int continuity); // the new continuity after the boss of depth

struct dungeon_ppd { // DRD_DUNGEON_PPD, saved: changing it needs a migration, see save.h
    unsigned int paid[4]; // levels whose first time is paid, a bit each: up to 127
    unsigned char seen; // continuity when we last looked: what came since is from 3.5's shrines
    unsigned char unused[3];
    int runs; // bosses slain
    unsigned int paid_on[4]; // and from 128 on
};
void dun_sync(struct dungeon_ppd *p, int continuity); // call before looking at paid
int dun_is_paid(const struct dungeon_ppd *p, int depth);
void dun_set_paid(struct dungeon_ppd *p, int depth);

// When an open dungeon closes. All times are ticks of the server.
struct dun_clock {
    int now, tps; // ticks a second
    int empty_since; // 0: somebody is inside
    int done_since; // the boss is dead and there is nothing left to wait for, 0: there is
};
int dun_closes_at(const struct dun_clock *c); // 0: no time set

// ---- messages, docs/random-dungeons.md ----
#define DUNMSG_MAX 1400
#define DUNMSG_VERSION 2 // 2: the boss behind a sealed door, one shrine at most
int dun_msg_start(unsigned char *b, unsigned int number, int first, int level, int x, int y, int players, int type);
// Tiles with a bit in known[y] (x counts from the lowest bit); 0 bytes if there are none
int dun_msg_tiles(unsigned char *b, const struct dun_layout *l, const unsigned long long *known);
struct dun_mark_state {
    int id, x, y, what, flags;
    const char *name;
};
int dun_msg_marks(unsigned char *b, const struct dun_mark_state *m, int cnt);
#define DUNMSG_STATE 12 // bytes
int dun_msg_state(unsigned char *b, int state, int slain, int monsters, int pay, int seconds, int left, int open);
int dun_msg_end(unsigned char *b, int reason);

#endif
