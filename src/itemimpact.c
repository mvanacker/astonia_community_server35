/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Item impact (Astonia 4), the server glue, see itemimpact.h.
 *
 * To know what an item does, we let the real update_char() work it out: the
 * player's character is saved, changed (the item put on, what it replaces
 * taken off), update_char() recomputes every value with the live item rules,
 * the numbers are read and the character is restored byte for byte. While
 * it is changed it is taken off the map and away from its player (x = 0, no
 * CF_PLAYER, no player number), so update_char() touches no light, sprite or
 * map cache. The server is single threaded, so nothing else sees the change.
 * The same trick builds the model opponents from plain numbers.
 */

#include <string.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "create.h"
#include "tool.h"
#include "log.h"
#include "ext.h"
#include "demonkind.h"
#include "impact.h"
#include "itemimpact.h"

#define REQUESTS_PER_TICK 4 // per player; more are dropped (the client caches and throttles)
#define TRIAL_ITEMS 30 // update_char() counts worn items and spells, item[0..29]

static struct character trial_save;
static int trial_cn;

static void trial_begin(int cn) {
    trial_save = ch[cn];
    trial_cn = cn;
    ch[cn].x = 0; // no light changes
    ch[cn].flags &= ~CF_PLAYER; // no sprite changes
    ch[cn].player = 0; // no map cache reset
}

static void trial_end(void) {
    ch[trial_cn] = trial_save;
    trial_cn = 0;
}

// The numbers the combat code reads, from the values update_char() made.
// full: the weapon counts in full, as against the demons of dense pentagrams
static void trial_read(int cn, int has_fists, int full, struct impact_fighter *f) {
    int fists;

    if (has_fists) ch[cn].value[1][V_HAND] = 1; // what a player has without a weapon, see unarmed_skill()
    update_char(cn);
    fists = has_fists ? fist_weapon_value(cn) : 0; // update_char() leaves it out without CF_PLAYER

    f->offense = ch[cn].value[0][V_OFFENSE];
    f->defense = ch[cn].value[0][V_DEFENSE];
    f->surround = get_surround_attack_skill(cn);
    f->weapon = ch[cn].value[0][V_WEAPON] + fists - (full ? 0 : weapon_cut(cn, fists));
    f->armor = ch[cn].value[0][V_ARMOR];
    f->speed = ch[cn].value[0][V_SPEED];
    // rage grows by a twentieth of what's missing with every swing, so in
    // a sustained fight it sits at the full V_RAGE
    f->rage = ch[cn].value[1][V_RAGE] ? ch[cn].value[0][V_RAGE] * POWERSCALE : 0;
    f->hp = ch[cn].value[0][V_HP];
}

// The player as they are now.
static void fighter_now(int cn, int full, struct impact_fighter *f) {
    trial_begin(cn);
    trial_read(cn, 1, full, f);
    trial_end();
}

static const unsigned long long wear_flag[12] = {
    [WN_NECK] = IF_WNNECK,
    [WN_HEAD] = IF_WNHEAD,
    [WN_EARRINGS] = IF_WNEARRINGS,
    [WN_ARMS] = IF_WNARMS,
    [WN_BODY] = IF_WNBODY,
    [WN_BELT] = IF_WNBELT,
    [WN_RHAND] = IF_WNRHAND | IF_WNTWOHANDED,
    [WN_LEGS] = IF_WNLEGS,
    [WN_LHAND] = IF_WNLHAND,
    [WN_RRING] = IF_WNRRING,
    [WN_FEET] = IF_WNFEET,
    [WN_LRING] = IF_WNLRING,
};

// Where equipping in would put it: the first free place that fits, else
// the first place that fits (like equip_item() in do.c). -1 if it can't be worn.
static int wear_position(int cn, int in) {
    int n, first = -1;

    for (n = 0; n < 12; n++) {
        if (!(it[in].flags & wear_flag[n])) continue;
        if (!ch[cn].item[n]) return n;
        if (first == -1) first = n;
    }
    return first;
}

