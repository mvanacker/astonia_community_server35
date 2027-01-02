/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Random dungeons in the game (dungeon.h): area 14, runtime/14/random.dll.
 * Who is in which dungeon, building and clearing, shrines, the messages to
 * the client (dungeonlive.c), monsters and the boss (dungeonmob.c).
 */

#ifndef DUNGEONLIVE_H
#define DUNGEONLIVE_H

#include "dungeon.h"
#include "shrine.h"

#define DUNGEON_NOT_COUNTED 255 // pack of a monster the boss called: no bar, no points, no loot, and its exp only the first time
#define CHARS_LEFT 64 // no monsters are made when fewer characters than that are free: players must be able to log in

struct dungeon_mob_data { // DRD_DUNGEONMOB, on monsters and the boss
    unsigned int number; // of his dungeon
    int slot, pack, nr, kind;
    int smashed, backoff; // demonkind_fight()
    // the boss only
    int next, over; // ticker of his next marked attack, and when this one is over
    int marked, hit, called; // the last one, the last one that hit somebody, how often he has called help
    int fought; // ticker of his last fight
    int rest; // and when he last had something to do: made, fought, lost a guard
    int paid; // of his calls for help, those whose helpers paid exp
    int guarded; // his guards were made
    int guard[2], guard_serial[2];
    int sand, run_x, run_y, run_until; // he has thrown his sand, and where he runs and until when at most
    // his guards
    int lord, lord_serial;
};

// called from random.c
void dungeon_tick(void); // about twice a second, by the Apprentice
void dungeon_player(int cn, int first); // once a tick for every player in the area
void dungeon_talk(int cn, int co, int code, char *text); // co said something to the Apprentice cn
void dungeon_item(int in, int cn);
void dungeon_mob(int cn, int ret, int lastact);
void dungeon_boss(int cn, int ret, int lastact);
void dungeon_died(int cn, int co);
void random_shrine_use(int in, int cn, struct shrine_ppd *ppd); // random.c: 3.5's shrines

// between the two files
int dungeon_mob_create(int type, int kind, int level, int size, int x, int y); // 0: no room
void dungeon_slain(int cn, int co, struct dungeon_mob_data *dat); // a monster of a dungeon died by co
int dungeon_players(const struct dungeon_mob_data *dat); // how many it was made for
int dungeon_type(const struct dungeon_mob_data *dat);
int dungeon_far_corner(const struct dungeon_mob_data *dat, int x, int y, int *cx, int *cy); // of the boss's room, from there. 0: none

#endif
