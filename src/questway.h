/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The way to the place of a quest. In the player's own area a flood over the real
 * map says what he can walk to; through the other areas the table that
 * tools/quests/ways.py made of the zone files (questway_data.c) says what leads
 * where. No world access in here: src/questtrack.c fills in the map and the player,
 * tests/unit/questway_test.c plays with both. docs/questlog.md has the rules.
 */

#ifndef QUESTWAY_H
#define QUESTWAY_H

#define WAY_SIZE 256 // MAXMAP
#define WAY_TILES (WAY_SIZE * WAY_SIZE)
#define WAY_NONE 0xffff // in dist[]: can't be walked to

// how a part of the way ends
#define WAY_PLACE 0 // at the place itself
#define WAY_TELEPORT 1 // at an exit, hole, ladder or stairs
#define WAY_DOOR 2 // at a locked door
#define WAY_TRANSPORT 3 // at a transport
#define WAY_NPC 4 // at somebody who sends the player on

struct way_link {
    unsigned char kind;
    unsigned char area;
    short x, y, sx, sy;
    unsigned char to_area;
    short tx, ty;
    short from, to;
    unsigned char minlevel, maxlevel;
    unsigned char arch, bran;
    unsigned int key;
    short col; // in way_walks: this link in its part
    int row; // and everything in the part it leads to, from where it ends; -1 for a transport
};

struct way_arrival {
    int nr, area, x, y, node, row;
};

struct way_spot {
    unsigned char area;
    short x, y, radius, node, px, py, col;
};

extern const int way_nodes, way_link_cnt, way_arrival_cnt, way_spot_cnt;
extern const struct way_link way_links[];
extern const struct way_arrival way_arrivals[];
extern const struct way_spot way_spots[];
extern const unsigned short way_walks[]; // steps, WAY_NONE: no way; the real ones, or the guide would send him back and forth

#define WAY_KEYS 128

struct way_who {
    int level;
    int arch; // CF_ARCH
    unsigned long long seen; // transports
    int keys;
    unsigned int key[WAY_KEYS]; // item IDs carried
};

struct way_goal {
    int area, x, y, radius;
};

// answers of way_find()
#define WAY_OK 0
#define WAY_HERE 1 // he is there already
#define WAY_LOCKED 2 // somewhere on this way is a door he has no key for
#define WAY_NOTYET 3 // there is a way, but his level or rank is not enough, or he needs something
#define WAY_NO 4 // none known

struct way_leg {
    int goal; // which of the goals
    int kind; // WAY_PLACE, ...: how the way through this area ends
    int x, y; // the place, exit, door, transport or NPC
    int sx, sy; // the tile the walk ends on
    int to_area; // where that leads
    int transport; // the number to choose
    int tiles; // all the way, about
};

int way_has_key(const struct way_who *who, unsigned int key);

// Steps from x,y to every tile a player can walk to. block: 0 for a free tile; not through blocked corners,
// as src/path.c. from: for each tile the direction (0..7) of the last step. Returns the number of tiles.
int way_flood(const unsigned char *block, int x, int y, unsigned short *dist, unsigned char *from);

// The corner points of the walk to x,y, without the start, at most max: the rest is left out at the far end.
int way_points(const unsigned char *block, const unsigned short *dist, const unsigned char *from, int x, int y, short (*point)[2], int max);

// The nearest of the goals and the part of the way in this area.
int way_find(const struct way_who *who, int area, const unsigned short *dist, const struct way_goal *goal, int goals, struct way_leg *leg);

#endif
