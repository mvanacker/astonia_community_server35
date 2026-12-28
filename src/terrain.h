/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Terrain: what a tile is (swamp, mud...) and what that does to walking and
 * fighting. Each map tile gets its terrain once, when the zone loads, from
 * the table in terrain.c; game rules read map[m].terrain and never sprite
 * numbers, so new tile art only needs a line in that table.
 */

#ifndef TERRAIN_H
#define TERRAIN_H

enum terrain {
    TERRAIN_NONE = 0,
    TERRAIN_SWAMP_SHALLOW,
    TERRAIN_SWAMP,
    TERRAIN_SWAMP_DEEP,
    TERRAIN_MUD,
    TERRAIN_MUD_DEEP,
    TERRAIN_COUNT
};

#define TERRAIN_WALK_COST 8 // ticks per step on normal ground, before speed

int terrain_of_sprite(unsigned int gsprite, int area);
const char *terrain_name(int terrain);
int terrain_walk_cost(int terrain);
int terrain_fight_penalty(int terrain);
void terrain_init_map(void);

#endif