// The player with in put on at pos (what's there and anything blocking it
// taken off), or with pos emptied if in is 0.
static void fighter_with(int cn, int pos, int in, int full, struct impact_fighter *f) {
    int inr;

    trial_begin(cn);

    ch[cn].item[pos] = in;
    if (in && pos == WN_RHAND && (it[in].flags & IF_WNTWOHANDED)) ch[cn].item[WN_LHAND] = 0; // two hands, no shield
    if (in && pos == WN_LHAND && (inr = ch[cn].item[WN_RHAND]) && (it[inr].flags & IF_WNTWOHANDED)) ch[cn].item[WN_RHAND] = 0; // a shield needs the two-hander gone

    trial_read(cn, 1, full, f);
    trial_end();
}

// Skill values of the level-scaled monsters in the random dungeon (Wizard
// of Yendor, area 14): warrior_tab[level] in random.c, which lives in that
// area's library and so is copied here. Index is the level, 0 to 137.
static const unsigned char monster_tab[] = {
    0, 1, 2, 3, 4, 5, 7, 9, 10, 12, 14, 15, 17, 18, 20, 21, 23, 24, 26, 27,
    29, 30, 32, 33, 34, 36, 37, 38, 40, 41, 42, 44, 45, 46, 47, 49, 50, 51, 52, 54,
    55, 56, 57, 58, 60, 61, 62, 63, 64, 66, 67, 68, 69, 70, 71, 73, 74, 75, 76, 77,
    78, 79, 81, 82, 83, 84, 85, 86, 87, 88, 90, 91, 92, 93, 94, 95, 96, 97, 99, 100,
    101, 102, 103, 104, 105, 106, 107, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 120, 121, 122,
    123, 124, 125, 126, 127, 128, 129, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 143, 144,
    145, 146, 147, 148, 149, 150, 152, 153, 154, 156, 158, 160, 162, 164, 166, 169, 172, 176};

#define MONSTER_MAXLEVEL ((int)(sizeof(monster_tab) / sizeof(monster_tab[0])) - 1)

static int scratch_item(int cn, int pos, const int *index, const int *value, int cnt) {
    int in, n;

    if (!(in = alloc_item())) return 0;
    memset(it + in, 0, sizeof(struct item));
    it[in].flags = IF_USED;
    for (n = 0; n < cnt && n < MAXMOD; n++) {
        it[in].mod_index[n] = index[n];
        it[in].mod_value[n] = value[n];
    }
    ch[cn].item[pos] = in;
    return in;
}

/*
 * THE MONSTER MODEL: "a typical monster of level L".
 *
 * The game's own level-scaled monster, the random dungeon's Dark Skeleton
 * (build_enemy() in random.c with the "enemy" template in
 * zones/14/random.chr): every skill it has is the table value for its level
 * with a fixed offset, it fights bare-handed, gets the "equipment spells"
 * random.c gives it (skills and attributes +1 + L/3, the comment there says
 * to match an average player's gear) and the weapon and armor spells most
 * monsters in the zone files carry (weapon_spell_med: WV 22.3, defense -9;
 * armor_spell_med: AV 22). Rage above level 35. Levels above the table use
 * its last row.
 *
 * Tune here. A sturdier alternative would average the real monsters in
 * zones/ by level, which needs a tool to compute their values offline.
 */
