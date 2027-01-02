/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Area looting, auto looting and trash (Astonia 4), see looting.h and
 * docs/looting.md. What counts as trash is in lootrule.c.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "container.h"
#include "database.h"
#include "drdata.h"
#include "drvlib.h"
#include "ext.h"
#include "log.h"
#include "talk.h"
#include "tool.h"
#include "lootrule.h"
#include "lootshare.h"
#include "looting.h"
#include "recovery.h"
#include "econ.h"
#include "exchange.h"

#define MAXBODIES 24 // in one window; the reach is 9 x 9 tiles
#define AUTO_TICKS 6 // each player looks around four times a second
#define REQUESTS_PER_TICK 8
#define MAXSHARES 60 // bodies in one EXT_SV_LOOTSHARE

struct loot_ppd {
    int flags; // LOOT_*, LOOT_CHOSEN once the player set them
};

struct loot_state {
    int cn, serial; // whose state this is
    int tick, requests;
    int full; // told that the backpack is full
    int sent; // bodies in the last list
    unsigned int check; // checksum of the last list
};

static struct loot_state state[MAXPLAYER];

static struct loot_state *state_of(int nr) {
    struct loot_state *s = state + nr;
    int cn = player[nr]->cn;

    if (s->cn != cn || s->serial != ch[cn].serial) {
        memset(s, 0, sizeof(*s));
        s->cn = cn;
        s->serial = ch[cn].serial;
    }
    return s;
}

static int loot_flags(int cn) {
    struct loot_ppd *ppd = set_data(cn, DRD_LOOT_PPD, sizeof(struct loot_ppd));

    if (!ppd) return 0;
    return ppd->flags & LOOT_CHOSEN ? ppd->flags & LOOT_ALL : LOOT_START;
}

// The container of a body cn may open, 0: it isn't one or they may not. The
// rule of use_item(). In a party's kill it is his own share.
static int body_open(int cn, int in) {
    if (in < 1 || in >= MAXITEM || !(it[in].flags & IF_USE) || (it[in].flags & (IF_TAKE | IF_DEPOT))) return 0;

    return container_for(cn, in);
}

// May cn have this item from that body? The rules of container().
static int may_have(int cn, int body, int ct, int in) {
    if (in < 1 || in >= MAXITEM) return 0;
    if (it[in].flags & IF_QUEST) {
        if (con[ct].owner && charID(cn) != con[ct].owner && (it[body].flags & IF_PLAYERBODY)) return 0;
        if (con[ct].owner == charID(cn) && con[ct].owner_not_seyan == 1 && (ch[cn].flags & (CF_MAGE | CF_WARRIOR)) == (CF_MAGE | CF_WARRIOR)) return 0;
    }
    return can_carry(cn, in, 1);
}

// Bodies cn may open close to x,y, nearest first; not the one on x,y itself.
static int bodies_near(int cn, int x, int y, int *list, int max) {
    unsigned char blocked[LOOT_SIDE][LOOT_SIDE], reach[LOOT_SIDE][LOOT_SIDE];
    int dx, dy, m, in, ct, step, cnt = 0;

    for (dy = 0; dy < LOOT_SIDE; dy++) {
        for (dx = 0; dx < LOOT_SIDE; dx++) {
            int tx = x + dx - LOOT_REACH, ty = y + dy - LOOT_REACH;

            if (tx < 1 || ty < 1 || tx >= MAXMAP - 1 || ty >= MAXMAP - 1) {
                blocked[dy][dx] = 1;
                continue;
            }
            m = tx + ty * MAXMAP;
            in = map[m].it;
            // people standing about don't matter, walls and closed doors do
            blocked[dy][dx] = (map[m].flags & MF_MOVEBLOCK) || (in > 0 && in < MAXITEM && (it[in].flags & IF_MOVEBLOCK));
        }
    }
    loot_reach(blocked, reach);

    for (step = 2; step <= LOOT_REACH + 1; step++) {
        for (dy = 0; dy < LOOT_SIDE; dy++) {
            for (dx = 0; dx < LOOT_SIDE; dx++) {
                if (reach[dy][dx] != step || cnt >= max) continue;
                in = map[(x + dx - LOOT_REACH) + (y + dy - LOOT_REACH) * MAXMAP].it;
                if ((ct = body_open(cn, in)) && container_count(ct)) list[cnt++] = in;
            }
        }
    }
    return cnt;
}

