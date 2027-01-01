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
#include "tool.h"
#include "econ.h"
#include "gearcap.h"
#include "gearsmith.h"
#include "demonkind.h"
#include "lootshare.h"
#include "military.h"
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
#define WAKE_TILES 14 // monsters are made when somebody is so near and can see one of their group
#define WAKE_CLOSE 6 // or so near, behind a wall or not
#define SLEEP_TILES 16 // and put away when nobody has been nearer for SLEEP_TIME, if they are unhurt
#define SLEEP_TIME (TICKS * 20)
#define ASK_TIME (TICKS * 15) // a shrine that would pay less than everything wants to be touched twice
#define GEAR_RUNS 6 // the boss leaves an item of any slot once in so many runs, and always the first time
#define RARE_TIME 240 // seconds longer, when a rare shrine is still unused
#define WELD_NR 90 // in struct shrine_ppd: free in 3.5, used again by every shrine of welding

struct member {
    int ID;
    char name[40];
    int cn; // while he is inside, else 0
    unsigned int serial;
    int ever, left; // was inside at all; ticker when he left
    int x, y; // where he looked around last
    int slain; // monsters that died while he was inside
    int first; // the reward for the first time is his: what of it the boss pays as exp
    int first_paid; // percent of it
    int is_first, credited; // the boss is dead and he has seen it
    unsigned int taken, passed; // marks, a bit each: used; not for him, don't wait
    int ask, asked; // the mark he was asked about, and when
    int sent_tick;
    unsigned long long sent[DUN_SIZE]; // tiles his client knows
    unsigned char marks[400], state[16];
    int marks_len, state_len;
};

struct dungeon {
    unsigned int number; // 0: free
    int slot, depth, level; // level: of who opened it
    struct dun_layout l;
    int state; // 0 open, 1 the boss is dead, 2 closing
    int opened, died; // ticker
    int members;
    struct member m[PARTY_MAX];
    unsigned long long known[DUN_SIZE]; // explored
    int revealed; // the shrine of experience was found
    unsigned short dead[DUN_PACKS]; // a bit for each monster
    int cn[DUN_PACKS][DUN_PACK_SIZE], serial[DUN_PACKS][DUN_PACK_SIZE];
    int near[DUN_PACKS]; // ticker when a player was last near them
    int boss, boss_serial;
    int slain;
    int item[DUN_MARKS];
    const struct dun_old *old;
    struct dun_clock clock;
    int rare_since, closes, warned;
};

static struct dungeon dungeon[DUN_SLOTS];
static unsigned int numbers; // the last one given
static int ready;

static int edge_x(int slot) { return DUN_EDGE + slot % DUN_COLS * DUN_SIZE; }
static int edge_y(int slot) { return DUN_EDGE + slot / DUN_COLS * DUN_SIZE; }

static int slot_at(int x, int y) { // -1: no place for dungeons
    x -= DUN_EDGE;
    y -= DUN_EDGE;
    if (x < 0 || y < 0 || x >= DUN_COLS * DUN_SIZE || y >= DUN_COLS * DUN_SIZE) return -1;
    return x / DUN_SIZE + y / DUN_SIZE * DUN_COLS;
}

static int total(const struct dungeon *d) { return d->l.monsters + 1; }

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
    case DUNM_EXP:
        return "Shrine of Experience";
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

static int is_shrine(int what) { return what >= DUNM_EXP && what <= DUNM_OLD; }

static int waits_for(const struct dungeon *d, const struct member *m, int rare) { // shrines he has not used yet
    int n, cnt = 0;

    for (n = 0; n < d->l.marks; n++) {
        if (!is_shrine(d->l.mark[n].what) || ((m->taken | m->passed) >> n & 1)) continue;
        if ((d->l.mark[n].what >= DUNM_WELD) == rare) cnt++;
    }
    return cnt;
}