static int monster_model(int cn, int level, struct impact_fighter *f) {
    static const int equip1_index[5] = {V_HAND, V_ATTACK, V_PARRY, V_TACTICS, V_IMMUNITY};
    static const int equip2_index[4] = {V_WIS, V_INT, V_AGI, V_STR};
    static const int gear_index[3] = {V_WEAPON, V_DEFENSE, V_ARMOR};
    static const int gear_value[3] = {446, -9, 440};
    int equip_value[5], base, n, i1, i2, i3;

    if (level < 1) level = 1;
    if (level > MONSTER_MAXLEVEL) level = MONSTER_MAXLEVEL;
    base = monster_tab[level];

    trial_begin(cn);
    memset(ch[cn].value, 0, sizeof(ch[cn].value));
    for (n = 0; n < TRIAL_ITEMS; n++) ch[cn].item[n] = 0;
    ch[cn].flags = CF_USED;
    ch[cn].level = level;
    ch[cn].rage = 0;

    // the offsets of build_enemy(), for the skills the template has
    ch[cn].value[1][V_HP] = max(10, base - 15);
    ch[cn].value[1][V_ENDURANCE] = max(10, base - 15);
    ch[cn].value[1][V_WIS] = max(10, base - 25);
    ch[cn].value[1][V_INT] = max(10, base - 5);
    ch[cn].value[1][V_AGI] = max(10, base - 5);
    ch[cn].value[1][V_STR] = max(10, base - 5);
    ch[cn].value[1][V_HAND] = max(1, base);
    ch[cn].value[1][V_ATTACK] = max(1, base);
    ch[cn].value[1][V_PARRY] = max(1, base);
    ch[cn].value[1][V_IMMUNITY] = max(1, base);
    ch[cn].value[1][V_TACTICS] = max(1, base - 5);
    ch[cn].value[1][V_WARCRY] = max(1, base - 15);
    ch[cn].value[1][V_SURROUND] = max(1, base - 20);
    ch[cn].value[1][V_SPEEDSKILL] = max(1, base - 20);
    ch[cn].value[1][V_PERCEPT] = max(1, base - 10);
    ch[cn].value[1][V_DAGGER] = max(1, base - 30);
    ch[cn].value[1][V_SWORD] = max(1, base - 30);
    ch[cn].value[1][V_TWOHAND] = max(1, base - 30);
    ch[cn].value[1][V_BARTER] = max(1, base - 30);
    ch[cn].value[1][V_STEALTH] = max(1, base - 30);
    ch[cn].value[1][V_REGENERATE] = max(1, base - 30);
    if (level > 35) ch[cn].value[1][V_RAGE] = max(1, base - 20);
    for (n = 0; n < V_MAX; n++) {
        ch[cn].value[1][n] = min(ch[cn].value[1][n], 150);
        ch[cn].value[0][n] = ch[cn].value[1][n];
    }

    for (n = 0; n < 5; n++) equip_value[n] = 1 + level / 3;
    i1 = scratch_item(cn, 12, equip1_index, equip_value, 5);
    i2 = scratch_item(cn, 13, equip2_index, equip_value, 4);
    i3 = scratch_item(cn, 14, gear_index, gear_value, 3);

    if (i1 && i2 && i3) trial_read(cn, 0, 0, f);

    trial_end();
    if (i1) free_item(i1);
    if (i2) free_item(i2);
    if (i3) free_item(i3);

    return i1 && i2 && i3;
}

// Monster models never change while the area runs, so build each level once.
static int monster_of_level(int cn, int level, struct impact_fighter *f) {
    static struct impact_fighter cache[MONSTER_MAXLEVEL + 1];
    static char cached[MONSTER_MAXLEVEL + 1];

    if (level < 1) level = 1;
    if (level > MONSTER_MAXLEVEL) level = MONSTER_MAXLEVEL;

    if (!cached[level]) {
        if (!monster_model(cn, level, &cache[level])) return 0;
        cached[level] = 1;
    }
    *f = cache[level];
    return 1;
}

/*
 * THE PVP MODEL: "a typical player build of your level".
 *
 * The player as they are now, item for item: the same level, class, skills
 * and gear. It needs no guesses about how other players spend their exp,
 * and it answers "would this item beat someone like me". Without the item
 * dealt and taken are equal by construction. Tune here, e.g. to a fixed
 * warrior and mage build per level once there is data about real players.
 */
static void pvp_model(const struct impact_fighter *now, struct impact_fighter *f) {
    *f = *now;
}

static unsigned char *put_u16(unsigned char *p, int v) {
    p[0] = v & 255;
    p[1] = (v >> 8) & 255;
    return p + 2;
}

static unsigned char *put_i32(unsigned char *p, int v) {
    unsigned int u = (unsigned int)v;

    p[0] = u & 255;
    p[1] = (u >> 8) & 255;
    p[2] = (u >> 16) & 255;
    p[3] = (u >> 24) & 255;
    return p + 4;
}

