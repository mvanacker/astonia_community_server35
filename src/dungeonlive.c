/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Random dungeons in the game, see dungeonlive.h and docs/random-dungeons.md.
 *
 * A dungeon is known by its slot, a square of the map, and by its number,
 * which is never used twice. Monsters stand in the layout only and are made
 * when a player comes near, so a hundred players don't need 3,000 monsters.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "client.h"
#include "log.h"
#include "act.h"
#include "do.h"
#include "notify.h"
#include "drdata.h"
#include "see.h"
#include "los.h"
#include "map.h"
#include "create.h"
#include "container.h"
#include "death.h"
#include "database.h"
#include "drvlib.h"
#include "effect.h"
#include "ext.h"
#include "expire.h"
#include "libload.h"
#include "player.h"
#include "skill.h"
#include "talk.h"
#include "terrain.h"
#include "timer.h"
#include "tool.h"
#include "econ.h"
#include "gearcap.h"
#include "gearsmith.h"
#include "demonkind.h"
#include "lootshare.h"
#include "lootrule.h"
#include "killshare.h"
#include "exchange.h"
#include "military.h"
#include "hardcore.h"
#include "rareluck.h"
#include "skillorb.h"
#include "telemetry.h"
#include "dungeonlive.h"

extern int used_chars, maxchars; // create.c, server.c

#define LOBBY_X 250
#define LOBBY_Y 250
#define LOBBY_LEFT 228 // right of this and below the next: the hall of the Apprentice
#define LOBBY_TOP 226
#define WIZARD_X 41 // where 3.5's shrine of continuity led at level 99: the hall with the Wizard of Yendor
#define WIZARD_Y 250
#define SEE_TILES 14 // explored from so far, if nothing is in the way
#define MAKE_TRIES 4 // layouts tried in a tick, for all who wait together: one takes up to a millisecond or two
#define WAKE_TILES 14 // monsters are made when somebody is so near and can see one of their group
#define WAKE_WIDE 11 // in caves and halls, where one sees more of them, or too many are awake at once
#define WAKE_CLOSE 6 // or so near, behind a wall or not
#define SLEEP_TILES 16 // and put away when nobody has been nearer for SLEEP_TIME, if they are unhurt
#define SLEEP_TIME (TICKS * 20)
#define RARE_TIME 240 // seconds longer, when a rare shrine is still unused, or somebody went to get an orb
#define GATE_BESIDE 6 // the gate stands at most so many tiles from its place
#define NO_MARK 255 // it[].drdata[2] of the sealed door, others have the number of their mark there
#define LAID 64 // things put down in a dungeon whose owner is remembered

struct member {
    int ID;
    char name[40];
    int cn; // while he is inside, else 0
    unsigned int serial;
    int ever, left; // was inside at all; ticker when he left
    int x, y; // where he looked around last
    int slain; // monsters that died while he was inside, an elite is several
    int elites; // he helped to slay
    int credited, shared; // the boss is dead and he has seen it, and at how many percent he was paid for it last
    int is_first, first, first_points; // the reward for the first time is his: all of it, exp and military points
    int first_paid; // percent of it
    int boss_paid; // exp of a run he had from the boss so far
    unsigned int taken, passed, later; // marks, a bit each: used; not for him, don't wait; he had no orb, don't wait long
    int sent_tick;
    unsigned long long sent[DUN_SIZE]; // tiles his client knows
    unsigned char marks[400], state[DUNMSG_STATE];
    int marks_len, state_len;
};

struct dungeon {
    unsigned int number; // 0: free
    struct { // not there yet, its layout is being looked for
        int on, cn, co, serial; // the Apprentice, and who asked him
        int type, extra, tries;
        unsigned int seed;
    } making;
    int slot, depth, level; // level: of who opened it
    struct dun_layout l;
    int state; // 0 open, 1 the boss is dead, 2 closing
    int opened, died; // ticker
    int members;
    struct member m[PARTY_MAX];
    unsigned long long known[DUN_SIZE]; // explored
    int open, seal[DUN_DOOR_MAX]; // the boss's door is open; the items that close it
    unsigned short dead[DUN_PACKS]; // a bit for each monster
    int cn[DUN_PACKS][DUN_PACK_SIZE], serial[DUN_PACKS][DUN_PACK_SIZE];
    int near[DUN_PACKS]; // ticker when a player was last near them
    int lacks[DUN_PACKS]; // since when one of them can't be made, 0: all there
    int boss, boss_serial;
    int slain; // as dun_weight() counts them
    int item[DUN_MARKS];
    struct {
        int in, ID;
        unsigned int serial;
    } laid[LAID]; // things on the ground, and whose they are
    int next_laid;
    const struct dun_old *old;
    struct dun_clock clock;
    int rare_since, closes, warned;
    int untold; // the opener was away when it was ready, he hears of it when he is back
};

static struct dungeon dungeon[DUN_SLOTS];
static unsigned int numbers; // the last one given
static int ready;
static int making; // make_more() is on its way

static int edge_x(int slot) { return DUN_EDGE + slot % DUN_COLS * DUN_SIZE; }
static int edge_y(int slot) { return DUN_EDGE + slot / DUN_COLS * DUN_SIZE; }

static int slot_at(int x, int y) { // -1: no place for dungeons
    x -= DUN_EDGE;
    y -= DUN_EDGE;
    if (x < 0 || y < 0 || x >= DUN_COLS * DUN_SIZE || y >= DUN_COLS * DUN_SIZE) return -1;
    return x / DUN_SIZE + y / DUN_SIZE * DUN_COLS;
}

static int total(const struct dungeon *d) { return d->l.units + 1; }

static int army_points(int cn) { // his rank is what missions pay by
    struct military_ppd *ppd = set_data(cn, DRD_MILITARY_PPD, sizeof(struct military_ppd));

    return ppd ? ppd->military_pts : 0;
}

static int pot_of(const struct dungeon *d, int cn) { return dun_pot(d->depth, ch[cn].level, army_points(cn), d->l.monsters + 1, d->members); }

static struct member *member_of(struct dungeon *d, int ID) {
    int n;

    for (n = 0; n < d->members; n++)
        if (d->m[n].ID == ID) return d->m + n;
    return NULL;
}

static struct dungeon *dungeon_of(const struct dungeon_mob_data *dat) {
    struct dungeon *d;

    if (!dat || dat->slot < 0 || dat->slot >= DUN_SLOTS) return NULL;
    d = dungeon + dat->slot;
    return d->number && d->number == dat->number ? d : NULL;
}

int dungeon_players(const struct dungeon_mob_data *dat) {
    struct dungeon *d = dungeon_of(dat);

    return d ? d->members : 1;
}

int dungeon_far_corner(const struct dungeon_mob_data *dat, int px, int py, int *cx, int *cy) {
    const struct dungeon *d = dungeon_of(dat);
    int x, y, n, v, best = 0, room, walls;

    if (!d) return 0;
    for (room = 0; !d->l.room[room].boss; room++);
    for (y = d->l.room[room].y1; y <= d->l.room[room].y2; y++) {
        for (x = d->l.room[room].x1; x <= d->l.room[room].x2; x++) {
            if (d->l.tile[y][x] != DUN_FLOOR || dun_room_at(&d->l, x, y) != room || (map[edge_x(d->slot) + x + (edge_y(d->slot) + y) * MAXMAP].flags & MF_TMOVEBLOCK)) continue;
            for (n = walls = 0; n < 9; n++) walls += d->l.tile[y + n / 3 - 1][x + n % 3 - 1] == DUN_WALL;
            v = max(abs(edge_x(d->slot) + x - px), abs(edge_y(d->slot) + y - py)) * 4 + min(walls, 5);
            if (v <= best) continue;
            best = v;
            *cx = edge_x(d->slot) + x;
            *cy = edge_y(d->slot) + y;
        }
    }
    return best;
}

int dungeon_type(const struct dungeon_mob_data *dat) {
    struct dungeon *d = dungeon_of(dat);

    return d ? d->l.type : 0;
}

static struct shrine_ppd *shrines(int cn) { return set_data(cn, DRD_RANDOMSHRINE_PPD, sizeof(struct shrine_ppd)); }

