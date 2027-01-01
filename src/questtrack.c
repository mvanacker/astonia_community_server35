/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The quest log's messages, see questtrack.h.
 *
 * Nothing about a quest is stored here: once a second the step of every open quest
 * is worked out again and sent if it isn't what the client has.
 */

#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "drdata.h"
#include "drvlib.h"
#include "tool.h"
#include "area.h"
#include "date.h"
#include "ext.h"
#include "item_id.h"
#include "party.h"
#include "questlog.h"
#include "transport.h"
#include "queststep.h"
#include "questway.h"
#include "questtrack.h"

#define POINTS 40 // corners of the way in one answer, the rest comes with a later one
#define WAYS_PER_TICK 2 // floods of the map in one tick, the others wait for the next

struct quest_track_ppd {
    int guide; // the dotted line is on
    unsigned char hidden[(QTRACK_QUESTS + 7) / 8]; // from the log, a bit for each quest
};

struct track {
    int on;
    unsigned int ID; // whom it is for
    int started;
    unsigned int sent[QTRACK_QUESTS]; // checksum of the last QS_QUEST, 0: none
    unsigned int party[QTRACK_QUESTS];
    int want_way; // 1 + the quest, or 256 for the nearest
    int next_way;
};

static struct track track[MAXPLAYER];

struct wire {
    unsigned char buf[2048];
    int len;
};

static void put(struct wire *w, unsigned int val, int bytes) {
    while (bytes-- && w->len < (int)sizeof(w->buf)) {
        w->buf[w->len++] = val & 255;
        val >>= 8;
    }
}

static void put_text(struct wire *w, const char *text) {
    int n, len = text ? min((int)strlen(text), 255) : 0;

    put(w, len, 1);
    for (n = 0; n < len; n++) put(w, (unsigned char)text[n], 1);
}

static unsigned int checksum(const struct wire *w) { // FNV-1a, never 0
    unsigned int sum = 2166136261u;
    int n;

    for (n = 0; n < w->len; n++) sum = (sum ^ w->buf[n]) * 16777619u;
    return sum ? sum : 1;
}

static int is_hidden(const struct quest_track_ppd *ppd, int qnr) {
    return (ppd->hidden[qnr / 8] >> (qnr % 8)) & 1;
}

static void hide(struct quest_track_ppd *ppd, int qnr, int on) {
    if (on) ppd->hidden[qnr / 8] |= 1 << (qnr % 8);
    else ppd->hidden[qnr / 8] &= ~(1 << (qnr % 8));
}

static struct quest_track_ppd *get_ppd(int cn) {
    return set_data(cn, DRD_QUESTTRACK_PPD, sizeof(struct quest_track_ppd));
}

static void send_quest(int nr, int cn, struct quest_track_ppd *ppd, const struct qobjective *o) {
    struct track *t = track + nr;
    struct wire w = {.len = 0};
    int n, minlevel, maxlevel, flags = 0;
    unsigned int sum;

    if (o->ready) flags |= QSF_READY;
    if (is_hidden(ppd, o->qnr)) flags |= QSF_HIDDEN;
    if (!o->need && o->have) flags |= QSF_MORE;
    questlog_levels(o->qnr, &minlevel, &maxlevel);

    put(&w, QS_QUEST, 1);
    put(&w, o->qnr, 1);
    put(&w, flags, 1);
    put(&w, min(o->have, 65535), 2);
    put(&w, o->need, 2);
    put(&w, minlevel, 1);
    put(&w, maxlevel, 1);
    put(&w, min(questlog_count(cn, o->qnr), 255), 1);
    put(&w, questlog_exp(cn, o->qnr), 4);
    put_text(&w, questlog_name(o->qnr));
    put_text(&w, questlog_giver(o->qnr));
    put_text(&w, o->text);
    put(&w, o->places, 1);
    for (n = 0; n < o->places; n++) {
        const struct qplace *p = o->place + n;

        put(&w, p->area, 1);
        put(&w, (p->flags & QP_ENTRY ? QPF_ENTRY : 0) | (p->radius ? QPF_AREA : 0), 1);
        put(&w, p->x, 2);
        put(&w, p->y, 2);
        put(&w, p->radius, 1);
        put_text(&w, get_section_name_in(p->area, p->x, p->y));
    }

    sum = checksum(&w);
    if (sum == t->sent[o->qnr]) return;
    t->sent[o->qnr] = sum;

    if (!t->started) w.buf[2] |= QSF_KNOWN;
    ext_send(nr, EXT_SV_QUESTS, w.buf, w.len);
}