int loot_next_body(int cn, int x, int y) {
    int list[MAXBODIES], n, cnt, nr = ch[cn].player;

    if (!(ch[cn].flags & CF_PLAYER) || nr < 1 || nr >= MAXPLAYER || !player[nr] || player[nr]->client_version < EXT_PROTOCOL) return 0;
    if (!(loot_flags(cn) & LOOT_AREA) || (map[x + y * MAXMAP].flags & MF_MOVEBLOCK)) return 0;

    cnt = bodies_near(cn, x, y, list, MAXBODIES);
    for (n = 0; n < cnt; n++)
        if (list[n] == ch[cn].con_in) return list[n];

    return cnt ? list[0] : 0;
}

// Where the player opened the window: the tile he faces, see use_item()
static void open_place(int cn, int *x, int *y) {
    if (!dx2offset(ch[cn].dir, x, y, NULL)) *x = *y = 0;
    *x += ch[cn].x;
    *y += ch[cn].y;
}

// The body the player has open, 0: none
static int open_body(int cn) {
    int in = ch[cn].con_in;

    return in && body_open(cn, in) ? in : 0;
}

// All bodies whose things the player may reach for right now, the open one first
static int bodies_open(int cn, int *list) {
    int near[MAXBODIES], in = open_body(cn), n, cnt = 1, m, x, y;

    if (!in) return 0;
    list[0] = in;
    if (loot_flags(cn) & LOOT_AREA) {
        open_place(cn, &x, &y); // still the reach of this tile, also when the window has gone on to another body
        m = bodies_near(cn, x, y, near, MAXBODIES);
        for (n = 0; n < m && cnt < MAXBODIES; n++)
            if (near[n] != in) list[cnt++] = near[n];
    }

    return cnt;
}

static void picked_log(int cn, int in, int body) {
    dlog(cn, in, "took %s from container (item %d/%s/%s)", it[in].name, body, it[body].name, it[body].description);
}

// One item out of a body into the backpack; money into the purse. 0: no room.
static int take(int cn, int body, int in) {
    int n;

    if (it[in].flags & IF_MONEY) {
        picked_log(cn, in, body);
        remove_item_container(in);
        exchange_got(cn, in);
        if (!(it[body].flags & IF_PLAYERBODY)) econ_gold(cn, ECON_LOOT, it[in].value);
        ch[cn].gold += destroy_money_item(in);
        ch[cn].flags |= CF_ITEMS;
        return 1;
    }
    for (n = 30; n < INVENTORYSIZE && ch[cn].item[n]; n++);
    if (n == INVENTORYSIZE) return 0;

    picked_log(cn, in, body);
    remove_item_container(in);
    ch[cn].item[n] = in;
    it[in].carried = cn;
    exchange_got(cn, in);
    if (!(it[body].flags & IF_PLAYERBODY)) econ_item(cn, ECON_LOOT, in, 1);
    ch[cn].flags |= CF_ITEMS;
    return 1;
}

static void name_item(char *buf, int size, int in) {
    int len = strlen(buf);

    if (it[in].flags & IF_MONEY) snprintf(buf + len, size - len, "%s%dG %dS", len ? ", " : "", it[in].value / 100, it[in].value % 100);
    else snprintf(buf + len, size - len, "%s%s", len ? ", " : "", it[in].name);
}

// Ends an item that is trash to cn and lies nowhere any more
static void destroy_trash(int cn, int in) {
    dlog(cn, in, "destroyed %s as trash", it[in].name);
    recovery_store(cn, in, 0);
    destroy_item(in);
}

// Everything cn wants from a body: trash stays where it is, or is destroyed.
// Returns 0 if the backpack was too full for something.
static int take_all(int cn, int body, int *count, int *gone) {
    char names[160] = "", trash[160] = "";
    int n, in, ct, flags = loot_flags(cn), fits = 1;

    if (!(ct = body_open(cn, body))) return 1;
    for (n = 0; n < CONTAINERSIZE; n++) {
        char before[sizeof(names)];

        if (!(in = con[ct].item[n]) || !may_have(cn, body, ct, in)) continue;
        if (!(it[body].flags & IF_PLAYERBODY) && (loot_trash(it + in) & flags)) {
            if (!loot_destroys(it + in, flags)) continue;
            name_item(trash, sizeof(trash), in);
            remove_item_container(in);
            destroy_trash(cn, in);
            (*gone)++;
            continue;
        }
        strcpy(before, names);
        name_item(names, sizeof(names), in);
        if (take(cn, body, in)) (*count)++;
        else {
            strcpy(names, before);
            fits = 0;
        }
    }
    if (names[0]) log_char(cn, LOG_SYSTEM, 0, "\260c1Looted: %s.", names);
    if (trash[0]) log_char(cn, LOG_SYSTEM, 0, "\260c1Destroyed: %s.", trash);

    return fits;
}

static void tell_full(int cn, struct loot_state *s, int fits, int count) {
    if (count && fits) s->full = 0;
    if (!fits && !s->full) {
        log_char(cn, LOG_SYSTEM, 0, "Your backpack is full.");
        s->full = 1;
    }
}