// what he was paid once, up to date with what 3.5's shrines did
static struct dungeon_ppd *paid(int cn) {
    struct dungeon_ppd *p = set_data(cn, DRD_DUNGEON_PPD, sizeof(struct dungeon_ppd));
    struct shrine_ppd *s = shrines(cn);

    if (p && s) dun_sync(p, s->continuity);
    return p;
}

// ---- telling the clients ----

static void send(int cn, const unsigned char *b, int len) {
    if (len > 0 && ch[cn].player) ext_send(ch[cn].player, EXT_SV_DUNGEON, b, len);
}

static int known(const struct dungeon *d, int x, int y) { return d->known[y] >> x & 1; }

static const char *mark_name(const struct dungeon *d, int n) {
    switch (d->l.mark[n].what) {
    case DUNM_MILITARY:
        return "Shrine of the Army";
    case DUNM_ORB:
        return "Shrine of Enhancement";
    case DUNM_WELD:
        return "Shrine of Welding";
    case DUNM_OLD:
        return d->old ? d->old->name : "Old Shrine";
    case DUNM_EXIT:
        return "Exit";
    case DUNM_BOSS:
        return dun_type[d->l.type].boss_name;
    default:
        return "Gate";
    }
}

static int is_shrine(int what) { return what >= DUNM_MILITARY && what <= DUNM_OLD; }

static int percent_of(const struct dungeon *d, const struct member *m) { return dun_percent(m->slain, total(d)); }

static int is_rare(int what) { return what == DUNM_WELD || what == DUNM_OLD; }

// Is there something in the shrine for who has done so much of it? The rare ones don't work by halves.
static int has_part(int what, int per) { return per >= (is_rare(what) ? DUN_FIRST_SHARE : 1); }

static int waits_for(const struct dungeon *d, const struct member *m, int soon) { // is there a shrine he has not used yet? soon: those that don't wait long
    int n, cnt = 0;

    for (n = 0; n < d->l.marks; n++) {
        int what = d->l.mark[n].what;

        if (!is_shrine(what) || !d->item[n] || ((m->taken | m->passed) >> n & 1) || !has_part(what, percent_of(d, m))) continue;
        if ((is_rare(what) || (m->later >> n & 1)) == soon) cnt++;
    }
    return cnt;
}

static void send_tiles(struct dungeon *d, struct member *m) {
    unsigned char b[DUNMSG_MAX * 2];
    unsigned long long new[DUN_SIZE];
    int y;

    for (y = 0; y < DUN_SIZE; y++) {
        new[y] = d->known[y] & ~m->sent[y];
        m->sent[y] = d->known[y];
    }
    send(m->cn, b, dun_msg_tiles(b, &d->l, new));
}

static void send_rest(struct dungeon *d, struct member *m, int again) {
    struct dun_mark_state s[DUN_MARKS];
    unsigned char b[DUNMSG_MAX];
    int n, cnt = 0, len;

    for (n = 0; n < d->l.marks; n++) {
        int what = d->l.mark[n].what, seen = what == DUNM_EXIT || known(d, d->l.mark[n].x, d->l.mark[n].y);

        // where the shrine is nobody hears before the boss is dead, and where he is when his door opens
        if (what == DUNM_GATE || is_shrine(what) ? !d->state || !d->item[n] : !seen && !(what == DUNM_BOSS && d->open)) continue;
        s[cnt].id = n;
        s[cnt].x = d->l.mark[n].x;
        s[cnt].y = d->l.mark[n].y;
        s[cnt].what = what;
        s[cnt].flags = (seen ? 1 : 0) | ((m->taken >> n & 1) || (what == DUNM_BOSS && d->state) ? 2 : 0);
        s[cnt++].name = mark_name(d, n);
    }
    len = dun_msg_marks(b, s, cnt);
    if (len <= sizeof(m->marks) && (again || len != m->marks_len || memcmp(b, m->marks, len))) {
        send(m->cn, b, len);
        memcpy(m->marks, b, len);
        m->marks_len = len;
    }

    n = d->closes ? max(0, (d->closes - ticker) / TICKS) : -1;
    len = dun_msg_state(b, d->state, d->slain, total(d), percent_of(d, m), n, waits_for(d, m, 0) + waits_for(d, m, 1), d->open);
    // the seconds are the client's to count, and sent every ten of them only
    if (again || memcmp(b, m->state, 7) || memcmp(b + 9, m->state + 9, DUNMSG_STATE - 9) || (n < 0) != (m->state[7] == 255 && m->state[8] == 255) || (n >= 0 && abs(n - (m->state[7] | m->state[8] << 8)) >= 10)) {
        send(m->cn, b, len);
        memcpy(m->state, b, len);
    }
}

static void tell_all(struct dungeon *d, const char *text) {
    int n;

    for (n = 0; n < d->members; n++)
        if (d->m[n].cn) log_char(d->m[n].cn, LOG_SYSTEM, 0, "\260c3%s", text);
}

// ---- building ----

static void clear_tile(int x, int y) { // nothing is left on it, players are gone before
    int m = x + y * MAXMAP, in, cn, fn, n;

    if ((cn = map[m].ch)) remove_destroy_char(cn);
    if ((in = map[m].it)) {
        remove_item_map(in);
        if (it[in].content) destroy_item_container(in); // the body of a player: the grave keeper gets what is in it (container.c)
        free_item(in);
    }
    for (n = 0; n < 4; n++) {
        if (!(fn = map[m].ef[n])) continue;
        remove_effect(fn);
        free_effect(fn);
    }
}

static void wall_tile(int x, int y, int sprite, int sprites) {
    int m = x + y * MAXMAP;

    map[m].flags = MF_INDOORS | MF_SIGHTBLOCK | MF_SOUNDBLOCK | MF_SHOUTBLOCK | MF_MOVEBLOCK;
    map[m].fsprite = sprite + (sprites == 9 ? x % 3 + y % 3 * 3 : ((x & 3) + (y & 3)) % sprites);
    map[m].gsprite = 0;
    map[m].terrain = TERRAIN_NONE;
    map[m].light = map[m].dlight = 0;
}

static void floor_tile(int x, int y, int sprite) {
    int m = x + y * MAXMAP;

    map[m].flags = MF_INDOORS;
    map[m].fsprite = 0;
    map[m].gsprite = sprite + (x % 3) + (y % 3) * 3;
    map[m].terrain = TERRAIN_NONE;
    map[m].light = map[m].dlight = 0;
}

static void clear_slot(int slot) {
    int x, y, x0 = edge_x(slot), y0 = edge_y(slot);

    for (y = 0; y < DUN_SIZE; y++)
        for (x = 0; x < DUN_SIZE; x++) clear_tile(x0 + x, y0 + y);
    for (y = 0; y < DUN_SIZE; y++)
        for (x = 0; x < DUN_SIZE; x++) wall_tile(x0 + x, y0 + y, dun_type[0].wall, dun_type[0].walls);
}

static int put_item(struct dungeon *d, int n, const char *name, int sprite) {
    int in = create_item((char *)name), what = d->l.mark[n].what;

    if (!in) return 0;
    if (sprite) it[in].sprite = sprite;
    snprintf(it[in].name, sizeof(it[in].name), "%s", what == DUNM_EXIT ? "Door" : mark_name(d, n));
    if (what == DUNM_OLD) {
        it[in].drdata[0] = d->old->nr;
        it[in].drdata[1] = d->old->depth;
        snprintf(it[in].description, sizeof(it[in].description), "An ancient altar, fulfilling some purpose only known to the Wizard of Yendor");
    }
    it[in].drdata[2] = n;
    if (!set_item_map(in, edge_x(d->slot) + d->l.mark[n].x, edge_y(d->slot) + d->l.mark[n].y)) {
        elog("dungeon %u: no room for %s", d->number, it[in].name);
        destroy_item(in);
        return 0;
    }
    return d->item[n] = in;
}