// Members in this area only: what the others have done is known to their own server.
static void send_party(int nr, int cn, int qnr) {
    struct track *t = track + nr;
    struct wire w = {.len = 0};
    struct qobjective o;
    int n, co, party = party_id(cn), cnt = 0;
    unsigned int sum;

    put(&w, QS_PARTY, 1);
    put(&w, qnr, 1);
    put(&w, 0, 1);
    for (n = 1; party && n < MAXPLAYER; n++) {
        if (!player[n] || player[n]->state != ST_NORMAL || !(co = player[n]->cn) || co == cn) continue;
        if (party_id(co) != party || !qstep_now(co, qnr, &o)) continue;
        put(&w, ch[co].ID, 4);
        put(&w, o.ready ? QSF_READY : 0, 1);
        put(&w, min(o.have, 65535), 2);
        put(&w, o.need, 2);
        cnt++;
    }
    w.buf[2] = cnt;

    sum = cnt ? checksum(&w) : 0;
    if (sum == t->party[qnr]) return;
    t->party[qnr] = sum;
    ext_send(nr, EXT_SV_QUESTS, w.buf, w.len);
}

static void update(int nr, int cn) {
    struct track *t = track + nr;
    struct quest_track_ppd *ppd = get_ppd(cn);
    struct qobjective o;
    struct wire w = {.len = 0};
    int q;

    if (!ppd) return;

    if (!t->started) {
        put(&w, QS_START, 1);
        put(&w, ppd->guide ? 1 : 0, 1);
        if (!ext_send(nr, EXT_SV_QUESTS, w.buf, w.len)) return;
    }

    for (q = 0; q < QTRACK_QUESTS && player[nr]; q++) {
        if (questlog_isopen(cn, q) && qstep_now(cn, q, &o)) {
            send_quest(nr, cn, ppd, &o);
            if (player[nr]) send_party(nr, cn, q);
            continue;
        }
        if (is_hidden(ppd, q)) hide(ppd, q, 0); // when it is opened again it is a new one
        if (!t->sent[q]) continue;
        t->sent[q] = t->party[q] = 0;
        w.len = 0;
        put(&w, QS_GONE, 1);
        put(&w, q, 1);
        put(&w, questlog_isdone(cn, q), 1);
        ext_send(nr, EXT_SV_QUESTS, w.buf, w.len);
    }
    t->started = 1;
}

// ---- the way ----

static void look_at_player(int cn, struct way_who *who) {
    struct transport_ppd *tp = set_data(cn, DRD_TRANSPORT_PPD, sizeof(struct transport_ppd));
    int n, in;

    who->level = ch[cn].level;
    who->arch = ch[cn].flags & CF_ARCH ? 1 : 0;
    who->seen = tp ? tp->seen : 0;
    who->keys = 0;
    for (n = 29; n < INVENTORYSIZE && who->keys < WAY_KEYS; n++) {
        in = n == 29 ? ch[cn].citem : ch[cn].item[n];
        if (in && it[in].ID) who->key[who->keys++] = it[in].ID;
    }
}

static unsigned int door_key(int in) {
    if (it[in].driver == IDR_PICKDOOR) return IID_AREA17_LOCKPICK;
    return it[in].drdata[1] || it[in].drdata[2] ? *(unsigned int *)(it[in].drdata + 1) : 0;
}

// As tools/quests/zones.py does it for all areas: characters don't count, they move.
static void look_at_map(const struct way_who *who, unsigned char *block) {
    unsigned int key;
    int m, in;

    for (m = 0; m < WAY_TILES; m++) {
        block[m] = map[m].flags & MF_MOVEBLOCK ? 1 : 0;
        if (block[m] || !(in = map[m].it)) continue;

        switch (it[in].driver) {
        case IDR_DOOR:
        case IDR_DOUBLE_DOOR:
        case IDR_PICKDOOR: // open or not
            key = door_key(in);
            block[m] = key && !way_has_key(who, key);
            break;
        case IDR_TELEPORT:
            block[m] = (it[in].flags & (IF_MOVEBLOCK | IF_STEPACTION)) != 0;
            break;
        case IDR_TELE_DOOR:
            block[m] = (it[in].flags & IF_MOVEBLOCK) && (it[in].drdata[0] || it[in].drdata[1]);
            break;
        default:
            block[m] = (it[in].flags & IF_MOVEBLOCK) != 0;
            break;
        }
    }
}

