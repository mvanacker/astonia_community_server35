/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Area pre-connect (Astonia 4), the game side. See preconnect.h and
 * docs/protocol.md ("Area pre-connect").
 *
 * Old area (the player stands near an exit):
 *   - the cross-area exits (IDR_TELEPORT items with a target area) are
 *     listed once, at the first tick;
 *   - every PC_SCAN_TICKS each protocol 4 player is checked against that
 *     list (pc_pick_exit()); for the nearest exit it may pass, a one-time
 *     pass is written to the shared database (table preconnect) and then
 *     sent to the client with the target's address (EXT_SV_AREA hint);
 *   - moving away, a renewal or a different exit sends a cancel;
 *   - change_area() to exactly the hinted target sends a depart right
 *     before SV_SERVER, so the client knows its view is the right one.
 *
 * Paired edge exits (preconnect_logic.h, pc_pair_exits()):
 *   - at the first tick the exits are published to the shared table
 *     area_exits, and the exits of other areas leading here are read back
 *     now and then; a passage near the border that meets a passage of the
 *     target area leading back is paired, with one seam offset for both;
 *   - a paired exit sends the player to the mirrored spot (its own
 *     position plus the offset) instead of its fixed arrival, keeps the
 *     player's facing, and doesn't fire the trap it is dropped on there
 *     (CF_SEAMCROSS, preconnect_seam() and preconnect_arrive());
 *   - its hint carries the offset, and its depart the actual arrival.
 *
 * Target area (the client's second connection):
 *   - a login with PRECONNECT_MAGIC carries the character name and the
 *     pass; the database thread checks and uses up the pass;
 *   - at a paired exit the view follows the player (EXT_CL_AREA): its eye
 *     is where he would arrive from where he is, and his own torch lights
 *     what he looks at (its strength is in the pass, never taken from the
 *     client);
 *   - an accepted viewer gets a placeholder character that is in ch[] (so
 *     the LOS and see code can look from it) but in neither the used list
 *     nor on the map: nothing ticks it, nothing sees it, nothing saves it.
 *     It stands on the arrival spot of the pass, and player_map() sends
 *     what a player there would see;
 *   - the connection is not counted as online, its input is thrown away
 *     (any byte only keeps it alive, EXT_CL_AREA moves the eye along the
 *     passage), and it is closed after a while, when
 *     idle, or when the character itself has arrived here.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <zlib.h>
#include <arpa/inet.h>
#include <mysql/mysql.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "log.h"
#include "date.h"
#include "ext.h"
#include "database.h"
#include "create.h"
#include "drvlib.h"
#include "drdata.h"
#include "transport.h"
#include "los.h"
#include "preconnect.h"
#include "preconnect_logic.h"

#define PC_SCAN_TICKS 6 // check each player against the exits 4 times a second
#define PC_MAX_EXITS 1024
#define PC_MAX_RESULTS 64
#define PC_CHECK_SECONDS 10 // give up on a pass check the database didn't answer
#define PC_ARRIVED_SECONDS 3 // close a viewer this long after its character logged in here
#define PC_MAX_LINKS 4096 // exits of other areas leading here
#define PC_LINKS_FAST_SECONDS 5 // read them this often while the server is young (other areas still starting)
#define PC_LINKS_FAST_FOR 180
#define PC_LINKS_SECONDS 60 // and this often afterwards

extern MYSQL mysql;
int mysql_query_con(MYSQL *my, const char *query);
MYSQL_RES *mysql_store_result_cnt(MYSQL *my);
void mysql_free_result_cnt(MYSQL_RES *result);

// ----- exits -----

static struct pc_exit exits[PC_MAX_EXITS];
static int nexits = -1; // -1: not listed yet

static void list_exits(void) {
    int in, x, y, a;
    struct pc_exit *e;

    nexits = 0;
    for (in = 1; in < MAXITEM; in++) {
        if (!it[in].flags || it[in].driver != IDR_TELEPORT) continue;
        if (!it[in].x || !it[in].y || it[in].carried || it[in].contained) continue;

        x = *(unsigned short *)(it[in].drdata + 0);
        y = *(unsigned short *)(it[in].drdata + 2);
        a = *(unsigned short *)(it[in].drdata + 4);
        if (!a || x < 1 || x > MAXMAP - 2 || y < 1 || y > MAXMAP - 2) continue;

        if (nexits == PC_MAX_EXITS) {
            elog("preconnect: more than %d exits, ignoring the rest", PC_MAX_EXITS);
            break;
        }
        e = exits + nexits++;
        e->x = it[in].x;
        e->y = it[in].y;
        e->area = a;
        e->tx = x;
        e->ty = y;
        e->min_level = it[in].min_level;
        e->max_level = it[in].max_level;
        e->archonly = it[in].drdata[10];
        e->branonly = it[in].drdata[11];
        e->side = it[in].drdata[13];
    }
    pc_group_exits(exits, nexits);
    xlog("preconnect: %d exits to other areas", nexits);
}

// ----- paired edge exits -----

static struct pc_link links_in[PC_MAX_LINKS]; // filled by the database thread
static int nlinks_in, links_ready;
static pthread_mutex_t links_mutex = PTHREAD_MUTEX_INITIALIZER;
static int links_next, links_start; // realtime
static int npaired = -1;
static unsigned int pairing_epoch; // hints issued under an older pairing are renewed

// write our exits to area_exits (database thread does the work)
static void publish_exits(void) {
    static char buf[PC_MAX_EXITS * 44 + 64];
    int n, len, size = sizeof(buf);
    char opt[32];

    snprintf(opt, sizeof(opt), "P %d", areaID);
    if (!nexits) {
        db_preconnect(opt, "");
        return;
    }
    for (n = len = 0; n < nexits; n++) {
        len += snprintf(buf + len, size - len, "%s(%d,%d,%d,%d,%d,%d,%d)", n ? "," : "", areaID, exits[n].x, exits[n].y, exits[n].area, exits[n].tx, exits[n].ty, exits[n].side);
    }
    db_preconnect(opt, buf);
}

static void request_links(void) {
    char opt[32];

    snprintf(opt, sizeof(opt), "L %d", areaID);
    db_preconnect(opt, "");
}

// the database thread read the links: pair our exits with them
static void pair_links(void) {
    static struct pc_link l[PC_MAX_LINKS];
    int cnt, n, changed = 0, old_paired[PC_MAX_EXITS], old_dx[PC_MAX_EXITS], old_dy[PC_MAX_EXITS];

    pthread_mutex_lock(&links_mutex);
    if (!links_ready) {
        pthread_mutex_unlock(&links_mutex);
        return;
    }
    links_ready = 0;
    cnt = nlinks_in;
    memcpy(l, links_in, sizeof(struct pc_link) * cnt);
    pthread_mutex_unlock(&links_mutex);

    for (n = 0; n < nexits; n++) {
        old_paired[n] = exits[n].paired;
        old_dx[n] = exits[n].dx;
        old_dy[n] = exits[n].dy;
    }
    cnt = pc_pair_exits(exits, nexits, areaID, l, cnt);
    for (n = 0; n < nexits; n++) {
        if (old_paired[n] != exits[n].paired || old_dx[n] != exits[n].dx || old_dy[n] != exits[n].dy) changed = 1;
    }
    if (changed || npaired < 0) {
        pairing_epoch++;
        for (n = 0; n < nexits; n++) {
            if (exits[n].paired && exits[n].group == n) xlog("preconnect: paired exit at %d,%d to area %d, seam offset %d,%d", exits[n].x, exits[n].y, exits[n].area, exits[n].dx, exits[n].dy);
        }
        xlog("preconnect: %d of %d exits paired", cnt, nexits);
    }
    npaired = cnt;
}

int preconnect_seam(int in, int cn, int *x, int *y) {
    int n;

    ch[cn].flags &= ~CF_SEAMCROSS;
    if (!(ch[cn].flags & CF_PLAYER)) return 0;
    for (n = 0; n < nexits; n++) {
        if (exits[n].x != it[in].x || exits[n].y != it[in].y) continue;
        if (!exits[n].paired) return 0;
        pc_arrival(exits + n, x, y);
        ch[cn].flags |= CF_SEAMCROSS;
        return 1;
    }
    return 0;
}

int preconnect_arrive(int cn) {
    int seam = (ch[cn].flags & CF_SEAMCROSS) && (ch[cn].flags & CF_AREACHANGE);

    ch[cn].flags &= ~CF_SEAMCROSS;
    return seam;
}

// ----- results from the database thread -----

#define PCR_ISSUED 1
#define PCR_CHECKED 2

struct pc_result {
    int type, nr, code;
    unsigned int serial, cID;
    int x, y, vflags, light;
    struct pc_box box;
};

static pthread_mutex_t result_mutex = PTHREAD_MUTEX_INITIALIZER;
static struct pc_result results[PC_MAX_RESULTS];
static int nresults;

static void post_result(struct pc_result *r) {
    pthread_mutex_lock(&result_mutex);
    if (nresults < PC_MAX_RESULTS) results[nresults++] = *r;
    else elog("preconnect: result queue full");
    pthread_mutex_unlock(&result_mutex);
}

// ----- hints (old area) -----

#define HS_NONE 0
#define HS_ISSUING 1 // pass written to the database, not confirmed yet
#define HS_SENT 2

struct pc_hint {
    int state;
    unsigned int id;
    int cn;
    unsigned int cID;
    int area, mirror, port, tx, ty, ex, ey;
    int group, paired, dx, dy, side, light;
    struct pc_box box; // the passage, in this area
    unsigned int epoch;
    unsigned int server;
    char pass[PC_PASS_LEN + 1];
    int since; // realtime
    int quiet_until; // realtime: after a failed write, don't try again before this
};

static struct pc_hint hint[MAXPLAYER];
static unsigned int checked_ID[MAXPLAYER]; // whom check_player() saw last in this slot
static unsigned int hint_serial;

static void random_bytes(unsigned char *buf, int len) {
    static int fd = -2;
    int n, got = 0;

    if (fd == -2) fd = open("/dev/urandom", O_RDONLY);
    if (fd >= 0) got = read(fd, buf, len);
    if (got != len) { // can't happen on Linux; still never hand out a predictable pass silently
        elog("preconnect: /dev/urandom failed");
        for (n = 0; n < len; n++) buf[n] = (unsigned char)(rand() ^ (time_now >> (n & 7)));
    }
}

static void send_cancel(int nr, struct pc_hint *h) {
    unsigned char buf[PC_CANCEL_LEN];

    if (h->state == HS_SENT) ext_send(nr, EXT_SV_AREA, buf, pc_encode_id(buf, PC_KIND_CANCEL, h->id));
    h->state = HS_NONE;
}

static void issue_hint(int nr, int cn, const struct pc_exit *e) {
    struct pc_hint *h = hint + nr;
    unsigned char rnd[PC_PASS_LEN];
    char sql[640], esc[2 * sizeof(ch[0].name) + 1], opt[64];
    int server, port, mirror;

    if (realtime < h->quiet_until) return;
    if (!(mirror = get_mirror(e->area, ch[cn].mirror))) return; // target down: no hint, the door says so
    if (!get_area(e->area, ch[cn].mirror, &server, &port)) return;

    random_bytes(rnd, sizeof(rnd));

    h->state = HS_ISSUING;
    h->id = ++hint_serial;
    h->cn = cn;
    h->cID = ch[cn].ID;
    h->area = e->area;
    h->mirror = mirror;
    h->server = server;
    h->port = port;
    pc_arrival(e, &h->tx, &h->ty); // a paired exit: the mirrored spot
    h->ex = e->x;
    h->ey = e->y;
    h->group = e->group;
    h->paired = e->paired;
    h->dx = h->tx - h->ex;
    h->dy = h->ty - h->ey;
    h->epoch = pairing_epoch;
    pc_make_pass(rnd, h->pass);
    h->since = realtime;
    h->side = pc_passage(exits, nexits, e - exits, &h->box);
    h->light = max(0, ch[cn].value[0][V_LIGHT]);

    snprintf(sql, sizeof(sql),
             "insert into preconnect (pass,cID,name,from_area,to_area,to_mirror,x,y,ip,vflags,created,expires,used,light,x0,y0,x1,y1) "
             "values ('%s',%u,'%s',%d,%d,%d,%d,%d,%u,%d,%d,%d,0,%d,%d,%d,%d,%d)",
             h->pass, ch[cn].ID, sql_esc(esc, sizeof(esc), ch[cn].name), areaID, h->area, h->mirror, h->tx, h->ty,
             player[nr]->addr, (ch[cn].flags & CF_INFRAVISION) ? 1 : 0, time_now, time_now + PC_PASS_SECONDS, h->light,
             h->paired ? h->box.x0 + h->dx : h->tx, h->paired ? h->box.y0 + h->dy : h->ty,
             h->paired ? h->box.x1 + h->dx : h->tx, h->paired ? h->box.y1 + h->dy : h->ty);
    snprintf(opt, sizeof(opt), "I %d %u", nr, h->id);
    db_preconnect(opt, sql);
}

// The view is lit by the torch he had when it was opened. He lit one or put
// it out since: a new view, the client keeps the old one until that is there.
static int light_changed(struct pc_hint *h, int cn) {
    int light = max(0, ch[cn].value[0][V_LIGHT]);

    return h->paired && realtime - h->since >= 2 && abs(light - h->light) > max(4, max(light, h->light) / 8);
}

static void check_player(int nr) {
    struct pc_hint *h = hint + nr;
    struct transport_ppd *tp;
    struct pc_who w;
    int cn, best;

    if (!player[nr] || player[nr]->state != ST_NORMAL || player[nr]->client_version < EXT_PROTOCOL || !(cn = player[nr]->cn) || !(ch[cn].flags & CF_PLAYER) || !ch[cn].x) {
        h->state = HS_NONE; // gone or leaving: nothing to tell
        return;
    }
    if (h->state != HS_NONE && (h->cn != cn || h->cID != ch[cn].ID)) h->state = HS_NONE; // the slot has a new player

    w.x = ch[cn].x;
    w.y = ch[cn].y;
    w.level = ch[cn].level;
    w.arch = (ch[cn].flags & CF_ARCH) ? 1 : 0;
    tp = get_data(cn, DRD_TRANSPORT_PPD, sizeof(struct transport_ppd));
    w.bran = (tp && (tp->seen & (1ull << 22))) ? 1 : 0;
    best = pc_pick_hint(exits, nexits, &w);

    if (h->state != HS_NONE) {
        // the same passage: keep the view (a paired passage has a spot per trap, all with one offset)
        if (best >= 0 && exits[best].group == h->group && h->epoch == pairing_epoch && realtime - h->since < PC_HINT_SECONDS && !light_changed(h, cn)) return;
        send_cancel(nr, h);
    }
    if (best >= 0) issue_hint(nr, cn, exits + best);
}

static void hint_issued(struct pc_result *r) {
    struct pc_hint *h;
    unsigned char buf[PC_HINT_LEN];
    int nr = r->nr;

    if (nr < 1 || nr >= MAXPLAYER) return;
    h = hint + nr;
    if (h->state != HS_ISSUING || h->id != r->serial) return; // changed its mind meanwhile
    if (r->code != PC_OK) {
        h->state = HS_NONE;
        h->quiet_until = realtime + 10;
        return;
    }
    if (!player[nr] || player[nr]->state != ST_NORMAL || player[nr]->cn != h->cn) {
        h->state = HS_NONE;
        return;
    }
    ext_send(nr, EXT_SV_AREA, buf, pc_encode_hint(buf, h->id, h->area, h->mirror, h->server, h->port, h->tx, h->ty, h->pass, h->ex, h->ey, h->dx, h->dy, PC_HINT_BOX | (h->paired ? PC_HINT_PAIRED : 0), &h->box, h->side));
    h->state = HS_SENT;
}

void preconnect_depart(int cn, int area, int x, int y, unsigned int server, int port) {
    struct pc_hint *h;
    unsigned char buf[PC_DEPART_LEN];
    int nr = ch[cn].player;

    if (nr < 1 || nr >= MAXPLAYER || !player[nr]) return;
    h = hint + nr;
    if (h->state == HS_SENT && h->cn == cn && h->area == area && h->server == server && h->port == port &&
        ((h->tx == x && h->ty == y) || (h->paired && (ch[cn].flags & CF_SEAMCROSS) && abs(h->tx - x) <= PC_DEPART_SLACK && abs(h->ty - y) <= PC_DEPART_SLACK))) {
        ext_send(nr, EXT_SV_AREA, buf, pc_encode_depart(buf, h->id, x, y, ch[cn].dir));
    }
    h->state = HS_NONE; // leaving this area either way
}

// ----- viewers (target area) -----

#define VS_NONE 0
#define VS_CHECKING 1 // waiting for the database to check the pass
#define VS_ACTIVE 2

struct pc_viewer {
    int state;
    unsigned int serial;
    unsigned int cID;
    char name[sizeof(ch[0].name)];
    int cn; // placeholder character, while active
    int start, last_input; // realtime
    struct pc_box box; // where the eye may be: the tiles he can arrive on
    int px, py; // where the player is, in our coordinates
    int light; // of his torch
    int moved; // draw everything again: the light came with him
};

static struct pc_viewer viewer[MAXPLAYER];
static unsigned int viewer_serial;

static int count_viewers(void) {
    int n, cnt = 0;

    for (n = 1; n < MAXPLAYER; n++)
        if (viewer[n].state != VS_NONE) cnt++;
    return cnt;
}

static void viewer_free(int nr) {
    struct pc_viewer *v = viewer + nr;

    if (v->cn) {
        free_char_detached(v->cn);
        v->cn = 0;
    }
    v->state = VS_NONE;
    if (player[nr]) player[nr]->cn = 0;
}

// close a viewer with a message; the connection then ends like a refused login
static void viewer_close(int nr, char *reason) {
    viewer_free(nr);
    online++; // exit_player() counts it off again
    player_client_exit(nr, reason);
}

void preconnect_login(int nr, const char *name, const char *pass, unsigned int magic) {
    struct pc_viewer *v = viewer + nr;
    char opt1[64], opt2[80];
    const char *p;

    if ((int)(magic & 0xff) < EXT_PROTOCOL) {
        player_client_exit(nr, "This view needs protocol 4.");
        return;
    }
    if (count_viewers() >= PC_MAX_VIEWERS) {
        player_client_exit(nr, "Too many views of this area.");
        return;
    }
    for (p = name; *p; p++)
        if (!isalpha(*p)) break;
    if (*p || !*name || !pc_pass_wellformed(pass, PC_PASS_LEN)) {
        xlog("preconnect: refused viewer for '%.20s': %s", name, pc_reason(PC_BAD_FORMAT));
        player_client_exit(nr, "Pass refused.");
        return;
    }

    player[nr]->state = ST_VIEWER;
    player[nr]->client_version = EXT_PROTOCOL;
    player[nr]->cn = 0;
    online--; // a viewer is not a player online

    bzero(v, sizeof(*v));
    v->state = VS_CHECKING;
    v->serial = ++viewer_serial;
    strncpy(v->name, name, sizeof(v->name) - 1);
    v->start = v->last_input = realtime;

    snprintf(opt1, sizeof(opt1), "C %d %u %u", nr, v->serial, player[nr]->addr);
    snprintf(opt2, sizeof(opt2), "%.*s %s", PC_PASS_LEN, pass, v->name);
    db_preconnect(opt1, opt2);
}

static void viewer_checked(struct pc_result *r) {
    struct pc_viewer *v;
    unsigned char buf[PC_VIEWER_LEN];
    int nr = r->nr, cn, n;

    if (nr < 1 || nr >= MAXPLAYER) return;
    v = viewer + nr;
    if (v->state != VS_CHECKING || v->serial != r->serial || !player[nr] || player[nr]->state != ST_VIEWER) return;

    if (r->code != PC_OK) {
        xlog("preconnect: refused viewer for %s: %s", v->name, pc_reason(r->code));
        viewer_close(nr, "Pass refused.");
        return;
    }

    // one view per character: a newer one replaces the older
    for (n = 1; n < MAXPLAYER; n++) {
        if (n != nr && viewer[n].state != VS_NONE && viewer[n].cID == r->cID && player[n]) viewer_close(n, "Replaced by a newer view.");
    }

    if (!(cn = alloc_char_detached())) {
        viewer_close(nr, "This area is full.");
        return;
    }
    ch[cn].flags = CF_USED | CF_IMMORTAL | (r->vflags & 1 ? CF_INFRAVISION : 0);
    ch[cn].x = r->x;
    ch[cn].y = r->y;
    ch[cn].player = 0; // nothing may talk to it

    v->cn = cn;
    v->cID = r->cID;
    v->state = VS_ACTIVE;
    v->box = r->box;
    v->px = r->x;
    v->py = r->y;
    v->light = r->light;
    player[nr]->cn = cn;
    player[nr]->dist = DISTMAX;
    player[nr]->x = player[nr]->y = 0; // full map on the first tick

    xlog("preconnect: viewer for %s at %d,%d (%d viewers, %d online)", v->name, r->x, r->y, count_viewers(), online);
    ext_send(nr, EXT_SV_AREA, buf, pc_encode_viewer(buf, r->x, r->y));
}

// has the viewer's own character been in the game here for a while?
static int arrived(struct pc_viewer *v) {
    int n, cn;

    for (n = 1; n < MAXPLAYER; n++) {
        if (!player[n] || player[n]->state != ST_NORMAL || !(cn = player[n]->cn)) continue;
        if (ch[cn].ID == v->cID && realtime - player[n]->login_time >= PC_ARRIVED_SECONDS) return 1;
    }
    return 0;
}

// The only thing a view may say is where its player is. All else is dropped.
static void viewer_input(int nr) {
    struct pc_viewer *v = viewer + nr;
    unsigned char *in = player[nr]->inbuf;
    int p = 0, need, x, y;

    while (p < player[nr]->in_len) {
        if (in[p] == CL_TICKER) need = 5;
        else if (in[p] == CL_EXT) need = player[nr]->in_len - p < 3 ? 3 : in[p + 2] + 3;
        else {
            p = player[nr]->in_len;
            break;
        }
        if (need > player[nr]->in_len - p) {
            if (need > (int)sizeof(player[nr]->inbuf)) p = player[nr]->in_len; // would never fit
            break;
        }
        if (in[p] == CL_EXT && in[p + 1] == EXT_CL_AREA && pc_decode_pos(in + p + 3, in[p + 2], &x, &y) && v->state == VS_ACTIVE && (x != v->px || y != v->py)) {
            v->px = x;
            v->py = y;
            if (v->light) v->moved = 1;
        }
        p += need;
    }
    remove_input(nr, p);
}

// The eye walks along the passage, a tile a tick (that costs a line of new
// tiles, a jump costs the whole map).
static void viewer_eye(struct pc_viewer *v) {
    int x, y, cn = v->cn;

    pc_eye(&v->box, v->px, v->py, &x, &y);
    x = ch[cn].x + (x > ch[cn].x) - (x < ch[cn].x);
    y = ch[cn].y + (y > ch[cn].y) - (y < ch[cn].y);
    if (x == ch[cn].x && y == ch[cn].y) return;
    if (x < 1 || x > MAXMAP - 2 || y < 1 || y > MAXMAP - 2 || (map[x + y * MAXMAP].flags & MF_MOVEBLOCK)) return;
    ch[cn].x = x;
    ch[cn].y = y;
}

void preconnect_viewer_tick(int nr) {
    struct pc_viewer *v = viewer + nr;

    // a viewer sends nothing but keep-alives: take any byte as one, act on none
    if (player[nr]->in_len) {
        viewer_input(nr);
        player[nr]->lastcmd = ticker;
        v->last_input = realtime;
    }

    if (v->state == VS_CHECKING) {
        if (realtime - v->start > PC_CHECK_SECONDS) viewer_close(nr, "Pass check timed out.");
        return;
    }
    if (v->state != VS_ACTIVE) { // can't happen
        viewer_close(nr, "View closed.");
        return;
    }
    if (realtime - v->start > PC_VIEWER_SECONDS) {
        viewer_close(nr, "View closed (time).");
        return;
    }
    if (realtime - v->last_input > PC_VIEWER_IDLE_SECONDS) {
        viewer_close(nr, "View closed (idle).");
        return;
    }
    if ((ticker + nr) % TICKS == 0 && arrived(v)) {
        viewer_close(nr, "View closed (you are here).");
        return;
    }
    // the placeholder is not on the map, so reset_los() never refreshes
    // its view when a door opens: rebuild it now and then
    if ((ticker + nr) % 8 == 0) reset_los_for_char(v->cn);
    viewer_eye(v);
}

int preconnect_view_moved(int nr) {
    int moved = viewer[nr].moved;

    viewer[nr].moved = 0;
    return moved;
}

int preconnect_view_light(int nr, int x, int y) {
    struct pc_viewer *v = viewer + nr;

    return pc_torch(v->light, v->px, v->py, ch[v->cn].x, ch[v->cn].y, x, y);
}

void preconnect_viewer_closed(int nr) {
    viewer_free(nr);
}

// ----- early logins (target area) -----

// The client connects for the real login while its player still walks up to
// the border, and hands in name and password then. Checking a password
// takes longer than all the rest of a login, so it is done now and the
// login itself only has to look the answer up. Nothing else happens: no
// character is touched and the client is told nothing.
void preconnect_early(int nr, const char *name, char *password) {
    char opt[80];
    const char *p;
    int n, cnt = 0;

    for (p = name; *p; p++)
        if (!isalpha(*p)) break;
    if (*p || !*name) {
        player_client_exit(nr, "Character name or password wrong.");
        return;
    }
    if (!player[nr]->early_first) {
        for (n = 1; n < MAXPLAYER; n++)
            if (player[n] && player[n]->state == ST_CONNECT && player[n]->early_first) cnt++;
        if (cnt >= PC_MAX_VIEWERS) {
            player_client_exit(nr, "Too many players on their way here.");
            return;
        }
        player[nr]->early_first = realtime;
    }
    if (realtime - player[nr]->early_first > PC_VIEWER_SECONDS) {
        player_client_exit(nr, "View closed (time).");
        return;
    }
    player[nr]->lastcmd = ticker; // each one keeps the connection for another while
    if (player[nr]->early_check && realtime - player[nr]->early_check < PC_EARLY_SECONDS) return;
    player[nr]->early_check = realtime;

    snprintf(opt, sizeof(opt), "E %u %s", (unsigned int)htonl(player[nr]->addr), name);
    db_preconnect(opt, password);
}

// ----- main loop -----

void preconnect_tick(void) {
    struct pc_result r[PC_MAX_RESULTS];
    int n, cnt;

    if (nexits < 0) {
        list_exits();
        publish_exits();
        links_start = realtime;
        links_next = realtime + 1;
    }
    if (realtime >= links_next) {
        request_links();
        links_next = realtime + (realtime - links_start < PC_LINKS_FAST_FOR ? PC_LINKS_FAST_SECONDS : PC_LINKS_SECONDS);
    }
    pair_links();

    pthread_mutex_lock(&result_mutex);
    cnt = nresults;
    memcpy(r, results, sizeof(struct pc_result) * cnt);
    nresults = 0;
    pthread_mutex_unlock(&result_mutex);

    for (n = 0; n < cnt; n++) {
        if (r[n].type == PCR_ISSUED) hint_issued(r + n);
        else if (r[n].type == PCR_CHECKED) viewer_checked(r + n);
    }

    if (!nexits) return;
    for (n = 1; n < MAXPLAYER; n++) {
        unsigned int ID = player[n] && player[n]->state == ST_NORMAL && player[n]->cn ? ch[player[n]->cn].ID : 0;

        // just arrived: at once, the land behind him is in the picture
        if (ID != checked_ID[n] || (n + ticker) % PC_SCAN_TICKS == 0) check_player(n);
        checked_ID[n] = ID;
    }
}

// ----- database thread -----

static void db_issue(char *opt1, char *sql) {
    static int last_sweep = 0;
    struct pc_result r;
    char buf[128];
    int now = time(NULL);

    bzero(&r, sizeof(r));
    r.type = PCR_ISSUED;
    sscanf(opt1 + 2, "%d %u", &r.nr, &r.serial);
    if (mysql_query_con(&mysql, sql)) {
        elog("preconnect: could not write pass: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        r.code = PC_BAD_UNKNOWN;
    } else r.code = PC_OK;
    post_result(&r);

    if (now - last_sweep > 300) { // drop passes nobody can use any more
        last_sweep = now;
        snprintf(buf, sizeof(buf), "delete from preconnect where expires<%d", now - 3600);
        if (mysql_query_con(&mysql, buf)) elog("preconnect: sweep failed: %s", mysql_error(&mysql));
    }
}

static void db_check(char *opt1, char *opt2) {
    struct pc_result r;
    struct pc_pass row;
    char pass[PC_PASS_LEN + 1] = "", name[sizeof(ch[0].name)] = "", buf[256];
    unsigned int ip = 0;
    MYSQL_RES *result;
    MYSQL_ROW mrow;
    int found = 0;

    bzero(&r, sizeof(r));
    bzero(&row, sizeof(row));
    r.type = PCR_CHECKED;
    sscanf(opt1 + 2, "%d %u %u", &r.nr, &r.serial, &ip);
    sscanf(opt2, "%16s %39s", pass, name);

    // both were checked to be letters and digits only (preconnect_login())
    snprintf(buf, sizeof(buf), "select cID,name,to_area,to_mirror,x,y,ip,expires,used,vflags,light,x0,y0,x1,y1 from preconnect where pass='%s'", pass);
    if (mysql_query_con(&mysql, buf)) {
        elog("preconnect: could not read pass: %s", mysql_error(&mysql));
    } else if ((result = mysql_store_result_cnt(&mysql))) {
        if ((mrow = mysql_fetch_row(result)) && mrow[0] && mrow[1]) {
            found = 1;
            r.cID = strtoul(mrow[0], NULL, 10);
            strncpy(row.name, mrow[1], sizeof(row.name) - 1);
            row.to_area = atoi(mrow[2]);
            row.to_mirror = atoi(mrow[3]);
            row.x = r.x = atoi(mrow[4]);
            row.y = r.y = atoi(mrow[5]);
            row.ip = strtoul(mrow[6], NULL, 10);
            row.expires = atoi(mrow[7]);
            row.used = atoi(mrow[8]);
            r.vflags = atoi(mrow[9]);
            r.light = atoi(mrow[10]);
            r.box.x0 = atoi(mrow[11]);
            r.box.y0 = atoi(mrow[12]);
            r.box.x1 = atoi(mrow[13]);
            r.box.y1 = atoi(mrow[14]);
        }
        mysql_free_result_cnt(result);
    }

    r.code = pc_check_pass(found ? &row : NULL, name, ip, areaID, areaM, time(NULL));

    // any try with a pass not used yet uses it up, so a guessed or stolen
    // pass can't be tried twice; the update decides who gets it
    if (found && !row.used) {
        snprintf(buf, sizeof(buf), "update preconnect set used=1 where pass='%s' and used=0", pass);
        if (mysql_query_con(&mysql, buf) || mysql_affected_rows(&mysql) != 1) {
            if (r.code == PC_OK) r.code = PC_BAD_USED;
        }
    }
    post_result(&r);
}

// replace this area's rows in area_exits ("P area", values)
static void db_publish(char *opt1, char *values) {
    int area = atoi(opt1 + 2);
    static char sql[PC_MAX_EXITS * 44 + 128];
    char buf[128];

    snprintf(buf, sizeof(buf), "delete from area_exits where area=%d", area);
    if (mysql_query_con(&mysql, buf)) {
        elog("preconnect: could not clear area_exits: %s", mysql_error(&mysql));
        return;
    }
    if (!*values) return;
    snprintf(sql, sizeof(sql), "insert ignore into area_exits (area,x,y,to_area,tx,ty,side) values %s", values);
    if (mysql_query_con(&mysql, sql)) elog("preconnect: could not publish exits: %s", mysql_error(&mysql));
}

// read the exits of other areas that lead here ("L area")
static void db_links(char *opt1) {
    static struct pc_link l[PC_MAX_LINKS];
    int area = atoi(opt1 + 2), cnt = 0;
    char buf[160];
    MYSQL_RES *result;
    MYSQL_ROW row;

    snprintf(buf, sizeof(buf), "select area,x,y,to_area,tx,ty,side from area_exits where to_area=%d and area<>%d order by area,y,x", area, area);
    if (mysql_query_con(&mysql, buf)) {
        elog("preconnect: could not read area_exits: %s", mysql_error(&mysql));
        return;
    }
    if (!(result = mysql_store_result_cnt(&mysql))) return;
    while ((row = mysql_fetch_row(result)) && cnt < PC_MAX_LINKS) {
        if (!row[0] || !row[1] || !row[2] || !row[3] || !row[4] || !row[5] || !row[6]) continue;
        l[cnt].area = atoi(row[0]);
        l[cnt].x = atoi(row[1]);
        l[cnt].y = atoi(row[2]);
        l[cnt].to_area = atoi(row[3]);
        l[cnt].tx = atoi(row[4]);
        l[cnt].ty = atoi(row[5]);
        l[cnt].side = atoi(row[6]);
        cnt++;
    }
    mysql_free_result_cnt(result);

    pthread_mutex_lock(&links_mutex);
    memcpy(links_in, l, sizeof(struct pc_link) * cnt);
    nlinks_in = cnt;
    links_ready = 1;
    pthread_mutex_unlock(&links_mutex);
}

// a password checked before its login ("E ip name", password)
static void db_early(char *opt1, char *password) {
    char name[sizeof(ch[0].name)] = "";
    unsigned int ip = 0;

    if (sscanf(opt1 + 2, "%u %39s", &ip, name) == 2) db_check_password(name, password, ip);
}

void preconnect_db(char *opt1, char *opt2) {
    if (!opt1 || !opt2) return;
    if (opt1[0] == 'I') db_issue(opt1, opt2);
    else if (opt1[0] == 'C') db_check(opt1, opt2);
    else if (opt1[0] == 'P') db_publish(opt1, opt2);
    else if (opt1[0] == 'L') db_links(opt1);
    else if (opt1[0] == 'E') db_early(opt1, opt2);
}