static void build(struct dungeon *d) {
    static const struct {
        int sprite, light;
    } look[] = {{0, 0}, {0, 0}, {59396, 40}, {59394, 40}, {59402, 80}, {0, 40}, {0, 0}, {0, 0}};
    const struct dun_type *t = dun_type + d->l.type;
    int x, y, x0 = edge_x(d->slot), y0 = edge_y(d->slot), n, in, what;

    clear_slot(d->slot);
    for (y = 0; y < DUN_SIZE; y++) {
        for (x = 0; x < DUN_SIZE; x++) {
            if (d->l.tile[y][x] == DUN_WALL) wall_tile(x0 + x, y0 + y, t->wall, t->walls);
            else floor_tile(x0 + x, y0 + y, t->floor);
        }
    }
    for (n = 0; n < d->l.marks; n++) {
        what = d->l.mark[n].what;
        if (what == DUNM_EXIT) put_item(d, n, "dungeon_exit", 0);
        else if (is_shrine(what)) put_item(d, n, "dungeon_shrine", what == DUNM_OLD ? d->old->sprite : look[what].sprite);
    }
    for (n = 0; n < d->l.seals; n++) {
        d->l.tile[d->l.seal_y[n]][d->l.seal_x[n]] = DUN_DOOR;
        if (!(in = create_item("dungeon_seal")) || !set_item_map(in, x0 + d->l.seal_x[n], y0 + d->l.seal_y[n])) {
            elog("dungeon %u: the boss's door stands open", d->number); // he is not there before it should be
            if (in) destroy_item(in);
            continue;
        }
        it[in].drdata[2] = NO_MARK;
        d->seal[n] = in;
    }
    for (n = 0; n < d->l.decos; n++) {
        x = x0 + d->l.deco[n].x;
        y = y0 + d->l.deco[n].y;
        if (d->l.deco[n].what == DUND_LITTER) {
            map[x + y * MAXMAP].fsprite = t->litter[d->l.deco[n].nr];
            continue;
        }
        if (d->l.deco[n].what == DUND_BLOCK) { // one sees over it
            floor_tile(x, y, t->floor);
            map[x + y * MAXMAP].fsprite = t->block[d->l.deco[n].nr];
            map[x + y * MAXMAP].flags |= MF_MOVEBLOCK;
            continue;
        }
        if (d->l.deco[n].what == DUND_TENT) { // the tiles are walls already
            for (what = 0; what < 9; what++) {
                floor_tile(x + what % 3 - 1, y + what / 3 - 1, t->floor);
                map[x + what % 3 - 1 + (y + what / 3 - 1) * MAXMAP].fsprite = t->tent;
                map[x + what % 3 - 1 + (y + what / 3 - 1) * MAXMAP].flags |= MF_MOVEBLOCK | MF_SIGHTBLOCK;
            }
            continue;
        }
        if (d->l.deco[n].what == DUND_FIRE) floor_tile(x, y, t->floor);
        if ((in = create_item((char *)(d->l.deco[n].what == DUND_FIRE ? t->fire : t->light))) && !set_item_map(in, x, y)) destroy_item(in);
    }
    reset_los(x0 + DUN_SIZE / 2, y0 + DUN_SIZE / 2);
}

// ---- monsters ----

static int lives(int cn, unsigned int serial) { return cn > 0 && ch[cn].flags && ch[cn].serial == serial && !(ch[cn].flags & CF_DEAD); }

static void note(int cn, struct dungeon *d, int pack, int nr) {
    struct dungeon_mob_data *dat = get_data(cn, DRD_DUNGEONMOB, sizeof(struct dungeon_mob_data));

    dat->number = d->number;
    dat->slot = d->slot;
    dat->pack = pack;
    dat->nr = nr;
}

static int wakes(const struct dungeon *d, int cn, int x, int y) { // a monster at this place of the map
    int dist = max(abs(ch[cn].x - x), abs(ch[cn].y - y));

    return dist <= WAKE_CLOSE || (dist <= (dun_type[d->l.type].layout == DUNL_ROOMS ? WAKE_TILES : WAKE_WIDE) && los_can_see(cn, ch[cn].x, ch[cn].y, x, y, DISTMAX));
}

// Those of a group who live and aren't on the map. 0: one of them has no place at the moment.
static int make_pack(struct dungeon *d, int n) {
    const struct dun_pack *p = d->l.pack + n;
    int k, cn, all = 1;

    for (k = 0; k < p->cnt; k++) {
        if ((d->dead[n] >> k & 1) || lives(d->cn[n][k], d->serial[n][k])) continue;
        d->cn[n][k] = 0;
        if (used_chars > maxchars - CHARS_LEFT) return 1; // later: mend_packs() tries every second, and they don't count as lost
        if (!(cn = dungeon_mob_create(d->l.type, p->m[k].kind, d->depth, d->members, edge_x(d->slot) + p->m[k].x, edge_y(d->slot) + p->m[k].y))) {
            all = 0;
            continue;
        }
        note(cn, d, n, k);
        d->cn[n][k] = cn;
        d->serial[n][k] = ch[cn].serial;
    }
    return all;
}

static void wake(struct dungeon *d, int who) { // he has moved
    int n, k, cn, x0 = edge_x(d->slot), y0 = edge_y(d->slot), x = ch[who].x - x0, y = ch[who].y - y0;

    for (n = 0; n < d->l.packs; n++) {
        struct dun_pack *p = d->l.pack + n;
        int near = 0;

        for (k = 0; k < p->cnt && !near; k++) near = d->near[n] ? max(abs(p->m[k].x - x), abs(p->m[k].y - y)) <= SLEEP_TILES : wakes(d, who, x0 + p->m[k].x, y0 + p->m[k].y);
        if (!near) continue;
        if (!d->near[n]) make_pack(d, n); // who is missing: mend_packs()
        d->near[n] = ticker;
    }
    // behind his door there is nobody until it opens: nothing to hit, to lure or to cast at
    if (d->open && !d->state && !lives(d->boss, d->boss_serial) && wakes(d, who, x0 + d->l.mark[1].x, y0 + d->l.mark[1].y)) {
        if ((cn = dungeon_mob_create(d->l.type, DUNK_BOSS, d->depth, d->members, x0 + d->l.mark[1].x, y0 + d->l.mark[1].y))) {
            note(cn, d, 0, 0);
            d->boss = cn;
            d->boss_serial = ch[cn].serial;
        }
    }
}

// Nobody near for a while: those who are unhurt and at home go back into the layout.
static void sleep_again(struct dungeon *d) {
    int n, k, cn, who;

    for (n = 0; n < d->l.packs; n++) {
        if (!d->near[n] || ticker - d->near[n] < SLEEP_TIME) continue;
        for (k = 0; k < d->members; k++) { // wake() sees only who moves, somebody may rest there
            if (!(who = d->m[k].cn) || !ch[who].flags || ch[who].serial != d->m[k].serial) continue;
            for (cn = 0; cn < d->l.pack[n].cnt; cn++)
                if (max(abs(edge_x(d->slot) + d->l.pack[n].m[cn].x - ch[who].x), abs(edge_y(d->slot) + d->l.pack[n].m[cn].y - ch[who].y)) <= SLEEP_TILES) d->near[n] = ticker;
        }
        if (d->near[n] == ticker) continue;
        for (k = 0; k < d->l.pack[n].cnt; k++) {
            cn = d->cn[n][k];
            if (!(d->dead[n] >> k & 1) && lives(cn, d->serial[n][k]) && (ch[cn].hp < ch[cn].value[0][V_HP] * POWERSCALE || fight_driver_nearest(cn))) break;
        }
        if (k < d->l.pack[n].cnt) continue;
        for (k = 0; k < d->l.pack[n].cnt; k++) {
            if (!(d->dead[n] >> k & 1) && lives(d->cn[n][k], d->serial[n][k])) remove_destroy_char(d->cn[n][k]);
            d->cn[n][k] = 0;
        }
        d->near[n] = 0;
    }
}

// ---- the boss's door ----