static int percent_of(const struct dungeon *d, const struct member *m) { return dun_percent(m->slain, total(d)); }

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

        if (what == DUNM_GATE && !d->state) continue;
        if (!seen && !(d->revealed && is_shrine(what))) continue;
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
    len = dun_msg_state(b, d->state, d->slain, total(d), percent_of(d, m), n, waits_for(d, m, 0) + waits_for(d, m, 1));
    // the seconds are the client's to count, and sent every ten of them only
    if (again || memcmp(b, m->state, 7) || b[9] != m->state[9] || (n < 0) != (m->state[7] == 255 && m->state[8] == 255) || (n >= 0 && abs(n - (m->state[7] | m->state[8] << 8)) >= 10)) {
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
    map[m].fsprite = sprite + ((x & 3) + (y & 3)) % sprites;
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
    } else if (what == DUNM_WELD) it[in].drdata[0] = WELD_NR;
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
    } look[] = {{0, 0}, {59391, 60}, {59396, 40}, {59394, 40}, {59402, 80}, {0, 40}, {0, 0}, {0, 0}};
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
    for (n = 0; n < d->l.decos; n++) {
        x = x0 + d->l.deco[n].x;
        y = y0 + d->l.deco[n].y;
        if (d->l.deco[n].what != DUND_CANDLE) {
            map[x + y * MAXMAP].fsprite = d->l.deco[n].what == DUND_SKULL1 ? 15279 : 15280;
            continue;
        }
        if ((in = create_item("mr_candle1")) && !set_item_map(in, x, y)) destroy_item(in);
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

static int wakes(int cn, int x, int y) { // a monster at this place of the map
    int dist = max(abs(ch[cn].x - x), abs(ch[cn].y - y));

    return dist <= WAKE_CLOSE || (dist <= WAKE_TILES && los_can_see(cn, ch[cn].x, ch[cn].y, x, y, DISTMAX));
}

static void wake(struct dungeon *d, int who) { // he has moved
    int n, k, cn, x0 = edge_x(d->slot), y0 = edge_y(d->slot), x = ch[who].x - x0, y = ch[who].y - y0;

    for (n = 0; n < d->l.packs; n++) {
        struct dun_pack *p = d->l.pack + n;
        int near = 0;

        for (k = 0; k < p->cnt && !near; k++) near = d->near[n] ? max(abs(p->m[k].x - x), abs(p->m[k].y - y)) <= SLEEP_TILES : wakes(who, x0 + p->m[k].x, y0 + p->m[k].y);
        if (!near) continue;
        if (d->near[n]) {
            d->near[n] = ticker;
            continue;
        }
        d->near[n] = ticker;
        for (k = 0; k < p->cnt; k++) {
            if (d->dead[n] >> k & 1) continue;
            if (!(cn = dungeon_mob_create(d->l.type, p->m[k].kind, d->depth, d->members, x0 + p->m[k].x, y0 + p->m[k].y))) {
                elog("dungeon %u: no monster %d of group %d", d->number, k, n);
                d->near[n] = 0; // again with the next step
                continue;
            }
            note(cn, d, n, k);
            d->cn[n][k] = cn;
            d->serial[n][k] = ch[cn].serial;
        }
    }
    if (!d->state && !lives(d->boss, d->boss_serial) && wakes(who, x0 + d->l.mark[1].x, y0 + d->l.mark[1].y)) {
        if ((cn = dungeon_mob_create(d->l.type, DUNK_BOSS, d->depth, d->members, x0 + d->l.mark[1].x, y0 + d->l.mark[1].y))) {
            note(cn, d, 0, 0);
            d->boss = cn;
            d->boss_serial = ch[cn].serial;
        }
    }
}

// Nobody near for a while: those who are unhurt and at home go back into the layout.
static void sleep_again(struct dungeon *d) {
    int n, k, cn;

    for (n = 0; n < d->l.packs; n++) {
        if (!d->near[n] || ticker - d->near[n] < SLEEP_TIME) continue;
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

// A monster that got lost (a god removed it, or it was never made) must not keep the pay below 100 percent.
static void count_lost(struct dungeon *d) {
    int n, k;

    for (n = 0; n < d->l.packs; n++) {
        if (!d->near[n]) continue;
        for (k = 0; k < d->l.pack[n].cnt; k++)
            if (!(d->dead[n] >> k & 1) && d->cn[n][k] && !ch[d->cn[n][k]].flags) d->near[n] = d->cn[n][k] = 0; // made again when somebody is near
    }
}

// ---- pay ----

static void give_thing(int cn, int in) {
    if (!in) return;
    log_char(cn, LOG_SYSTEM, 0, "\260c3You take %s from his remains.", it[in].name);
    dlog(cn, in, "from the boss of a random dungeon");
    econ_item(cn, ECON_QUEST, in, 1);
    if (give_char_item(cn, in)) return;
    log_char(cn, LOG_SYSTEM, 0, "You can't carry it, so it lies at your feet.");
    if (!drop_item(in, ch[cn].x, ch[cn].y) && !drop_item_extended(in, ch[cn].x, ch[cn].y, 4)) destroy_item(in);
}

// The part of the first time's exp that is earned by now: it grows while he slays what he left behind.
static void pay_first(struct dungeon *d, struct member *m) {
    int per = percent_of(d, m), exp;

    if (!m->credited || !m->first || per <= m->first_paid) return;
    exp = (long long)m->first * per / 100 - (long long)m->first * m->first_paid / 100;
    m->first_paid = per;
    give_exp_bonus(m->cn, exp);
    if (per == 100) m->first = 0;
}

// The boss is dead and this member is here.
static void credit(struct dungeon *d, struct member *m) {
    int cn = m->cn, per = percent_of(d, m), depth = d->depth, tier = demonkind_tier(depth), next, points = 0, orb = 0, gear = 0;
    struct dungeon_ppd *p = paid(cn);
    struct shrine_ppd *s = shrines(cn);

    if (m->credited || !p || !s) return;
    m->credited = 1;
    p->runs++;

    log_char(cn, LOG_SYSTEM, 0, "\260c3%s is dead!", dun_type[d->l.type].boss_name);
    next = dun_unlock(depth, s->continuity);
    if (next > dun_next_level(s->continuity)) {
        s->continuity = next;
        p->seen = next; // or dun_sync() would think that 3.5's shrines did it
        if (next <= DUN_HIGHEST) log_char(cn, LOG_SYSTEM, 0, "\260c3You may open dungeons of level %d now.", next);
        sendquestlog(cn, ch[cn].player);
    }
    if ((m->is_first = !dun_is_paid(p, depth))) {
        dun_set_paid(p, depth);
        m->first = dun_first_exp(depth, ch[cn].level);
        points = max(1, dun_first_military(depth, ch[cn].level) * per / 100);
        log_char(cn, LOG_SYSTEM, 0, "\260c3Your first time at level %d: %d experience and %d military points%s", depth, (int)((long long)m->first * per / 100), points, per < 100 ? ", and more for every monster you slay yet." : ".");
        give_military_pts_no_npc(cn, points, 0);
    }
    dlog(cn, 0, "boss of a level %d dungeon, %d percent slain, first=%d", depth, per, m->is_first);
    pay_first(d, m);
    if (m->is_first || rare_roll(cn, RARE_ANYSLOT + tier - 1, per, GEAR_RUNS * 100)) give_thing(cn, gear = demonkind_anyslot(depth));
    if (rare_roll(cn, RARE_SKILLORB, per * dun_worth(depth, ch[cn].level) / 100, DUN_ORB_RUNS * 100) && (orb = skillorb_create(skillorb_stats[RANDOM(skillorb_cnt)]))) {
        tel("skillorb", "what=found id=%d lvl=%d lord=%d skill=%d", ch[cn].ID, ch[cn].level, depth, it[orb].drdata[0]);
        give_thing(cn, orb);
    }
    tel("dungeon", "what=boss nr=%u id=%d lvl=%d depth=%d size=%d secs=%d slain=%d of=%d pay=%d first=%d exp=%d pts=%d gear=%d orb=%d", d->number, ch[cn].ID, ch[cn].level, depth, d->members,
        (ticker - d->opened) / TICKS, d->slain, total(d), per, m->is_first, m->is_first ? (int)((long long)dun_first_exp(depth, ch[cn].level) * per / 100) : 0, points, gear ? 1 : 0, orb ? 1 : 0);
}

void dungeon_slain(int cn, struct dungeon_mob_data *dat) {
    struct dungeon *d = dungeon_of(dat);
    int n;

    if (!d) return;
    if (dat->kind != DUNK_BOSS) {
        if (d->dead[dat->pack] >> dat->nr & 1) return;
        d->dead[dat->pack] |= 1 << dat->nr;
    } else if (d->state) return;
    d->slain++;
    for (n = 0; n < d->members; n++)
        if (d->m[n].cn) d->m[n].slain++;

    if (dat->kind == DUNK_BOSS) {
        d->state = 1;
        d->died = ticker;
        d->boss = 0;
        for (n = 0; n < d->l.marks; n++) // the gate to the Wizard of Yendor
            if (d->l.mark[n].what == DUNM_GATE && !map[edge_x(d->slot) + d->l.mark[n].x + (edge_y(d->slot) + d->l.mark[n].y) * MAXMAP].ch) put_item(d, n, "dungeon_gate", 0);
    }
    for (n = 0; n < d->members; n++) {
        if (!d->m[n].cn) continue;
        if (d->state) credit(d, d->m + n);
        pay_first(d, d->m + n);
    }
}

// ---- who is inside ----

static void look_around(struct dungeon *d, struct member *m) {
    int cn = m->cn, x, y, x0 = edge_x(d->slot), y0 = edge_y(d->slot), px = ch[cn].x - x0, py = ch[cn].y - y0, n;

    m->x = ch[cn].x;
    m->y = ch[cn].y;
    wake(d, cn);
    for (y = max(0, py - SEE_TILES); y <= min(DUN_SIZE - 1, py + SEE_TILES); y++) {
        for (x = max(0, px - SEE_TILES); x <= min(DUN_SIZE - 1, px + SEE_TILES); x++) {
            if (known(d, x, y) || !los_can_see(cn, ch[cn].x, ch[cn].y, x0 + x, y0 + y, DISTMAX)) continue;
            d->known[y] |= 1ull << x;
        }
    }
    if (d->revealed) return;
    for (n = 0; n < d->l.marks && d->l.mark[n].what != DUNM_EXP; n++);
    if (n == d->l.marks || !known(d, d->l.mark[n].x, d->l.mark[n].y)) return;
    d->revealed = 1;
    tell_all(d, "You have found the shrine of experience. It shows you where the other shrines are.");
}

static void enter(struct dungeon *d, struct member *m, int cn) {
    unsigned char b[64];
    struct dungeon_ppd *p = paid(cn);
    struct shrine_ppd *s;

    if (!m->ever && (s = shrines(cn))) s->used[WELD_NR / 32] &= ~(1u << (WELD_NR & 31)); // this dungeon's may be used, whatever he did in others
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

void dungeon_player(int cn, int first) {
    struct dungeon *d = NULL, *here = NULL;
    struct member *m;
    int slot;

    if (!ready || cn < 1 || cn >= MAXCHARS || !(ch[cn].flags & CF_PLAYER) || (ch[cn].flags & CF_DEAD) || ch[cn].action == AC_DIE) return;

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
    if (m->x != ch[cn].x || m->y != ch[cn].y) look_around(here, m);
    if (ticker - m->sent_tick < TICKS) return;
    m->sent_tick = ticker;
    send_tiles(here, m);
    send_rest(here, m, 0);
}

// ---- closing ----

static void close_dungeon(struct dungeon *d, const char *why) {
    int n, x, y, cn, x0 = edge_x(d->slot), y0 = edge_y(d->slot);

    tel("dungeon", "what=closed nr=%u why=%s depth=%d size=%d secs=%d slain=%d of=%d done=%d", d->number, why, d->depth, d->members, (ticker - d->opened) / TICKS, d->slain, total(d), d->state);
    for (y = 0; y < DUN_SIZE; y++) { // gods and those who lost their connection too
        for (x = 0; x < DUN_SIZE; x++) {
            if (!(cn = map[x0 + x + (y0 + y) * MAXMAP].ch) || !(ch[cn].flags & CF_PLAYER)) continue;
            for (n = 0; n < d->members; n++)
                if (d->m[n].cn == cn) leave(d->m + n, 1);
            log_char(cn, LOG_SYSTEM, 0, "\260c3The dungeon collapses behind you.");
            if (!to_lobby(cn)) exit_char(cn);
        }
    }
    d->number = 0;
    gearcap_dungeon(d->slot, 0);
    clear_slot(d->slot);
}

static void watch(struct dungeon *d) {
    static const int warn[] = {60, 30, 10};
    struct dun_clock *c = &d->clock;
    int n, in = 0, wait = 0, rare = 0, left;

    for (n = 0; n < d->members; n++) {
        struct member *m = d->m + n;

        if (m->cn && (!ch[m->cn].flags || ch[m->cn].serial != m->serial || slot_at(ch[m->cn].x, ch[m->cn].y) != d->slot)) leave(m, 0); // logged out or died, without a last tick of his own
        if (m->cn) {
            struct shrine_ppd *s = shrines(m->cn);
            int k;

            in++;
            for (k = 0; s && k < d->l.marks; k++) // the two that are used up elsewhere: /weld, and in random.c
                if (d->l.mark[k].what == DUNM_WELD && s->used[WELD_NR / 32] >> (WELD_NR & 31) & 1) m->taken |= 1u << k;
            wait += waits_for(d, m, 0);
            rare += waits_for(d, m, 1);
        } else if (m->ever && (!m->credited || waits_for(d, m, 0)) && ticker - m->left < DUN_WAIT_TIME * TICKS) wait++;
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
    if (ticker >= d->closes) close_dungeon(d, c->done_since && c->done_since + DUN_DONE_TIME * TICKS <= ticker ? "done" : "empty");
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
        if (!dungeon[n].number) continue;
        sleep_again(dungeon + n);
        count_lost(dungeon + n);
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
    m->ask = -1;
}

static void open_dungeon(int cn, int co, int depth) {
    struct shrine_ppd *s = shrines(co);
    struct dungeon *d, *other;
    int IDs[PARTY_MAX], cnt = party_members(co, IDs), n, k, who, extra = 0, start;
    unsigned int seed;

    if (!s) return;
    if (!depth) depth = min(DUN_HIGHEST, dun_next_level(s->continuity));
    if (depth < DUN_LOWEST || depth > DUN_HIGHEST) {
        say(cn, "Sorry, %s, there are dungeons of level %d to %d only.", ch[co].name, DUN_LOWEST, DUN_HIGHEST);
        return;
    }
    if (!dun_may_open(depth, s->continuity)) {
        say(cn, "Sorry, %s, you may open dungeons up to level %d. Slay the lord of that one first.", ch[co].name, min(DUN_HIGHEST, dun_next_level(s->continuity)));
        return;
    }
    if ((other = open_of(ch[co].ID))) {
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

    start = ticker;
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

    if (depth >= DUN_WELD_DEPTH && !RANDOM(DUN_WELD_RUNS) && RANDOM(100) < dun_worth(depth, ch[co].level)) extra |= DUNX_WELD;
    if (!RANDOM(DUN_OLD_RUNS) && (d->old = dun_old_pick(depth, s->used, RANDOM(10000)))) extra |= DUNX_OLD;
    if (depth == DUN_HIGHEST) extra |= DUNX_GATE;
    seed = RANDOM(0x40000000) + 1;
    if (!dun_generate(&d->l, RANDOM(dun_types), seed, d->members, extra, NULL)) {
        elog("no good dungeon from seed %u, size %d, extra %d", seed, d->members, extra);
        say(cn, "The magic fails me, %s. Please try again.", ch[co].name);
        return;
    }
    if (!++numbers) numbers++;
    d->number = numbers;
    build(d);
    gearcap_dungeon(d->slot, depth);

    say(cn, "A %s of level %d is open for you, %s.", dun_type[d->l.type].name, depth, ch[co].name);
    for (n = 0; n < d->members; n++) {
        if (d->m[n].ID == ch[co].ID) continue;
        for (who = getfirst_char(); who; who = getnext_char(who))
            if ((ch[who].flags & CF_PLAYER) && ch[who].ID == d->m[n].ID) log_char(who, LOG_SYSTEM, 0, "\260c3%s has opened a %s of level %d for your group. Say \"enter\" to the Apprentice to go in.", ch[co].name, dun_type[d->l.type].name, depth);
    }
    tel("dungeon", "what=open nr=%u id=%d lvl=%d depth=%d size=%d seed=%u tries=%d monsters=%d rare=%d", d->number, ch[co].ID, ch[co].level, depth, d->members, d->l.seed, d->l.tries, total(d), extra);
    dlog(co, 0, "opened a level %d dungeon (%d players, seed %u, tick %d)", depth, d->members, d->l.seed, start);
    go_in(cn, co, d);
}

static void list(int cn, int co) {
    struct shrine_ppd *s = shrines(co);
    struct dungeon *d = any_of(ch[co].ID);
    int n, used = 0;

    for (n = 0; n < DUN_SLOTS; n++) used += dungeon[n].number != 0;
    say(cn, "%d of %d dungeons are in use. You may open levels %d to %d, %s.", used, DUN_SLOTS, DUN_LOWEST, min(DUN_HIGHEST, dun_next_level(s ? s->continuity : 0)), ch[co].name);
    if (d) say(cn, "Your dungeon is of level %d: %d of %d monsters slain%s. Say \260c4enter\260c0 to go there.", d->depth, d->slain, total(d), d->state ? ", its lord is dead" : "");
}

static const char *word(const char *text, const char *want) { // behind this word, NULL: not in there
    const char *ptr = strcasestr(text, want);

    if (!ptr || (ptr > text && isalpha(ptr[-1])) || isalpha(ptr[strlen(want)])) return NULL;
    return ptr + strlen(want);
}

void dungeon_talk(int cn, int co, int code, char *text) {
    struct dungeon *d;
    const char *ptr;

    if (code == 4 && (ch[co].flags & CF_GOD)) {
        del_data(co, DRD_RANDOMSHRINE_PPD);
        del_data(co, DRD_DUNGEON_PPD);
        say(cn, "Done.");
        return;
    }
    if (code == 2) {
        say(cn, "Say 'create <level>' to open a dungeon for yourself and those of your group who are here. Nobody else can enter it. It stays open until its lord is dead and all rewards are taken, or nobody was in there for %d minutes. Say 'enter' to go back into yours, and 'list' to hear about it.", DUN_EMPTY_TIME / 60);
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
        open_dungeon(cn, co, atoi(ptr));
    } else if (word(text, "enter")) {
        if ((d = any_of(ch[co].ID))) go_in(cn, co, d);
        else say(cn, "You have no open dungeon, %s. Say \260c4help\260c0 to hear how to get one.", ch[co].name);
    }
}

// ---- shrines, the exit and the gate ----

static int needs_all(int cn, const struct dungeon *d, int per) { // the rare ones: not for running past
    if (per >= 100) return 0;
    log_char(cn, LOG_SYSTEM, 0, "The shrine is silent. %d percent of the monsters must have fallen to you first.", DUN_FULL_PAY);
    return 1;
}

static void use_shrine(struct dungeon *d, struct member *m, int cn, int in, int n) {
    int what = d->l.mark[n].what, per = percent_of(d, m), v, depth = d->depth, level = ch[cn].level;
    struct shrine_ppd *s;

    if (m->taken >> n & 1) {
        log_char(cn, LOG_SYSTEM, 0, "You have used this shrine already.");
        return;
    }
    if (what <= DUNM_ORB && per < 100) {
        if (!per) {
            log_char(cn, LOG_SYSTEM, 0, "The shrine is silent. Slay the monsters of this dungeon first.");
            return;
        }
        if (m->ask != n || ticker - m->asked > ASK_TIME) {
            m->ask = n;
            m->asked = ticker;
            log_char(cn, LOG_SYSTEM, 0, "\260c3This shrine would give you %d percent of its power now, and all of it when %d percent of the monsters are slain. It works once. Touch it again to take what it has.", per, DUN_FULL_PAY);
            return;
        }
    }

    switch (what) {
    case DUNM_EXP:
        v = max(1, (long long)dun_shrine_exp(depth, level, total(d)) * per / 100);
        m->taken |= 1u << n;
        log_char(cn, LOG_SYSTEM, 0, "The shrine shows you every fight of this dungeon once more. You learn from them: %d experience.", v);
        give_exp_bonus(cn, v);
        break;
    case DUNM_MILITARY:
        v = dun_military(depth, level) * per / 100;
        v = v / 100 + (RANDOM(100) < v % 100);
        m->taken |= 1u << n;
        if (v) {
            log_char(cn, LOG_SYSTEM, 0, "The army will hear of this: %d military point%s.", v, v == 1 ? "" : "s");
            give_military_pts_no_npc(cn, v, 0);
        } else log_char(cn, LOG_SYSTEM, 0, "The army expects more from somebody of your strength.");
        break;
    case DUNM_ORB:
        v = dun_orb_strength(depth, level) * per / 100;
        if (!v) {
            m->taken |= 1u << n;
            log_char(cn, LOG_SYSTEM, 0, "This shrine is too weak for somebody of your strength.");
            return;
        }
        if (!gearsmith_orb_add(cn, depth, v)) {
            m->passed |= 1u << n;
            log_char(cn, LOG_SYSTEM, 0, "A warm hand searches your backpack for an Orb of Enhancement, and leaves disappointed.");
            return;
        }
        m->taken |= 1u << n;
        break;
    case DUNM_WELD:
        if (needs_all(cn, d, per)) return;
        gearsmith_shrine(cn, in, WELD_NR); // used up when he confirms the weld, watch() sees it
        v = 1;
        break;
    default:
        if (needs_all(cn, d, per) || !(s = shrines(cn))) return;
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
    if (slot < 0 || !(d = dungeon + slot)->number || n >= d->l.marks) return;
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