static void send_way(int nr, int cn, int want) {
    static unsigned char block[WAY_TILES], from[WAY_TILES];
    static unsigned short dist[WAY_TILES];
    static struct way_who who;
    struct quest_track_ppd *ppd = get_ppd(cn);
    struct way_goal goal[QTRACK_QUESTS * QPLACES];
    unsigned char goal_quest[QTRACK_QUESTS * QPLACES];
    struct qobjective o;
    struct way_leg leg;
    struct wire w = {.len = 0};
    short point[POINTS][2];
    int q, n, goals = 0, cnt = 0, res = WAY_NO;

    if (!ppd) return;

    for (q = 0; q < QTRACK_QUESTS; q++) {
        if (want < 256 ? q != want - 1 : is_hidden(ppd, q)) continue;
        if (!questlog_isopen(cn, q) || !qstep_now(cn, q, &o)) continue;
        for (n = 0; n < o.places; n++) {
            if (o.place[n].flags & QP_ENTRY) continue;
            goal[goals].area = o.place[n].area;
            goal[goals].x = o.place[n].x;
            goal[goals].y = o.place[n].y;
            goal[goals].radius = o.place[n].radius;
            goal_quest[goals++] = q;
        }
    }

    memset(&leg, 0, sizeof(leg));
    if (goals) {
        look_at_player(cn, &who);
        look_at_map(&who, block);
        way_flood(block, ch[cn].x, ch[cn].y, dist, from);
        res = way_find(&who, areaID, dist, goal, goals, &leg);
        if (res == WAY_OK || res == WAY_LOCKED) cnt = way_points(block, dist, from, leg.sx, leg.sy, point, POINTS);
    }

    put(&w, QS_WAY, 1);
    put(&w, goals ? res : WAY_NO, 1);
    put(&w, goals && res != WAY_NO ? goal_quest[leg.goal] : 255, 1);
    put(&w, goals && res != WAY_NO ? goal[leg.goal].area : 0, 1);
    put(&w, goals && res != WAY_NO ? goal[leg.goal].x : 0, 2);
    put(&w, goals && res != WAY_NO ? goal[leg.goal].y : 0, 2);
    if (res != WAY_OK && res != WAY_LOCKED) memset(&leg, 0, sizeof(leg));
    put(&w, leg.kind, 1);
    put(&w, leg.x, 2);
    put(&w, leg.y, 2);
    put(&w, leg.to_area, 1);
    put(&w, leg.transport, 1);
    put(&w, min(leg.tiles, 65535), 2);
    put(&w, cnt, 1);
    for (n = 0; n < cnt; n++) {
        put(&w, point[n][0], 2);
        put(&w, point[n][1], 2);
    }
    ext_send(nr, EXT_SV_QUESTS, w.buf, w.len);
}

// ---- called from player.c and ext.c ----

void questtrack_receive(int nr, const unsigned char *data, int len) {
    struct track *t = track + nr;
    struct quest_track_ppd *ppd;
    int cn = player[nr]->cn;

    if (len < 2 || player[nr]->state != ST_NORMAL || !cn) return;

    if (data[0] == QC_SUBSCRIBE) {
        memset(t, 0, sizeof(*t));
        t->on = data[1] ? 1 : 0;
        t->ID = ch[cn].ID;
        return;
    }
    if (!t->on || t->ID != ch[cn].ID || !(ppd = get_ppd(cn))) return;

    switch (data[0]) {
    case QC_HIDE:
        if (len < 3 || data[1] >= QTRACK_QUESTS || !questlog_isopen(cn, data[1])) return;
        hide(ppd, data[1], data[2]);
        return;
    case QC_GUIDE:
        ppd->guide = data[1] ? 1 : 0;
        return;
    case QC_WAY:
        t->want_way = data[1] < QTRACK_QUESTS ? 1 + data[1] : 256;
        return;
    }
}

void questtrack_tick(int nr) {
    static int way_tick, ways;
    struct track *t = track + nr;
    int cn = player[nr]->cn, want;

    if (!t->on || !cn) return;
    if (t->ID != ch[cn].ID) { // somebody else came in on this connection's number
        t->on = 0;
        return;
    }

    if (!t->started || (ticker + nr) % TICKS == 0) update(nr, cn);
    if (!player[nr]) return;

    if (!t->want_way || ticker < t->next_way) return;
    if (way_tick != ticker) {
        way_tick = ticker;
        ways = 0;
    }
    if (ways++ >= WAYS_PER_TICK) return;
    want = t->want_way;
    t->want_way = 0;
    t->next_way = ticker + TICKS;
    send_way(nr, cn, want);
}