static void open_door(struct dungeon *d) {
    int n, k, x, y;
    char text[120];

    if (d->open) return;
    d->open = 1;
    for (n = 0; n < d->l.seals; n++) {
        x = d->l.seal_x[n];
        y = d->l.seal_y[n];
        if (d->seal[n]) {
            remove_item_map(d->seal[n]);
            destroy_item(d->seal[n]);
            d->seal[n] = 0;
        }
        d->l.tile[y][x] = DUN_FLOOR;
        for (k = 0; k < d->members; k++) d->m[k].sent[y] &= ~(1ull << x); // who has seen it closed hears that it is open
        reset_los(edge_x(d->slot) + x, edge_y(d->slot) + y);
    }
    sound_area(edge_x(d->slot) + d->l.seal_x[0], edge_y(d->slot) + d->l.seal_y[0], 3);
    snprintf(text, sizeof(text), "The seal breaks! The door to the %s is open.", dun_type[d->l.type].boss_name);
    tell_all(d, text);
    tel("dungeon", "what=door nr=%u secs=%d slain=%d of=%d", d->number, (ticker - d->opened) / TICKS, d->slain, total(d));
}

static void count(struct dungeon *d, int pack, int nr) { // one is dead, pack -1: the boss
    int n, units = pack < 0 ? 1 : dun_weight(d->l.pack[pack].m[nr].kind);

    if (pack >= 0) d->dead[pack] |= 1 << nr;
    d->slain += units;
    for (n = 0; n < d->members; n++)
        if (d->m[n].cn) d->m[n].slain += units;
    if (d->slain >= dun_need(d->l.units)) open_door(d);
}

// Every monster that is not dead must be there to be slain, or the boss's door
// never opens: one that got lost (a god removed it or took it elsewhere) is
// made again, and one that can't be made for DUN_LOST_TIME counts as slain.
static void mend_packs(struct dungeon *d) {
    int n, k, cn;

    for (n = 0; n < d->l.packs; n++) {
        if (!d->near[n]) {
            d->lacks[n] = 0;
            continue;
        }
        for (k = 0; k < d->l.pack[n].cnt; k++) {
            cn = d->cn[n][k];
            if (!(d->dead[n] >> k & 1) && lives(cn, d->serial[n][k]) && slot_at(ch[cn].x, ch[cn].y) != d->slot) remove_destroy_char(cn);
        }
        if (make_pack(d, n)) {
            d->lacks[n] = 0;
            continue;
        }
        if (!d->lacks[n]) d->lacks[n] = ticker;
        if (ticker - d->lacks[n] < DUN_LOST_TIME * TICKS) continue;
        d->lacks[n] = 0;
        for (k = 0; k < d->l.pack[n].cnt; k++) {
            if ((d->dead[n] >> k & 1) || d->cn[n][k]) continue;
            elog("dungeon %u: no place for monster %d of group %d, it counts as slain", d->number, k, n);
            count(d, n, k);
        }
    }
}

// ---- pay ----

// Who put this down, so that it can be kept for him when everything collapses.
static void lays(struct dungeon *d, int in, int ID) {
    int n;

    for (n = 0; n < LAID && (d->laid[n].in != in || d->laid[n].serial != it[in].serial); n++);
    if (n == LAID) n = d->next_laid++ % LAID;
    d->laid[n].in = in;
    d->laid[n].serial = it[in].serial;
    d->laid[n].ID = ID;
}

// For who finds it when the boss dies, or an elite: at so many of so many chances an item of any slot, and an orb of one skill.
static int find_gear(int cn, int depth, int num, int den) { return rare_roll(cn, RARE_ANYSLOT + demonkind_tier(depth) - 1, num, den * DUN_GEAR_RUNS) ? demonkind_anyslot(depth) : 0; }

static int find_orb(int cn, int num, int den) { return rare_roll(cn, RARE_SKILLORB, num, den * DUN_ORB_RUNS) ? skillorb_create(skillorb_stats[RANDOM(skillorb_cnt)]) : 0; }

static void give_thing(struct dungeon *d, int cn, int in) {
    if (!in) return;
    log_char(cn, LOG_SYSTEM, 0, "\260c3You take %s from his remains.", it[in].name);
    dlog(cn, in, "from the boss of a random dungeon");
    econ_item(cn, ECON_QUEST, in, 1);
    if (give_char_item(cn, in)) return;
    if (drop_item(in, ch[cn].x, ch[cn].y) || drop_item_extended(in, ch[cn].x, ch[cn].y, 4)) {
        log_char(cn, LOG_SYSTEM, 0, "You can't carry it, so it lies at your feet.");
        set_expire(in, TICKS * 60 * 60 * 24); // as long as the dungeon
        lays(d, in, ch[cn].ID);
        return;
    }
    log_char(cn, LOG_SYSTEM, 0, "You can't carry it. The grave keeper puts it into your depot, where you find it when you log in again.");
    exchange_grave(ch[cn].ID, &in, 1);
    destroy_item(in);
}

static void give_orb(struct dungeon *d, int cn, int orb) {
    if (!orb) return;
    tel("skillorb", "what=found id=%d lvl=%d lord=%d skill=%d", ch[cn].ID, ch[cn].level, d->depth, it[orb].drdata[0]);
    give_thing(d, cn, orb);
}

// Every member who helped to slay an elite, or stood near while another one
// did, gets his part of the run's reward at once. Not killshare_looters():
// the group may have broken up since the opening, and a level far above the
// dungeon's only costs the exp of the kill itself.
static void pay_elite(struct dungeon *d, int victim, int killer, int kind) {
    int helped[PARTY_MAX] = {0}, any = 0, n, cn, level, exp, rare, gear, orb;
    struct member *m;

    for (n = 0; n < d->members; n++) {
        if (!(cn = d->m[n].cn) || !lives(cn, d->m[n].serial)) continue;
        if (killshare_helped(victim, killer, cn)) helped[n] = any = 1;
    }
    if (!any) return;
    for (n = 0; n < d->members; n++) {
        m = d->m + n;
        cn = m->cn;
        if (!cn || !lives(cn, m->serial) || slot_at(ch[cn].x, ch[cn].y) != d->slot) continue;
        if (!helped[n] && !killshare_party_near(victim, cn)) continue;
        level = ch[cn].level;
        m->elites++;
        exp = dun_elite_exp(pot_of(d, cn), m->elites);
        rare = dun_elite_rare(m->elites);
        gear = find_gear(cn, d->depth, 1, rare);
        orb = find_orb(cn, dun_worth(d->depth, level), rare * 100);
        log_char(cn, LOG_SYSTEM, 0, "\260c3%s is dead! Your reward: %d experience.", ch[victim].name, player_exp(cn, exp));
        if (exp) give_exp_bonus(cn, exp);
        give_thing(d, cn, gear);
        give_orb(d, cn, orb);
        tel("dungeon", "what=elite nr=%u id=%d lvl=%d depth=%d size=%d secs=%d kind=%d nth=%d exp=%d gear=%d orb=%d", d->number, ch[cn].ID, level, d->depth, d->members, (ticker - d->opened) / TICKS, kind, m->elites, exp, gear ? 1 : 0, orb ? 1 : 0);
    }
}

