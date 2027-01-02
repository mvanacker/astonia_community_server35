/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Crafts (Astonia 4) in the game: what an account knows, /craft, materials,
 * and who lends his mastery. Numbers and rules are in craftrule.h, messages
 * to clients in craftnet.c, docs/crafts.md explains it.
 */

#ifndef CRAFT_H
#define CRAFT_H

#include <stddef.h>

struct craft_record;
struct item;
struct depot_ppd;
struct potion;
struct potion_sky;

extern int crafts_on; // config: crafts. 0: 3.5's professions

struct craft_record *craft_of(int cn); // what his account knows, NULL: another character of it has the record now
int craft_master(int cn, int craft); // he himself or who lends it to him, 0: nobody
int craft_prof(int cn, int p); // the profession p (P_...) as 3.5 would count it
int craft_miner(int cn); // 0 .. 25, for the mines

int craft_command(int cn, const char *args); // /craft
void craft_switch(int cn, const char *args); // /crafts, for gods
void craft_held(int cn, const char *name, const struct craft_record *r); // the record couldn't be fetched, this character has it. r: as it was saved last
void craft_tick(int nr); // for every player in the game

void craft_driver(int in, int cn); // hides, demon parts, recipe books
void craft_drops(int cn, int co); // monster cn dies by co, before its body is made
void craft_dug(int cn); // one more wall
void craft_tried(int cn, int recipe); // he shook the right flowers in a flask
// He talks to a professor, as in 'Name says: "..."'. 1: reply is the answer
int craft_teacher(int cn, int prof, const char *line, char *reply, size_t size);

// for craftnet.c and the tests
void craft_sky(int cn, struct potion_sky *sky);
int craft_has(int cn, int material);
int craft_empty_flask(int in);
int craft_make(int cn, int gear, int tier, int count); // returns how many, tells him why not more
int craft_brew(int cn, int recipe, const unsigned char *extra, int count); // extra: mushrooms, berry, stones

// craftnet.c
void craft_send(int cn); // EXT_SV_CRAFT: all he knows
void craft_send_reply(int cn, const char *text);
int craft_send_preview(int cn, int recipe, int tier, const struct potion *p, int skies, const struct item *in); // in: the piece of gear it would be
void craft_send_signs(int nr);
void craft_send_pack(int nr);
void craft_receive(int nr, const unsigned char *data, int len);

#endif