static unsigned char *put16(unsigned char *p, int v) {
    p[0] = v & 255;
    p[1] = (v >> 8) & 255;
    return p + 2;
}

static unsigned char *put_place(unsigned char *p, int in) {
    p = put16(p, it[in].x);
    return put16(p, it[in].y);
}

static void send_flags(int nr) {
    unsigned char buf[3];

    buf[0] = LOOT_SV_FLAGS;
    buf[1] = loot_flags(player[nr]->cn);
    buf[2] = LOOT_ALL;
    ext_send(nr, EXT_SV_LOOT, buf, sizeof(buf));
}

// What the bodies round the open one hold. Only when it changed.
static void send_contents(int nr, struct loot_state *s) {
    static unsigned char buf[2 + MAXBODIES * (5 + CONTAINERSIZE * 5)];
    unsigned char *p = buf, *count;
    int list[MAXBODIES], cnt, i, n, in, ct, cn = player[nr]->cn;
    unsigned int check, sprite;

    cnt = bodies_open(cn, list);
    if (cnt < 2 && !s->sent) return;

    *p++ = LOOT_SV_CONTENTS;
    *p++ = cnt > 1 ? cnt - 1 : 0;
    for (i = 1; i < cnt; i++) {
        p = put_place(p, list[i]);
        ct = container_for(cn, list[i]);
        count = p++;
        *count = 0;
        for (n = 0; n < CONTAINERSIZE; n++) {
            if (!(in = con[ct].item[n])) continue;
            sprite = it[in].sprite;
            *p++ = n;
            p = put16(p, sprite & 65535);
            p = put16(p, sprite >> 16);
            (*count)++;
        }
    }
    check = crc32(0, buf, p - buf);
    if (check == s->check && s->sent == cnt) return;
    s->check = check;
    s->sent = cnt > 1 ? cnt : 0;
    ext_send(nr, EXT_SV_LOOT, buf, p - buf);
}

static void send_places(int nr, int kind, int x, int y, const int *list, int cnt) {
    unsigned char buf[6 + MAXBODIES * 4], *p = buf;
    int i;

    *p++ = kind;
    p = put16(p, x);
    p = put16(p, y);
    *p++ = cnt;
    for (i = 0; i < cnt; i++) p = put_place(p, list[i]);
    ext_send(nr, EXT_SV_LOOT, buf, p - buf);
}

// The body on x,y if its things are within the player's reach now
static int body_at(int cn, int x, int y) {
    int list[MAXBODIES], i, px, py, cnt = bodies_open(cn, list);

    for (i = 0; i < cnt; i++)
        if (it[list[i]].x == x && it[list[i]].y == y) return list[i];

    // clients name the body in the window by the place that was clicked
    open_place(cn, &px, &py);
    return cnt && x == px && y == py ? list[0] : 0;
}

static void take_one(int cn, struct loot_state *s, int body, int slot, int to_hand) {
    int ct, in;

    if (slot < 0 || slot >= CONTAINERSIZE || !body || !(ct = body_open(cn, body))) return;
    if (!(in = con[ct].item[slot]) || !may_have(cn, body, ct, in)) return;

    if (!to_hand) tell_full(cn, s, take(cn, body, in), 1);
    else if (!ch[cn].citem) {
        picked_log(cn, in, body);
        remove_item_container(in);
        ch[cn].citem = in;
        it[in].carried = cn;
        exchange_got(cn, in);
        ch[cn].flags |= CF_ITEMS;
    }
}