// What the dead boss is worth to somebody by now. It grows with every monster
// he slays later. The first time at a level counts from DUN_FIRST_SHARE on.
static void pay_boss(struct dungeon *d, struct member *m, int now) { // now: he has just heard of his death
    int cn = m->cn, per = percent_of(d, m), was = m->shared, depth = d->depth, level = ch[cn].level, worth = dun_worth(depth, level);
    int begins = 0, exp, points = 0, orb = 0, gear = 0;
    struct dungeon_ppd *p;

    if (!m->credited || !(p = paid(cn)) || (per <= was && !now)) return;
    m->shared = per;
    exp = max(0, dun_boss_exp(pot_of(d, cn), per) - m->boss_paid);
    m->boss_paid += exp;

    if (!m->is_first && per >= DUN_FIRST_SHARE && !dun_is_paid(p, depth)) {
        dun_set_paid(p, depth);
        m->is_first = begins = 1;
        m->first = dun_first_exp(depth, level, army_points(cn));
        m->first_points = dun_first_military(depth, level);
        gear = demonkind_anyslot(depth);
    }
    if (m->is_first) {
        exp += (long long)m->first * per / 100 - (long long)m->first * m->first_paid / 100;
        points = m->first_points * per / 100 - m->first_points * m->first_paid / 100;
        m->first_paid = per;
    } else gear = find_gear(cn, depth, per - was, 100);
    orb = find_orb(cn, per * worth / 100 - was * worth / 100, 100);

    if (begins) log_char(cn, LOG_SYSTEM, 0, "\260c3Your reward: %d experience and %d military points, for your first time at level %d.", player_exp(cn, exp), points, depth);
    else if (now && exp) log_char(cn, LOG_SYSTEM, 0, "\260c3Your reward: %d experience.", player_exp(cn, exp));
    if (points) give_military_pts_no_npc(cn, points, 0);
    if (exp) give_exp_bonus(cn, exp);
    give_thing(d, cn, gear);
    give_orb(d, cn, orb);
    if (now || begins || gear || orb) {
        tel("dungeon", "what=boss nr=%u id=%d lvl=%d depth=%d size=%d secs=%d slain=%d of=%d pay=%d first=%d exp=%d pts=%d gear=%d orb=%d later=%d", d->number, ch[cn].ID, level, depth, d->members,
            (ticker - d->opened) / TICKS, d->slain, total(d), per, m->is_first, exp, points, gear ? 1 : 0, orb ? 1 : 0, !now);
    }
}

// The boss is dead and this member is here: the next level is open to him, whatever his part in it was.
static void credit(struct dungeon *d, struct member *m) {
    int cn = m->cn, per = percent_of(d, m), depth = d->depth, next;
    struct dungeon_ppd *p = paid(cn);
    struct shrine_ppd *s = shrines(cn);

    if (m->credited || !p || !s) return;
    m->credited = 1;
    if (per) p->runs++;

    log_char(cn, LOG_SYSTEM, 0, "\260c3%s is dead!", dun_type[d->l.type].boss_name);
    next = dun_unlock(depth, s->continuity);
    if (next > dun_next_level(s->continuity)) {
        s->continuity = next;
        p->seen = next; // or dun_sync() would think that 3.5's shrines did it
        log_char(cn, LOG_SYSTEM, 0, "\260c3You may open dungeons of level %d now.", next);
        sendquestlog(cn, ch[cn].player);
    }
    dlog(cn, 0, "boss of a level %d dungeon, %d percent slain, first=%d", depth, per, !dun_is_paid(p, depth));
    pay_boss(d, m, 1);
    if (per >= 100) return;
    if (!dun_is_paid(p, depth)) log_char(cn, LOG_SYSTEM, 0, "You missed most of the fighting, so this does not count as your first time at level %d yet.", depth);
    else if (per) log_char(cn, LOG_SYSTEM, 0, "You missed some of the fighting, so there is less here for you.");
    else log_char(cn, LOG_SYSTEM, 0, "You missed the fighting, so there is no reward here for you.");
}

// The gate to the Wizard of Yendor, behind the boss of the last level: at its
// place, or beside it if somebody or something is there.
static int gate_fits(const struct dungeon *d, int x, int y, int beside) { // in the layout
    int m = edge_x(d->slot) + x + (edge_y(d->slot) + y) * MAXMAP, n;

    if (x < 1 || y < 1 || x > DUN_SIZE - 2 || y > DUN_SIZE - 2 || d->l.tile[y][x] != DUN_FLOOR) return 0;
    if (map[m].it || map[m].ch || (map[m].flags & (MF_MOVEBLOCK | MF_TMOVEBLOCK))) return 0;
    for (n = 0; n < 9 && beside; n++) // one can walk round it
        if (d->l.tile[y + n / 3 - 1][x + n % 3 - 1] != DUN_FLOOR) return 0;
    return 1;
}

static void place_gate(struct dungeon *d) {
    int n, x, y, dist, x0, y0;

    for (n = 0; n < d->l.marks && d->l.mark[n].what != DUNM_GATE; n++);
    if (n == d->l.marks || d->item[n]) return;
    x0 = d->l.mark[n].x;
    y0 = d->l.mark[n].y;
    for (dist = 0; dist <= GATE_BESIDE; dist++) {
        for (y = y0 - dist; y <= y0 + dist; y++) {
            for (x = x0 - dist; x <= x0 + dist; x++) {
                if (max(abs(x - x0), abs(y - y0)) != dist || !gate_fits(d, x, y, dist)) continue;
                d->l.mark[n].x = x;
                d->l.mark[n].y = y;
                if (put_item(d, n, "dungeon_gate", 0)) return;
                d->l.mark[n].x = x0;
                d->l.mark[n].y = y0;
            }
        }
    }
}

void dungeon_slain(int cn, int co, struct dungeon_mob_data *dat) {
    struct dungeon *d = dungeon_of(dat);
    int n;

    if (!d) return;
    if (dat->kind == DUNK_BOSS ? d->state : d->dead[dat->pack] >> dat->nr & 1) return;
    count(d, dat->kind == DUNK_BOSS ? -1 : dat->pack, dat->nr);
    if (dun_is_elite(dat->kind)) pay_elite(d, cn, co, dat->kind);

    if (dat->kind == DUNK_BOSS) {
        d->state = 1;
        d->died = ticker;
        d->boss = 0;
        place_gate(d);
        for (n = 0; n < d->l.marks && !(is_shrine(d->l.mark[n].what) && d->item[n]); n++);
        if (n < d->l.marks) tell_all(d, "Somewhere in this dungeon a shrine wakes. Your map shows where.");
    }
    for (n = 0; n < d->members; n++) {
        if (!d->m[n].cn) continue;
        if (d->state) credit(d, d->m + n);
        pay_boss(d, d->m + n, 0);
    }
}

// ---- who is inside ----

static void look_around(struct dungeon *d, struct member *m) {
    int cn = m->cn, x, y, x0 = edge_x(d->slot), y0 = edge_y(d->slot), px = ch[cn].x - x0, py = ch[cn].y - y0;

    m->x = ch[cn].x;
    m->y = ch[cn].y;
    wake(d, cn);
    for (y = max(0, py - SEE_TILES); y <= min(DUN_SIZE - 1, py + SEE_TILES); y++) {
        for (x = max(0, px - SEE_TILES); x <= min(DUN_SIZE - 1, px + SEE_TILES); x++) {
            if (known(d, x, y) || !los_can_see(cn, ch[cn].x, ch[cn].y, x0 + x, y0 + y, DISTMAX)) continue;
            d->known[y] |= 1ull << x;
        }
    }
}

static void enter(struct dungeon *d, struct member *m, int cn) {
    unsigned char b[64];
    struct dungeon_ppd *p = paid(cn);

    m->cn = cn;
    m->serial = ch[cn].serial;
    m->ever = 1;
    m->sent_tick = ticker;
    memset(m->sent, 0, sizeof(m->sent));
    send(cn, b, dun_msg_start(b, d->number, m->is_first || (p && !dun_is_paid(p, d->depth)), d->depth, edge_x(d->slot), edge_y(d->slot), d->members, d->l.type));
    look_around(d, m);
    send_tiles(d, m);
    if (d->state) credit(d, m);
    send_rest(d, m, 1);
}

static void leave(struct member *m, int reason) {
    unsigned char b[8];

    if (lives(m->cn, m->serial) || (ch[m->cn].flags && ch[m->cn].serial == m->serial)) send(m->cn, b, dun_msg_end(b, reason));
    m->cn = 0;
    m->left = ticker;
}

static int to_lobby(int cn) {
    return teleport_char_driver_extended(cn, LOBBY_X, LOBBY_Y, 6) || teleport_char_driver_extended(cn, 245, 250, 8) || teleport_char_driver_extended(cn, 235, 250, 8) || change_area(cn, ch[cn].resta, ch[cn].restx, ch[cn].resty);
}

static struct member *inside(int cn, struct dungeon **dp) { // as which member he is counted, NULL: none
    int n, k;

    for (n = 0; n < DUN_SLOTS; n++) {
        if (!dungeon[n].number) continue;
        for (k = 0; k < dungeon[n].members; k++) {
            if (dungeon[n].m[k].cn != cn || dungeon[n].m[k].serial != ch[cn].serial) continue;
            *dp = dungeon + n;
            return dungeon[n].m + k;
        }
    }
    return NULL;
}

