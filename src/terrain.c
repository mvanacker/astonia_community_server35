/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Terrain table, see terrain.h.
 */

#include "server.h"
#include "log.h"
#include "terrain.h"

// What each terrain does to a player standing on it.
static const struct terrain_info {
    const char *name;
    int walk_cost; // ticks per step, before speed (normal ground is TERRAIN_WALK_COST)
    int fight_penalty; // offense and defense lost while fighting on it
} terrain_info[TERRAIN_COUNT] = {
    [TERRAIN_NONE] = {"none", TERRAIN_WALK_COST, 0},
    [TERRAIN_SWAMP_SHALLOW] = {"shallow swamp", 12, 6},
    [TERRAIN_SWAMP] = {"swamp", 16, 12},
    [TERRAIN_SWAMP_DEEP] = {"deep swamp", 24, 18},
    [TERRAIN_MUD] = {"mud", 36, 0},
    [TERRAIN_MUD_DEEP] = {"deep mud", 48, 0},
};

// Which base sprites are which terrain. Only the base sprite counts (the low
// 16 bits); the upper bits hold an overlay that effects change at runtime.
static const struct terrain_sprites {
    unsigned short first, last;
    int area; // 0 for every area
    int terrain;
} terrain_sprites[] = {
    {59405, 59413, 0, TERRAIN_SWAMP_SHALLOW},
    {59414, 59422, 0, TERRAIN_SWAMP},
    {59423, 59431, 0, TERRAIN_SWAMP_DEEP},
    {20815, 20823, 0, TERRAIN_MUD},
    {59706, 59709, 29, TERRAIN_MUD_DEEP}, // the same sprites are plain floor in area 25
};

int terrain_of_sprite(unsigned int gsprite, int area) {
    unsigned int sprite = gsprite & 0xffff;
    int n;

    for (n = 0; n < (int)(sizeof(terrain_sprites) / sizeof(terrain_sprites[0])); n++) {
        if (sprite < terrain_sprites[n].first || sprite > terrain_sprites[n].last) continue;
        if (terrain_sprites[n].area && terrain_sprites[n].area != area) continue;
        return terrain_sprites[n].terrain;
    }
    return TERRAIN_NONE;
}

static const struct terrain_info *info(int terrain) {
    if (terrain < 0 || terrain >= TERRAIN_COUNT) terrain = TERRAIN_NONE;
    return &terrain_info[terrain];
}

const char *terrain_name(int terrain) {
    return info(terrain)->name;
}

int terrain_walk_cost(int terrain) {
    return info(terrain)->walk_cost;
}

int terrain_fight_penalty(int terrain) {
    return info(terrain)->fight_penalty;
}

// Set every tile's terrain from its base sprite; call after the zones load.
void terrain_init_map(void) {
    int m, cnt[TERRAIN_COUNT] = {0};

    for (m = 0; m < MAXMAP * MAXMAP; m++) {
        map[m].terrain = terrain_of_sprite(map[m].gsprite, areaID);
        cnt[map[m].terrain]++;
    }
    if (MAXMAP * MAXMAP - cnt[TERRAIN_NONE]) {
        xlog("terrain: area %d has %d shallow swamp, %d swamp, %d deep swamp, %d mud, %d deep mud tiles", areaID, cnt[TERRAIN_SWAMP_SHALLOW], cnt[TERRAIN_SWAMP], cnt[TERRAIN_SWAMP_DEEP], cnt[TERRAIN_MUD], cnt[TERRAIN_MUD_DEEP]);
    }
}