static unsigned char *put_situation(unsigned char *p, int situation, int enemies, const struct impact_result *now, const struct impact_result *new) {
    *p++ = situation;
    *p++ = enemies;
    p = put_i32(p, now->dealt);
    p = put_i32(p, new->dealt);
    p = put_i32(p, now->taken);
    p = put_i32(p, new->taken);
    return p;
}

static void send_answer(int nr, int slot, int tag, int status, int level, int count, const unsigned char *rows, int rowlen) {
    unsigned char buf[8 + 3 * 18];
    unsigned char *p = buf;

    *p++ = slot;
    *p++ = tag;
    *p++ = status;
    p = put_u16(p, level);
    *p++ = count;
    if (rowlen > 0 && rowlen <= (int)sizeof(buf) - (p - buf)) {
        memcpy(p, rows, rowlen);
        p += rowlen;
    }
    ext_send(nr, EXT_SV_ITEMIMPACT, buf, p - buf);
}

void itemimpact_request(int nr, const unsigned char *data, int len) {
    static int last_tick[MAXPLAYER], count_tick[MAXPLAYER];
    struct impact_fighter now, new, monster, rival;
    struct impact_result rn, rw;
    unsigned char rows[3 * 18], *p = rows;
    int cn, slot, tag, in, pos, dense, status = ITEMIMPACT_OK;

    if (len < 2 || nr < 1 || nr >= MAXPLAYER || !player[nr]) return;
    cn = player[nr]->cn;
    if (cn < 1 || cn >= MAXCHARS || !(ch[cn].flags & CF_PLAYER)) return;

    if (last_tick[nr] != ticker) {
        last_tick[nr] = ticker;
        count_tick[nr] = 0;
    }
    if (++count_tick[nr] > REQUESTS_PER_TICK) return;

    slot = data[0];
    tag = data[1];

    if (slot == ITEMIMPACT_CURSOR) in = ch[cn].citem;
    else if (slot < INVENTORYSIZE) in = ch[cn].item[slot];
    else in = 0;

    if (in < 1 || in >= MAXITEM || !it[in].flags) {
        send_answer(nr, slot, tag, ITEMIMPACT_EMPTY, ch[cn].level, 0, NULL, 0);
        return;
    }

    if (slot != ITEMIMPACT_CURSOR && slot < 12) {
        pos = slot; // a worn item: what taking it off would do
        in = 0;
    } else if (slot != ITEMIMPACT_CURSOR && slot < 30) {
        pos = -1; // a spell
    } else pos = wear_position(cn, in);

    if (pos < 0) {
        send_answer(nr, slot, tag, ITEMIMPACT_NOWEAR, ch[cn].level, 0, NULL, 0);
        return;
    }
    if (in && !check_requirements(cn, in)) status = ITEMIMPACT_NOREQ;

    dense = pents_dense_here(); // in dense pents the monster is a demon there, without armor
    fighter_now(cn, dense, &now);
    fighter_with(cn, pos, in, dense, &new);
    if (!monster_of_level(cn, ch[cn].level, &monster)) return;
    if (dense) monster.armor = 0;

    impact_duel(&now, &monster, &rn);
    impact_duel(&new, &monster, &rw);
    p = put_situation(p, ITEMIMPACT_ONE, 1, &rn, &rw);

    impact_pack(&now, &monster, ITEMIMPACT_PACKSIZE, &rn);
    impact_pack(&new, &monster, ITEMIMPACT_PACKSIZE, &rw);
    p = put_situation(p, ITEMIMPACT_PACK, ITEMIMPACT_PACKSIZE, &rn, &rw);

    if (dense) {
        fighter_now(cn, 0, &now);
        fighter_with(cn, pos, in, 0, &new);
    }
    pvp_model(&now, &rival);
    impact_duel(&now, &rival, &rn);
    impact_duel(&new, &rival, &rw);
    p = put_situation(p, ITEMIMPACT_PVP, 1, &rn, &rw);

    send_answer(nr, slot, tag, status, ch[cn].level, 3, rows, p - rows);
}