static void tell_opener(int cn) {
    int n;

    for (n = 0; n < DUN_SLOTS; n++) {
        if (!dungeon[n].number || !dungeon[n].untold || dungeon[n].m[0].ID != ch[cn].ID) continue;
        dungeon[n].untold = 0;
        log_char(cn, LOG_SYSTEM, 0, "\260c3Your dungeon of level %d is open. Say \"enter\" to the Apprentice to go in.", dungeon[n].depth);
    }
}

void dungeon_player(int cn, int first) {
    struct dungeon *d = NULL, *here = NULL;
    struct member *m;
    int slot, in;

    if (!ready || cn < 1 || cn >= MAXCHARS || !(ch[cn].flags & CF_PLAYER) || (ch[cn].flags & CF_DEAD) || ch[cn].action == AC_DIE) return;

    tell_opener(cn);
    slot = slot_at(ch[cn].x, ch[cn].y);
    if (slot >= 0 && dungeon[slot].number) here = dungeon + slot;
    m = inside(cn, &d);
    if (m && first) { // the old connection was lost, this one knows nothing yet
        m->cn = 0;
        m = NULL;
    }
    if (m && d != here) {
        leave(m, 0);
        m = NULL;
    }
    if (slot < 0) return;

    if (!m) {
        if (here && (m = member_of(here, ch[cn].ID))) {
            enter(here, m, cn);
            return;
        }
        if (ch[cn].flags & CF_GOD) return;
        if (to_lobby(cn)) log_char(cn, LOG_SYSTEM, 0, here ? "This dungeon belongs to others." : "The dungeon has collapsed.");
        return;
    }
    if (ch[cn].action == AC_DROP && (in = ch[cn].citem) && ch[cn].act1 == in) lays(here, in, m->ID);
    if (m->x != ch[cn].x || m->y != ch[cn].y) look_around(here, m);
    if (ticker - m->sent_tick < TICKS) return;
    m->sent_tick = ticker;
    send_tiles(here, m);
    send_rest(here, m, 0);
}

// ---- closing ----

static int worth_keeping(int in) { // money, potions and junk go with the dungeon
    if (!(it[in].flags & IF_TAKE) || (it[in].flags & (IF_MONEY | IF_LABITEM)) || it[in].driver == IDR_POTION) return 0;
    return !loot_trash(it + in);
}

// What lies there and was never taken, and is worth something: on the ground
// whoever put it down gets it, in the body of a monster who had the right to
// take it. Bodies of players are clear_tile()'s.
static int keep_things(struct dungeon *d) {
    static int list[DUN_SIZE * DUN_SIZE];
    int n, k, x, y, in, ct, cn, cnt, all = 0;

    for (n = 0; n < d->members; n++) {
        unsigned int ID = d->m[n].ID;

        cnt = 0;
        for (y = 0; y < DUN_SIZE; y++) {
            for (x = 0; x < DUN_SIZE; x++) {
                if (!(in = map[edge_x(d->slot) + x + (edge_y(d->slot) + y) * MAXMAP].it) || (it[in].flags & IF_PLAYERBODY)) continue;
                if (!it[in].content) {
                    for (k = 0; k < LAID && (d->laid[k].in != in || d->laid[k].serial != it[in].serial); k++);
                    if ((k < LAID ? d->laid[k].ID : d->m[0].ID) == ID && worth_keeping(in) && cnt < ARRAYSIZE(list)) list[cnt++] = in; // not known: the one who opened it
                    continue;
                }
                for (ct = it[in].content; ct; ct = con[ct].next_share) {
                    unsigned int whose = con[ct].owner & 0x80000000 ? con[ct].owner : con[ct].killer; // a share, or a monster's body

                    if (whose != (ID | 0x80000000)) continue;
                    for (k = 0; k < CONTAINERSIZE; k++)
                        if (con[ct].item[k] && worth_keeping(con[ct].item[k]) && cnt < ARRAYSIZE(list)) list[cnt++] = con[ct].item[k];
                }
            }
        }
        if (!cnt) continue;
        all += cnt;
        for (k = 0; k < cnt; k++) ilog("random dungeon %u closes: %s (%u) goes to the grave keeper for character %u", d->number, it[list[k]].name, it[list[k]].serial, ID);
        exchange_grave(ID, list, cnt);
        for (cn = getfirst_char(); cn; cn = getnext_char(cn)) {
            if (!(ch[cn].flags & CF_PLAYER) || ch[cn].ID != ID) continue;
            if (cnt == 1) log_char(cn, LOG_SYSTEM, 0, "\260c3You left %s behind. The grave keeper puts it into your depot, where you find it when you log in again.", it[list[0]].name);
            else log_char(cn, LOG_SYSTEM, 0, "\260c3You left %d things behind. The grave keeper puts them into your depot, where you find them when you log in again.", cnt);
        }
    }
    return all;
}

static int somebody_dies(const struct dungeon *d) { // a player is falling: out of here only when he is done with it
    int n, cn;

    for (n = 0; n < DUN_SIZE * DUN_SIZE; n++) {
        cn = map[edge_x(d->slot) + n % DUN_SIZE + (edge_y(d->slot) + n / DUN_SIZE) * MAXMAP].ch;
        if (cn && (ch[cn].flags & CF_PLAYER) && ((ch[cn].flags & CF_DEAD) || ch[cn].action == AC_DIE)) return 1;
    }
    return 0;
}

static void close_dungeon(struct dungeon *d, const char *why) {
    int n, x, y, cn, x0 = edge_x(d->slot), y0 = edge_y(d->slot), kept;

    for (y = 0; y < DUN_SIZE; y++) { // gods and those who lost their connection too
        for (x = 0; x < DUN_SIZE; x++) {
            if (!(cn = map[x0 + x + (y0 + y) * MAXMAP].ch) || !(ch[cn].flags & CF_PLAYER)) continue;
            for (n = 0; n < d->members; n++)
                if (d->m[n].cn == cn) leave(d->m + n, 1);
            log_char(cn, LOG_SYSTEM, 0, "\260c3The dungeon collapses behind you.");
            if (!to_lobby(cn)) exit_char(cn);
        }
    }
    kept = keep_things(d);
    tel("dungeon", "what=closed nr=%u why=%s depth=%d size=%d secs=%d slain=%d of=%d done=%d kept=%d", d->number, why, d->depth, d->members, (ticker - d->opened) / TICKS, d->slain, total(d), d->state, kept);
    d->number = 0;
    gearcap_dungeon(d->slot, 0);
    clear_slot(d->slot);
}

static void watch(struct dungeon *d) {
    static const int warn[] = {60, 30, 10};
    struct dun_clock *c = &d->clock;
    int n, k, in = 0, wait = 0, rare = 0, left;

    if (d->state) place_gate(d); // if there was no room for it

    for (n = 0; n < d->members; n++) {
        struct member *m = d->m + n;

        if (m->cn && (!ch[m->cn].flags || ch[m->cn].serial != m->serial || slot_at(ch[m->cn].x, ch[m->cn].y) != d->slot)) leave(m, 0); // logged out or died, without a last tick of his own
        for (k = 0; k < d->l.marks; k++) // the one that is used up elsewhere: /weld writes it down in the shrine itself
            if (d->l.mark[k].what == DUNM_WELD && d->item[k] && gearsmith_shrine_used(d->item[k], m->ID)) m->taken |= 1u << k;
        if (m->cn) {
            in++;
            wait += waits_for(d, m, 0);
            rare += waits_for(d, m, 1);
        } else if (m->ever && ticker - m->left < DUN_WAIT_TIME * TICKS) { // he may be back in a moment, with an orb too
            if (!m->credited || waits_for(d, m, 0)) wait++;
            rare += waits_for(d, m, 1);
        }
    }
    c->now = ticker;
    c->tps = TICKS;
    c->empty_since = in ? 0 : c->empty_since ? c->empty_since
                                             : ticker;
    if (!d->state || wait) c->done_since = d->rare_since = 0;
    else if (rare) {
        if (!d->rare_since) d->rare_since = ticker;
        c->done_since = d->rare_since + RARE_TIME * TICKS;
    } else if (!c->done_since || c->done_since > ticker) c->done_since = ticker;

    n = dun_closes_at(c);
    if (!d->closes != !n) d->warned = 0;
    d->closes = n;
    if (!n) {
        if (d->state == 2) d->state = 1;
        return;
    }
    left = (n - ticker) / TICKS;
    if (d->state && left <= DUN_DONE_TIME) d->state = 2;
    if (in) {
        for (n = ARRAYSIZE(warn) - 1; n >= 0; n--) {
            if (left > warn[n] || d->warned > n) continue;
            d->warned = n + 1;
            char text[80];
            snprintf(text, sizeof(text), "The dungeon collapses in %d seconds.", max(1, left));
            tell_all(d, text);
            break;
        }
    }
    if (ticker >= d->closes && !somebody_dies(d)) close_dungeon(d, c->done_since && c->done_since + DUN_DONE_TIME * TICKS <= ticker ? "done" : "empty");
}