void loot_receive(int nr, const unsigned char *data, int len) {
    int list[MAXBODIES], i, x, y, cn, cnt, body, count = 0, gone = 0, fits = 1;
    struct loot_state *s;
    struct loot_ppd *ppd;

    if (len < 1 || nr < 1 || nr >= MAXPLAYER || !player[nr]) return;
    cn = player[nr]->cn;
    if (cn < 1 || cn >= MAXCHARS || !(ch[cn].flags & CF_PLAYER) || (ch[cn].flags & CF_DEAD)) return;

    s = state_of(nr);
    if (s->tick != ticker) {
        s->tick = ticker;
        s->requests = 0;
    }
    if (++s->requests > REQUESTS_PER_TICK) return;

    x = len > 2 ? data[1] + data[2] * 256 : 0;
    y = len > 4 ? data[3] + data[4] * 256 : 0;

    switch (data[0]) {
    case LOOT_CL_FLAGS: // [flags], without them only the question
        if (len > 1 && (ppd = set_data(cn, DRD_LOOT_PPD, sizeof(struct loot_ppd)))) ppd->flags = (data[1] & LOOT_ALL) | LOOT_CHOSEN;
        send_flags(nr);
        break;
    case LOOT_CL_NEAR: // [x][y]
        if (len < 5 || !(loot_flags(cn) & LOOT_AREA) || abs(x - ch[cn].x) > DIST(nr) || abs(y - ch[cn].y) > DIST(nr)) return;
        if (x < 1 || y < 1 || x >= MAXMAP - 1 || y >= MAXMAP - 1 || !body_open(cn, body = map[x + y * MAXMAP].it) || container_spent(cn, body)) return;
        cnt = bodies_near(cn, x, y, list, MAXBODIES);
        send_places(nr, LOOT_SV_NEAR, x, y, list, cnt);
        break;
    case LOOT_CL_TAKE: // [x][y][slot][0 backpack, 1 hand]
        if (len > 6) take_one(cn, s, body_at(cn, x, y), data[5], data[6]);
        break;
    case LOOT_CL_TAKEALL:
        cnt = bodies_open(cn, list);
        s->full = 0; // they asked, so say it again
        for (i = 0; i < cnt; i++) fits &= take_all(cn, list[i], &count, &gone);
        tell_full(cn, s, fits, count);
        break;
    case LOOT_CL_LOOK: // [x][y][slot][number for the answer u16]
        if (len < 8 || data[5] >= CONTAINERSIZE || !(body = body_at(cn, x, y))) return;
        i = con[container_for(cn, body)].item[data[5]];
        if (i) look_item(cn, it + i, 3000 + (data[6] + data[7] * 256) % 1000);
        break;
    default:
        break;
    }
}

static void auto_loot(int nr, struct loot_state *s) {
    int list[MAXBODIES + 1], i, cnt = 0, count, gone, fits, cn = player[nr]->cn, x = ch[cn].x, y = ch[cn].y;

    cnt = bodies_near(cn, x, y, list, MAXBODIES);
    // one body at a time: the first that has something for us
    for (i = 0; i < cnt; i++) {
        if ((it[list[i]].flags & IF_PLAYERBODY) && con[container_for(cn, list[i])].owner != charID(cn)) continue; // robbing somebody takes a click
        count = gone = 0;
        fits = take_all(cn, list[i], &count, &gone);
        tell_full(cn, s, fits, count);
        if (count || gone) {
            send_places(nr, LOOT_SV_LOOTED, x, y, list + i, 1);
            return;
        }
    }
}

// EXT_SV_LOOTSHARE: the bodies around the player in which he has or had a
// share of a party's kill. All of them, whenever something changed.
static void send_shares(int nr) {
    struct lootshare_view v[MAXSHARES];
    unsigned char buf[2 + MAXSHARES * 5], *p = buf;
    int i, cnt, cn = player[nr]->cn;
    unsigned int check;

    cnt = lootshare_near(cn, DIST(nr), loot_flags(cn) & LOOT_TRASH, v, MAXSHARES);
    if (!cnt && !player[nr]->shares_sent) return;

    *p++ = 0;
    *p++ = cnt;
    for (i = 0; i < cnt; i++) {
        p = put_place(p, v[i].in);
        *p++ = v[i].state;
    }
    check = cnt ? crc32(0, buf, p - buf) | 1 : 0;
    if (check == player[nr]->shares_sent) return;
    player[nr]->shares_sent = check;
    ext_send(nr, EXT_SV_LOOTSHARE, buf, p - buf);
}

void loot_tick(int nr) {
    struct loot_state *s;
    int cn;

    if (nr < 1 || nr >= MAXPLAYER || !player[nr] || player[nr]->client_version < EXT_PROTOCOL) return;
    cn = player[nr]->cn;
    if (cn < 1 || cn >= MAXCHARS || !(ch[cn].flags & CF_PLAYER) || (ch[cn].flags & CF_DEAD)) return;

    s = state_of(nr);
    if ((ticker + nr) % AUTO_TICKS == 0 && (loot_flags(cn) & LOOT_AUTO)) auto_loot(nr, s);
    if ((ticker + nr) % AUTO_TICKS == 0) send_shares(nr);
    if (ch[cn].con_in || s->sent) send_contents(nr, s);
}

void loot_picked(int cn, int in, int ct) {
    int n, body = con[ct].in;

    if (!(ch[cn].flags & CF_PLAYER) || body < 1 || body >= MAXITEM || (it[body].flags & IF_PLAYERBODY)) return;
    if (!loot_destroys(it + in, loot_flags(cn))) return;

    log_char(cn, LOG_SYSTEM, 0, "\260c1Destroyed: %s.", it[in].name);
    for (n = 30; n < INVENTORYSIZE; n++)
        if (ch[cn].item[n] == in) ch[cn].item[n] = 0;
    destroy_trash(cn, in);
    ch[cn].flags |= CF_ITEMS;
}