void dungeon_tick(void) {
    static int last;
    int n, x, y;

    if (!ready) {
        gearcap_grid(DUN_COLS, DUN_SIZE);
        for (y = DUN_EDGE; y < DUN_EDGE + DUN_COLS * DUN_SIZE; y++) // 3.5's doors and floors
            for (x = DUN_EDGE; x < DUN_EDGE + DUN_COLS * DUN_SIZE; x++)
                if (!map[x + y * MAXMAP].ch || !(ch[map[x + y * MAXMAP].ch].flags & CF_PLAYER)) clear_tile(x, y);
        for (y = DUN_EDGE; y < 245; y++)
            for (x = DUN_EDGE; x < 246; x++) {
                if (map[x + y * MAXMAP].ch) continue;
                if (slot_at(x, y) < 0 && map[x + y * MAXMAP].it) clear_tile(x, y);
                wall_tile(x, y, dun_type[0].wall, dun_type[0].walls);
            }
        ready = 1;
        xlog("random dungeons: %d places of %d x %d", DUN_SLOTS, DUN_SIZE, DUN_SIZE);
    }
    if (ticker - last < TICKS) return;
    last = ticker;
    for (n = 0; n < DUN_SLOTS; n++) {
        if (!dungeon[n].number || dungeon[n].making.on) continue;
        sleep_again(dungeon + n);
        mend_packs(dungeon + n);
        watch(dungeon + n);
    }
}

// ---- the Apprentice ----

static struct dungeon *open_of(int ID) { // one with this member whose boss lives
    int n;

    for (n = 0; n < DUN_SLOTS; n++)
        if (dungeon[n].number && !dungeon[n].state && member_of(dungeon + n, ID)) return dungeon + n;
    return NULL;
}

static struct dungeon *any_of(int ID) { // to go back into: the open one, else one that is done and still there
    struct dungeon *d = open_of(ID);
    int n;

    for (n = 0; n < DUN_SLOTS && !d; n++)
        if (dungeon[n].number && member_of(dungeon + n, ID)) d = dungeon + n;
    return d;
}

static void go_in(int cn, int co, struct dungeon *d) {
    if (!teleport_char_driver_extended(co, edge_x(d->slot) + d->l.start_x, edge_y(d->slot) + d->l.start_y, 3)) say(cn, "Something is in the way, %s. Please try again.", ch[co].name);
}

static void add_member(struct dungeon *d, int cn) {
    struct member *m = d->m + d->members++;

    memset(m, 0, sizeof(*m));
    m->ID = ch[cn].ID;
    snprintf(m->name, sizeof(m->name), "%s", ch[cn].name);
}

static void opened(struct dungeon *d) { // its layout is made
    int cn = d->making.cn, co = d->making.co, n, who;
    int here = (ch[co].flags & CF_PLAYER) && !(ch[co].flags & CF_DEAD) && ch[co].action != AC_DIE && ch[co].serial == d->making.serial && ch[co].x >= LOBBY_LEFT && ch[co].y >= LOBBY_TOP && slot_at(ch[co].x, ch[co].y) < 0;

    d->making.on = 0;
    d->opened = ticker;
    build(d);
    gearcap_dungeon(d->slot, d->depth);

    for (n = 1; n < d->members; n++) {
        for (who = getfirst_char(); who; who = getnext_char(who))
            if ((ch[who].flags & CF_PLAYER) && ch[who].ID == d->m[n].ID) log_char(who, LOG_SYSTEM, 0, "\260c3%s has opened a dungeon of level %d for your group. Say \"enter\" to the Apprentice to go in.", d->m[0].name, d->depth);
    }
    tel("dungeon", "what=open nr=%u id=%d lvl=%d depth=%d size=%d type=%d seed=%u tries=%d monsters=%d of=%d shrine=%d", d->number, d->m[0].ID, d->level, d->depth, d->members, d->l.type, d->l.seed, d->l.tries, d->l.monsters + 1, total(d), d->making.extra & 15);
    if (!here) { // gone in the meantime, it waits for him: dungeon_player()
        d->untold = 1;
        return;
    }
    say(cn, "A dungeon of level %d is open for you, %s.", d->depth, ch[co].name); // which type he sees inside
    dlog(co, 0, "opened a level %d dungeon (type %d, %d players, seed %u)", d->depth, d->l.type, d->members, d->l.seed);
    go_in(cn, co, d);
}

// A few tries each tick, so nobody in the area feels it. A timer, because the Apprentice, who calls dungeon_tick(), thinks only once a second.
static void make_more(int unused1, int unused2, int unused3, int unused4, int unused5) {
    struct dungeon *d = NULL;
    int n;

    for (n = 0; n < DUN_SLOTS; n++)
        if (dungeon[n].number && dungeon[n].making.on && (!d || dungeon[n].number < d->number)) d = dungeon + n;
    if (!d) {
        making = 0;
        return;
    }
    making = set_timer(ticker + 1, make_more, 0, 0, 0, 0, 0);
    if (dun_generate_some(&d->l, d->making.type, d->making.seed, d->members, d->making.extra, d->making.tries, MAKE_TRIES, NULL)) {
        opened(d);
        return;
    }
    if ((d->making.tries += MAKE_TRIES) < DUN_TRIES) return;
    elog("no good dungeon from seed %u, type %d, size %d, extra %d", d->making.seed, d->making.type, d->members, d->making.extra);
    say(d->making.cn, "The magic fails me, %s. Please try again.", d->m[0].name);
    d->number = 0;
}

static void open_dungeon(int cn, int co, int depth, int type) {
    struct shrine_ppd *s = shrines(co);
    struct dungeon *d, *other;
    int IDs[PARTY_MAX], cnt = party_members(co, IDs), n, k, who, extra;

    if (!s) return;
    if (!depth) depth = dun_next_level(s->continuity);
    if (depth < DUN_LOWEST) {
        say(cn, "Sorry, %s, there are no dungeons below level %d.", ch[co].name, DUN_LOWEST);
        return;
    }
    if (!dun_may_open(depth, s->continuity)) {
        say(cn, "Sorry, %s, you may open dungeons up to level %d. Slay the lord of that one first.", ch[co].name, dun_next_level(s->continuity));
        return;
    }
    if ((other = open_of(ch[co].ID)) && other->making.on) {
        say(cn, "One moment, %s, it is being opened.", ch[co].name);
        return;
    }
    if (other) {
        say(cn, "You have a dungeon of level %d open already, %s. Say \260c4enter\260c0 to go there. Its lord must die before you may open another.", other->depth, ch[co].name);
        return;
    }
    for (n = 0; n < cnt; n++) {
        if (!(other = open_of(IDs[n]))) continue;
        say(cn, "%s of your group has a dungeon of level %d open, %s. Its lord must die first.", member_of(other, IDs[n])->name, other->depth, ch[co].name);
        return;
    }
    for (n = 0; n < DUN_SLOTS && dungeon[n].number; n++);
    if (n == DUN_SLOTS || used_chars > maxchars * 4 / 5) { // no place on the map, or for its monsters
        say(cn, "Sorry, %s, there is no room for another dungeon. Please try again in a few minutes.", ch[co].name);
        return;
    }

    d = dungeon + n;
    memset(d, 0, sizeof(*d));
    d->slot = n;
    d->depth = depth;
    d->level = ch[co].level;
    d->opened = ticker;
    add_member(d, co);
    for (k = 0; k < cnt && d->members < PARTY_MAX; k++) {
        if (IDs[k] == ch[co].ID) continue;
        for (who = getfirst_char(); who; who = getnext_char(who))
            if ((ch[who].flags & CF_PLAYER) && ch[who].ID == IDs[k] && ch[who].x >= LOBBY_LEFT && ch[who].y >= LOBBY_TOP && slot_at(ch[who].x, ch[who].y) < 0) break;
        if (who) add_member(d, who);
    }

    d->old = dun_old_pick(depth, s->used, RANDOM(10000));
    extra = dun_shrine(depth, dun_worth(depth, ch[co].level), d->old != NULL, RANDOM(100000));
    if (depth == DUN_GATE) extra |= DUNX_GATE;
    if (!++numbers) numbers++;
    d->number = numbers;
    d->making.on = 1;
    d->making.cn = cn;
    d->making.co = co;
    d->making.serial = ch[co].serial;
    d->making.type = type;
    d->making.extra = extra;
    d->making.seed = RANDOM(0x40000000) + 1;
    if (!making) making = set_timer(ticker + 1, make_more, 0, 0, 0, 0, 0);
}

static void list(int cn, int co) {
    struct shrine_ppd *s = shrines(co);
    struct dungeon *d = any_of(ch[co].ID);
    int n, used = 0;

    for (n = 0; n < DUN_SLOTS; n++) used += dungeon[n].number != 0;
    say(cn, "%d of %d dungeons are in use. You may open levels %d to %d, %s.", used, DUN_SLOTS, DUN_LOWEST, dun_next_level(s ? s->continuity : 0), ch[co].name);
    if (d) say(cn, "Your dungeon is of level %d%s. Say \260c4enter\260c0 to go there.", d->depth, d->state ? ", and its lord is dead" : d->open ? ", and the door to its lord is open"
                                                                                                                                                : "");
}

static const char *word(const char *text, const char *want) { // behind this word, NULL: not in there
    const char *ptr = strcasestr(text, want);

    if (!ptr || (ptr > text && isalpha(ptr[-1])) || isalpha(ptr[strlen(want)])) return NULL;
    return ptr + strlen(want);
}

void dungeon_talk(int cn, int co, int code, char *text) {
    struct dungeon *d;
    const char *ptr;
    int n, type;

    if (code == 4 && (ch[co].flags & CF_GOD)) {
        del_data(co, DRD_RANDOMSHRINE_PPD);
        del_data(co, DRD_DUNGEON_PPD);
        say(cn, "Done.");
        return;
    }
    if (code == 2) {
        say(cn, "Say 'create <level>' to open a dungeon for yourself and those of your group who are here. Nobody else can enter it. The door to its lord is sealed until enough of his servants are slain. The dungeon stays open until he is dead and his rewards are taken, or nobody was in there for %d minutes. Say 'enter' to go back into yours, and 'list' to hear about it.", DUN_EMPTY_TIME / 60);
        return;
    }
    if (code == 3) {
        list(cn, co);
        return;
    }
    if (code || cn == co || !char_see_char(cn, co) || char_dist(cn, co) > 16) return;

    for (; *text && *text != ':'; text++);
    if (slot_at(ch[co].x, ch[co].y) >= 0) return;
    if ((ptr = word(text, "create")) || (ptr = word(text, "open"))) {
        while (*ptr == ' ') ptr++;
        for (n = 0, type = dun_draw_type(RANDOM(1 << 20)); n < dun_types && (ch[co].flags & CF_GOD); n++) // "create 50 mine", to look at one
            if (word(text, dun_type[n].name)) type = n;
        open_dungeon(cn, co, atoi(ptr), type);
    } else if (word(text, "enter")) {
        if ((d = any_of(ch[co].ID)) && d->making.on) say(cn, "One moment, %s, it is being opened.", ch[co].name);
        else if (d) go_in(cn, co, d);
        else say(cn, "You have no open dungeon, %s. Say \260c4help\260c0 to hear how to get one.", ch[co].name);
    }
}

// ---- shrines, the exit and the gate ----

static void use_shrine(struct dungeon *d, struct member *m, int cn, int in, int n) {
    int what = d->l.mark[n].what, per = percent_of(d, m), v, depth = d->depth, level = ch[cn].level;
    struct shrine_ppd *s;

    if (!d->state) {
        log_char(cn, LOG_SYSTEM, 0, "The shrine sleeps. It wakes when the %s is dead.", dun_type[d->l.type].boss_name);
        return;
    }
    if ((m->taken >> n & 1) || (what == DUNM_WELD && gearsmith_shrine_used(in, m->ID))) {
        log_char(cn, LOG_SYSTEM, 0, "You have used this shrine already.");
        return;
    }
    if (!has_part(what, per)) {
        log_char(cn, LOG_SYSTEM, 0, "The shrine is silent. You missed too much of the fighting.");
        return;
    }

    switch (what) {
    case DUNM_MILITARY:
        v = dun_shrine_military(depth, level, d->members) * per / 100;
        v = v / 100 + (RANDOM(100) < v % 100);
        m->taken |= 1u << n;
        if (v) {
            log_char(cn, LOG_SYSTEM, 0, "The army will hear of this: %d military point%s.", v, v == 1 ? "" : "s");
            give_military_pts_no_npc(cn, v, 0);
        } else log_char(cn, LOG_SYSTEM, 0, "The army expects more from somebody of your strength.");
        break;
    case DUNM_ORB:
        v = dun_shrine_orb(depth, level) * per / 100;
        if (!v) {
            m->taken |= 1u << n;
            log_char(cn, LOG_SYSTEM, 0, "This shrine is too weak for somebody of your strength.");
            return;
        }
        if (!gearsmith_orb_add(cn, depth, v)) {
            m->later |= 1u << n;
            log_char(cn, LOG_SYSTEM, 0, "A warm hand searches your backpack for an Orb of Enhancement, and finds none. You have a few minutes to bring one.");
            return;
        }
        m->taken |= 1u << n;
        break;
    case DUNM_WELD:
        gearsmith_shrine(cn, in, GEARSMITH_HERE); // used up when he confirms the weld
        v = 1;
        break;
    default:
        if (!(s = shrines(cn))) return;
        v = s->used[d->old->nr / 32] >> (d->old->nr & 31) & 1;
        m->passed |= 1u << n; // he has tried it
        random_shrine_use(in, cn, s); // may kill him
        if (!v && s->used[d->old->nr / 32] >> (d->old->nr & 31) & 1) m->taken |= 1u << n;
        v = d->old->nr;
        break;
    }
    tel("dungeon", "what=shrine nr=%u id=%d lvl=%d depth=%d size=%d shrine=%d pay=%d amount=%d", d->number, ch[cn].ID, level, depth, d->members, what, per, v);
}

void dungeon_item(int in, int cn) {
    struct dungeon *d;
    struct member *m;
    int slot, n = it[in].drdata[2];

    if (!cn || !(ch[cn].flags & CF_PLAYER)) return;
    slot = slot_at(it[in].x, it[in].y);
    if (slot < 0 || !(d = dungeon + slot)->number) return;
    if (n == NO_MARK) {
        log_char(cn, LOG_SYSTEM, 0, "The door is sealed. It opens when enough of the monsters here are slain.");
        return;
    }
    if (n >= d->l.marks) return;
    m = member_of(d, ch[cn].ID);

    switch (d->l.mark[n].what) {
    case DUNM_EXIT:
        to_lobby(cn);
        return;
    case DUNM_GATE:
        if (!m || !m->credited) return;
        if (teleport_char_driver_extended(cn, WIZARD_X, WIZARD_Y, 3)) log_char(cn, LOG_SYSTEM, 0, "Thy continuity has opened a gate...");
        return;
    }
    if (m && m->cn == cn) use_shrine(d, m, cn, in, n);
}
