/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The stash of an account, see stash.h and docs/stash.md.
 *
 * The row in the table depot says which area server holds the stash (area and
 * mirror, -1: nobody). Only that one may change it, and every save checks it.
 * Whoever needs it asks all areas to let go of it (STASH_CHAT_RELEASE). The
 * holder writes it and gives the row free in one transaction, together with
 * everybody who put something in or took something out since the last save
 * (exchange.c). Then the other one can take it. So at every moment an item is
 * in one place in the database, and only one server can move it.
 *
 * The database thread never touches the game: it posts letters, and
 * stash_tick() acts on them.
 */

#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mysql/mysql.h>

#include "server.h"
#include "act.h"
#include "chat.h"
#include "client.h"
#include "create.h"
#include "database.h"
#include "date.h"
#include "depot.h"
#include "econ.h"
#include "exchange.h"
#include "ext.h"
#include "log.h"
#include "map.h"
#include "mem.h"
#include "player.h"
#include "save.h"
#include "stash.h"
#include "talk.h"
#include "telemetry.h"
#include "tool.h"
#include "trade.h"

#define TRY_TICKS 3 // between two tries to take it from another area
#define CHAT_TRIES 8 // so many tries until the other area is asked again
#define GIVE_UP (TICKS * 5) // then whoever waits is told that it doesn't work
#define PAUSE (TICKS * 2) // until the next one may ask
#define IDLE (TICKS * 30) // nobody used it for so long: let go of it, so the next one needn't ask
#define LOOK_TEXT 8000 // ITEMDESC number of descriptions, plus what the client sent (0 to 999)
#define SEND_MAX 4000 // bytes per tick after which no further tab is sent: the buffer of a connection has 32 KB
#define MAXASK 8 // things one character waits with

extern MYSQL mysql;
extern volatile int db_store;
MYSQL_RES *mysql_store_result_cnt(MYSQL *my);
void mysql_free_result_cnt(MYSQL_RES *result);
int uncompress_string(unsigned char *dst, unsigned char *src, int maxout);

// ----- letters from the database thread -----

enum { LETTER_HERE, // st: the stash is ours now
       LETTER_BUSY, // another area has it
       LETTER_BAD, // it can't be read
       LETTER_LOST, // a save with it was refused
       LETTER_TABS }; // bought tabs of an account, for member of staff cID

struct letter {
    struct letter *next;
    int type, sID, cID;
    int area; // who has it
    struct stash *st;
    char text[120];
};

static struct letter *first_letter, *last_letter;
static pthread_mutex_t letter_mutex = PTHREAD_MUTEX_INITIALIZER;

static void post(const struct letter *from) {
    struct letter *l = xmalloc(sizeof(*l), IM_DATABASE);

    if (!l) return;
    *l = *from;
    l->next = NULL;
    pthread_mutex_lock(&letter_mutex);
    if (last_letter) last_letter->next = l;
    else first_letter = l;
    last_letter = l;
    pthread_mutex_unlock(&letter_mutex);
}

#define MAXLOST 64
static int lost[MAXLOST]; // accounts, 0: none. Database thread only

int stash_is_lost(int sID) {
    int n;

    for (n = 0; n < MAXLOST && lost[n] != sID; n++);
    return n < MAXLOST;
}

static void found(int sID) {
    int n;

    for (n = 0; n < MAXLOST; n++)
        if (lost[n] == sID) lost[n] = 0;
}

void stash_lost(int sID) {
    struct letter l = {.type = LETTER_LOST, .sID = sID};
    static int next;

    if (stash_is_lost(sID)) return; // the letter is on its way
    lost[next++ % MAXLOST] = sID;
    post(&l);
}

// ----- database thread: taking a stash -----

enum { LOAD_BUSY = TRX_REFUSED + 1,
       LOAD_BAD };

struct load {
    int sID, cID; // cID: the grave keeper brings what he has for this character, 0: nobody
    struct stash *st;
    int area;
};

static int ask_rows(MYSQL_RES **res, const char *query) {
    int ret;

    if ((ret = trx_query(query)) != TRX_OK) return ret;
    if ((*res = mysql_store_result_cnt(&mysql))) return TRX_OK;
    db_store--;
    return TRX_REFUSED; // or again, if the connection is lost: db_transaction() looks
}

static int read_tabs(struct stash *st) {
    static unsigned char buf[sizeof(struct item) * STASH_SIZE];
    char query[120];
    MYSQL_RES *res;
    MYSQL_ROW row;
    struct stash_tab *tab;
    int ret, n, nr, len, version;

    snprintf(query, sizeof(query), "select tab,color,save_version,name,items from stash_tab where ID=%d", st->sID);
    if ((ret = ask_rows(&res, query)) != TRX_OK) return ret;
    while ((row = mysql_fetch_row(res))) {
        nr = atoi(row[0]);
        version = atoi(row[2]);
        memset(buf, 0, sizeof(buf));
        len = row[4] && mysql_fetch_lengths(res)[4] > 12 ? uncompress_string(buf, (unsigned char *)row[4], sizeof(buf)) : 0;
        // nothing is opened that we can't read all of: the next save would write over it
        if (version < SAVE_ITEM_VERSION || version > SAVE_VERSION || len < 1 || len % sizeof(struct item) || !(tab = stash_tab(st, nr))) {
            elog("stash %d: cannot read tab %d (version %d, %d bytes)", st->sID, nr, version, len);
            ret = LOAD_BAD;
            break;
        }
        tab->color = atoi(row[1]);
        stash_name(tab->name, row[3], STASH_NAME);
        for (n = 0; n < len / (int)sizeof(struct item); n++) {
            struct item *in = (struct item *)buf + n;

            if (!in->flags) continue;
            convert_old_item(in, version);
            stash_set(tab, n, in);
        }
    }
    mysql_free_result_cnt(res);
    return ret;
}

// 3.5 kept everything in one blob. It goes into the first tabs, and a copy of
// it into a table nobody reads, for the worst case.
static int move_old_depot(struct stash *st, const unsigned char *data) {
    static struct depot_ppd old;
    char query[120];
    int n, ret;

    memset(&old, 0, sizeof(old));
    if (uncompress_string((unsigned char *)&old, (unsigned char *)data, sizeof(old)) != sizeof(old)) {
        elog("stash %d: cannot read the old depot", st->sID);
        return LOAD_BAD;
    }
    for (n = 0; n < MAXDEPOT; n++)
        if (old.itm[n].flags) convert_old_item(old.itm + n, 1);
    if ((n = stash_from_depot(st, &old))) {
        elog("stash %d: no room for %d things of the old depot", st->sID, n);
        return LOAD_BAD;
    }

    snprintf(query, sizeof(query), "insert into depot_old (ID,moved,data) select ID,%d,data from depot where ID=%d", (int)time_now, st->sID);
    if ((ret = trx_query(query)) != TRX_OK) return ret;
    snprintf(query, sizeof(query), "update depot set data=NULL where ID=%d", st->sID);
    return trx_query(query);
}

// What the grave keeper kept for character cID goes into the stash, as far as there is room.
static int deliver_graves(struct stash *st, int cID) {
    char query[160];
    MYSQL_RES *res;
    MYSQL_ROW row;
    struct item tmp;
    int ret, tab = 0, place = 0, cnt = 0;

    snprintf(query, sizeof(query), "select ID,item,save_version from graves where cID=%d and area=0 order by ID for update", cID);
    if ((ret = ask_rows(&res, query)) != TRX_OK) return ret;
    while (ret == TRX_OK && (row = mysql_fetch_row(res))) {
        if (!row[0] || !row[1] || !row[2] || atoi(row[2]) < SAVE_ITEM_VERSION || atoi(row[2]) > SAVE_VERSION || mysql_fetch_lengths(res)[1] != sizeof(struct item)) {
            elog("stash %d: cannot read grave item %s for cID %d (version %s), kept", st->sID, row[0] ? row[0] : "?", cID, row[2] ? row[2] : "?");
            continue;
        }
        memcpy(&tmp, row[1], sizeof(tmp));
        convert_old_item(&tmp, atoi(row[2]));

        if (!(tmp.flags & IF_MONEY)) {
            if (!stash_room(st, 0, stash_usable(st) - 1, &tab, &place)) break; // the rest waits for the next login
            if (!stash_tab(st, tab)) break;
        } else if (st->gold > INT_MAX - (int)tmp.value) continue;
        snprintf(query, sizeof(query), "delete from graves where ID=%d", atoi(row[0]));
        if ((ret = trx_query(query)) != TRX_OK) break;

        if (tmp.flags & IF_MONEY) st->gold += tmp.value;
        else {
            stash_set(st->tab[tab], place, &tmp);
            st->changed |= 1ull << tab;
        }
        cnt++;
    }
    mysql_free_result_cnt(res);
    if (cnt) {
        st->graves += cnt;
        st->head = 1;
    }
    return ret;
}

// One transaction. May run again from the start, also when it worked and only the answer was lost.
static int load_stash(void *arg) {
    struct load *job = arg;
    struct stash *st;
    char query[200];
    MYSQL_RES *res;
    MYSQL_ROW row;
    unsigned char *old = NULL;
    int ret, len, area, mirror, version;

    stash_free(job->st);
    if (!(job->st = st = xcalloc(sizeof(*st), IM_DATABASE))) return TRX_REFUSED;
    st->sID = job->sID;

    snprintf(query, sizeof(query), "select data,area,mirror,cID,version,gold,tokens,graves,bought,owed from depot where ID=%d for update", job->sID);
    if ((ret = ask_rows(&res, query)) != TRX_OK) return ret;
    if (!(row = mysql_fetch_row(res))) {
        mysql_free_result_cnt(res);
        xlog("creating the stash of sID=%d", job->sID);
        snprintf(query, sizeof(query), "insert into depot (ID,area,mirror,cID,version) values (%d,%d,%d,0,%d)", job->sID, areaID, areaM, STASH_VERSION);
        if ((ret = trx_query(query)) != TRX_OK) return ret;
        return job->cID ? deliver_graves(st, job->cID) : TRX_OK;
    }

    // ours already: the answer to the last try was lost. Whoever had it here has saved it, his save came first
    job->area = area = atoi(row[1]);
    mirror = atoi(row[2]);
    version = atoi(row[4]);
    st->gold = atoi(row[5]);
    st->tokens = atoi(row[6]) + atoi(row[9]);
    st->head = version < STASH_VERSION || atoi(row[9]);
    st->graves = atoi(row[7]);
    st->bought = atoi(row[8]);
    if (area > 0 && (area != areaID || mirror != areaM)) ret = LOAD_BUSY;
    else if (version > STASH_VERSION) {
        elog("stash %d has version %d, this server knows %d", job->sID, version, STASH_VERSION);
        ret = LOAD_BAD;
    } else if (row[0] && (len = mysql_fetch_lengths(res)[0]) && (old = xmalloc(len, IM_DATABASE))) memcpy(old, row[0], len);
    mysql_free_result_cnt(res);

    if (ret == TRX_OK) {
        snprintf(query, sizeof(query), "update depot set area=%d,mirror=%d,cID=0,owed=0 where ID=%d", areaID, areaM, job->sID);
        ret = trx_query(query);
    }
    if (ret == TRX_OK) ret = read_tabs(st);
    if (ret == TRX_OK && old) ret = move_old_depot(st, old);
    if (ret == TRX_OK && job->cID) ret = deliver_graves(st, job->cID);
    if (ret == TRX_OK && (st->head || st->changed)) ret = trx_stash(st);
    if (old) xfree(old);
    return ret;
}

static void db_take(int sID, int cID) {
    struct load job = {.sID = sID, .cID = cID};
    struct letter l = {.sID = sID, .cID = cID};
    int ret;

    found(sID);
    ret = db_transaction(load_stash, &job);

    if (ret == TRX_OK) {
        job.st->head = job.st->changed = 0;
        l.type = LETTER_HERE;
        l.st = job.st;
    } else {
        stash_free(job.st);
        l.type = ret == LOAD_BUSY ? LETTER_BUSY : LETTER_BAD;
        l.area = job.area;
    }
    post(&l);
}

struct buy {
    const char *name;
    int bought, sID;
};

static int set_bought(void *arg) {
    struct buy *job = arg;
    char query[200], name[90];
    MYSQL_RES *res;
    MYSQL_ROW row;
    int ret, before = 0;

    snprintf(query, sizeof(query), "select c.sID,d.bought from chars c left join depot d on d.ID=c.sID where c.name='%s'", sql_esc(name, sizeof(name), job->name));
    if ((ret = ask_rows(&res, query)) != TRX_OK) return ret;
    job->sID = 0;
    if ((row = mysql_fetch_row(res))) {
        job->sID = atoi(row[0]);
        before = row[1] ? atoi(row[1]) : 0;
    }
    mysql_free_result_cnt(res);
    if (!job->sID) return TRX_OK;
    if (job->bought < 0) {
        job->bought = before;
        return TRX_OK;
    }
    snprintf(query, sizeof(query), "insert into depot (ID,area,mirror,cID,version,bought) values (%d,-1,-1,-1,%d,%d) on duplicate key update bought=%d", job->sID, STASH_VERSION, job->bought, job->bought);
    return trx_query(query);
}

static void db_tabs(int cID, int bought, const char *name) {
    struct buy job = {.name = name, .bought = bought};
    struct letter l = {.type = LETTER_TABS, .cID = cID};

    if (db_transaction(set_bought, &job) != TRX_OK) snprintf(l.text, sizeof(l.text), "The database did not answer.");
    else if (!job.sID) snprintf(l.text, sizeof(l.text), "There is no character named %.40s.", name);
    else {
        if (bought >= 0) l.sID = job.sID;
        snprintf(l.text, sizeof(l.text), "The account of %.40s has %d bought tabs, %d in all.", name, job.bought, STASH_FREE + job.bought);
    }
    post(&l);
}

static void give_free(int sID) {
    char query[120];

    snprintf(query, sizeof(query), "update depot set area=-1,mirror=-1,cID=-1 where ID=%d and area=%d and mirror=%d", sID, areaID, areaM);
    trx_query(query); // if this fails it stays taken until the restart, and nothing is doubled
}

void stash_db(char *opt1, char *opt2) {
    int a, b;

    if (opt1[0] == 'F') give_free(atoi(opt1 + 1));
    else if (sscanf(opt1 + 1, "%d %d", &a, &b) != 2) elog("stash: unreadable query %s", opt1);
    else if (opt1[0] == 'L') db_take(a, b);
    else if (opt1[0] == 'B') db_tabs(a, b, opt2);
}

// ----- the stashes that are here -----

enum { NONE,
       COMING,
       HERE,
       FAILED };

static struct {
    int sID, state;
    struct stash *st;
    int since, next, tries; // ticker: when it was asked for, next try (0: the database has the question)
    int cID; // the grave keeper has something for this character
    int used; // ticker
    int leaving;
} slot[MAXSTASH]; // the first is never used, 0 means none
static int top; // the last one in use

struct asked {
    stash_fn *fn;
    int len;
    unsigned char data[STASH_ASKED];
};

static struct stash_char { // by character number
    unsigned int serial; // ch[].serial this belongs to
    int expects; // the grave keeper has something for him
    int knows; // his client has a window for the stash
    int away; // another area took it while his window was open; it stays there until he does something
    struct asked *ask; // MAXASK of them
    int asks;
    struct window *win; // NULL: closed
} known[TOTAL_MAXCHARS];

struct window { // what the client was told
    unsigned int nr[STASH_TABS][STASH_SIZE];
    unsigned char head[10 + STASH_TABS * (4 + STASH_NAME)];
    int head_len;
};

static struct stash_char *entry(int cn) {
    struct stash_char *e = known + cn;

    if (e->serial != ch[cn].serial) {
        if (e->win) xfree(e->win);
        if (e->ask) xfree(e->ask);
        memset(e, 0, sizeof(*e));
        e->serial = ch[cn].serial;
    }
    return e;
}

static int is_player(int cn) {
    return cn > 0 && cn < MAXCHARS && (ch[cn].flags & CF_PLAYER) && ch[cn].ID && ch[cn].sID;
}

static int find(int sID) {
    int n;

    for (n = 1; n <= top; n++)
        if (slot[n].state != NONE && slot[n].sID == sID) return n;
    return 0;
}

static void query(int n) {
    char buf[40];

    snprintf(buf, sizeof(buf), "L%d %d", slot[n].sID, slot[n].cID);
    slot[n].next = 0;
    slot[n].tries++;
    db_stash(buf, NULL);
}

static void fetch(int n) {
    slot[n].state = COMING;
    slot[n].since = ticker;
    slot[n].tries = 0;
    query(n);
}

static int new_slot(int sID) {
    int n;

    for (n = 1; n < MAXSTASH && slot[n].state != NONE; n++);
    if (n == MAXSTASH) {
        elog("stash: no room for sID=%d", sID);
        return 0;
    }
    memset(slot + n, 0, sizeof(slot[n]));
    slot[n].sID = sID;
    top = max(top, n);
    return n;
}

static void forget(int n) {
    exchange_forget_stash(n);
    stash_free(slot[n].st);
    memset(slot + n, 0, sizeof(slot[n]));
}

struct stash *stash_peek(int cn) {
    int n = is_player(cn) ? find(ch[cn].sID) : 0;

    return n && slot[n].state == HERE ? slot[n].st : NULL;
}

struct stash *stash_get(int cn) {
    int n;

    if (!is_player(cn)) return NULL;
    if (!(n = find(ch[cn].sID))) {
        if ((n = new_slot(ch[cn].sID))) fetch(n);
        return NULL;
    }
    slot[n].used = ticker;
    if (slot[n].state == HERE) return slot[n].st;
    if (slot[n].state == FAILED && ticker >= slot[n].next) fetch(n);
    return NULL;
}

int stash_coming(int cn) {
    int n = is_player(cn) ? find(ch[cn].sID) : 0;

    return n && slot[n].state == COMING;
}

void stash_changed(struct stash *st, int tab, int cn) {
    int n = find(st->sID);

    if (tab < 0) st->head = 1;
    else st->changed |= 1ull << tab;
    if (n) {
        slot[n].used = ticker;
        exchange_stash(cn, n);
    }
}

// Writes it and gives it free, with everybody who shared something with it
static void let_go(int n) {
    slot[n].leaving = 1;
    exchange_save_stash(n);
}

void stash_save(int n) {
    if (slot[n].state != HERE) return;
    batch_stash(slot[n].st, slot[n].leaving);
    if (!slot[n].leaving) return;
    stash_free(slot[n].st);
    memset(slot + n, 0, sizeof(slot[n]));
}

int stash_leaves_with(int cn) {
    int n, co;

    if (!is_player(cn) || !(n = find(ch[cn].sID)) || slot[n].state != HERE) return 0;
    for (co = getfirst_char(); co; co = getnext_char(co))
        if (co != cn && is_player(co) && ch[co].sID == ch[cn].sID) return 0;
    slot[n].leaving = 1;
    return n;
}

void stash_shutdown(void) {
    int n;

    for (n = 1; n <= top; n++)
        if (slot[n].state == HERE) let_go(n);
}

// ----- waiting for it -----

void stash_when(int cn, stash_fn *fn, const void *data, int len) {
    struct stash_char *e;
    struct stash *st = stash_get(cn);
    struct asked *a;

    if (!is_player(cn) || len > STASH_ASKED) return;
    if (st || !stash_coming(cn)) {
        fn(cn, st, data, len);
        return;
    }
    e = entry(cn);
    if (!e->ask && !(e->ask = xcalloc(sizeof(struct asked) * MAXASK, IM_BASE))) return;
    if (e->asks == MAXASK) return;
    a = e->ask + e->asks++;
    a->fn = fn;
    a->len = len;
    if (len) memcpy(a->data, data, len);
}

static void call_back(int sID, struct stash *st) {
    struct asked todo[MAXASK];
    struct stash_char *e;
    int cn, n, cnt;

    for (cn = getfirst_char(); cn; cn = getnext_char(cn)) {
        if (!is_player(cn) || ch[cn].sID != sID) continue;
        e = entry(cn);
        if (!(cnt = e->asks)) continue;
        memcpy(todo, e->ask, sizeof(struct asked) * cnt);
        e->asks = 0;
        for (n = 0; n < cnt; n++) todo[n].fn(cn, st, todo[n].data, todo[n].len);
    }
}

static void grave_note(struct stash *st) {
    int cn;

    if (!st->graves) return;
    for (cn = getfirst_char(); cn; cn = getnext_char(cn)) {
        if (!is_player(cn) || ch[cn].sID != st->sID || !ch[cn].player) continue;
        log_char(cn, LOG_SYSTEM, 0, "The grave keeper found %d item%s on your body before it decayed and put %s in your depot.", st->graves, st->graves == 1 ? "" : "s", st->graves == 1 ? "it" : "them");
        st->graves = 0;
        stash_changed(st, -1, cn);
        return;
    }
}

void stash_expect(int cn) { entry(cn)->expects = 1; }

// The stash is fetched with what the grave keeper has for cn. If it is here
// already it has to go to the database once more: only there can it be put in
// and taken from him in one step.
static void meet_grave_keeper(int cn) {
    int n = find(ch[cn].sID);

    entry(cn)->expects = 0;
    if (n && slot[n].state == HERE) {
        let_go(n);
        n = 0;
    }
    if (!n && !(n = new_slot(ch[cn].sID))) return;
    slot[n].cID = ch[cn].ID;
    if (slot[n].state != COMING) fetch(n);
}

void stash_login(int cn) {
    struct stash_char *e = entry(cn);

    e->knows = e->away = e->asks = 0; // maybe another client than before
    stash_window_closed(cn);
    if (e->expects) meet_grave_keeper(cn);
}

static void arrived(struct letter *l) {
    int n = find(l->sID), cn;

    if (!n || slot[n].state != COMING) { // can't be: nobody else takes the slot while it is coming
        elog("stash %d came and nobody waits for it", l->sID);
        if (!n && !(n = new_slot(l->sID))) return; // stays ours until the restart, as after a crash
        if (slot[n].st) return;
    }
    slot[n].state = HERE;
    slot[n].st = l->st;
    slot[n].used = ticker;
    if (slot[n].tries > 1) tel("stashwait", "acc=%d ticks=%d tries=%d", l->sID, ticker - slot[n].since, slot[n].tries);

    for (cn = getfirst_char(); cn; cn = getnext_char(cn))
        if (is_player(cn) && ch[cn].sID == l->sID) break;
    if (!cn) { // whoever wanted it is gone
        let_go(n);
        return;
    }
    if (slot[n].cID && slot[n].cID != l->cID) { // the grave keeper's things are not in it yet
        int cID = slot[n].cID;

        let_go(n);
        if (!(n = new_slot(l->sID))) return;
        slot[n].cID = cID;
        fetch(n);
        return;
    }
    slot[n].cID = 0;
    grave_note(l->st);
    call_back(l->sID, l->st);
}

static void failed(int n) {
    int sID = slot[n].sID;

    xlog("stash %d: gave up after %d tries", sID, slot[n].tries);
    tel("stashwait", "acc=%d ticks=%d tries=%d failed=1", sID, ticker - slot[n].since, slot[n].tries);
    slot[n].state = FAILED;
    slot[n].next = ticker + PAUSE;
    slot[n].cID = 0;
    call_back(sID, NULL);
}

static void ask_areas(int sID, int area, int mirror) {
    char buf[40];

    snprintf(buf, sizeof(buf), "%10d:%4d:%4d", sID, area, mirror);
    server_chat(STASH_CHAT_RELEASE, buf);
}

// A save was refused, so the database has none of what this account did since
// the one before. Everything of it goes back to that: what moved between the
// stash and a backpack is then where it was, once.
static void undo(int sID, int n) {
    char buf[40];
    int cn, nr;

    elog("stash %d: a save was refused, back to the last one", sID);
    if (n && slot[n].state == HERE) {
        forget(n);
        snprintf(buf, sizeof(buf), "F%d", sID);
        db_stash(buf, NULL);
    }
    while (1) {
        for (cn = getfirst_char(); cn; cn = getnext_char(cn))
            if (is_player(cn) && ch[cn].sID == sID) break;
        if (!cn) break;
        dlog(cn, 0, "sent out, back to the last save");
        nr = ch[cn].player;
        if (ch[cn].x) remove_char(cn);
        release_char(cn);
        tel_leave(cn);
        destroy_char(cn);
        if (nr) player_client_exit(nr, "Your character could not be saved. Please log in again.");
    }
}

static void read_letter(struct letter *l) {
    int n = find(l->sID), cn;

    switch (l->type) {
    case LETTER_HERE:
        arrived(l);
        break;
    case LETTER_BUSY:
        if (!n || slot[n].state != COMING) break;
        if (ticker - slot[n].since > GIVE_UP) {
            failed(n);
            break;
        }
        if (slot[n].tries % CHAT_TRIES == 1) ask_areas(l->sID, areaID, areaM);
        slot[n].next = ticker + TRY_TICKS;
        break;
    case LETTER_BAD:
        if (n && slot[n].state == COMING) failed(n);
        break;
    case LETTER_LOST:
        undo(l->sID, n);
        break;
    case LETTER_TABS:
        for (cn = getfirst_char(); cn; cn = getnext_char(cn))
            if (is_player(cn) && ch[cn].ID == l->cID) log_char(cn, LOG_SYSTEM, 0, "%s", l->text);
        if (l->sID) ask_areas(l->sID, 0, 0);
        break;
    }
}

static int at_depot(int cn) {
    int in = ch[cn].con_in;

    return in && (it[in].flags & IF_DEPOT) && !it[in].drdata[0];
}

static int in_use(int sID) {
    int cn;

    for (cn = getfirst_char(); cn; cn = getnext_char(cn))
        if (is_player(cn) && ch[cn].sID == sID && at_depot(cn) && !entry(cn)->away) return 1;
    return 0;
}

void stash_tick(void) {
    struct letter *l, *next;
    int n;

    pthread_mutex_lock(&letter_mutex);
    l = first_letter;
    first_letter = last_letter = NULL;
    pthread_mutex_unlock(&letter_mutex);
    for (; l; l = next) {
        next = l->next;
        read_letter(l);
        xfree(l);
    }

    for (n = 1; n <= top; n++) {
        if (slot[n].state == COMING && slot[n].next && ticker >= slot[n].next) query(n);
        else if (slot[n].state == HERE && ticker - slot[n].used > IDLE) {
            if (in_use(slot[n].sID)) slot[n].used = ticker;
            else let_go(n);
        } else if (slot[n].state == FAILED && ticker - slot[n].next > IDLE) forget(n);
    }
}

// Somebody of this account wants it in another area
void stash_chat(char *text) {
    int sID = atoi(text), area = atoi(text + 11), mirror = atoi(text + 16), n = find(sID), cn;

    if (!n || slot[n].state != HERE || (area == areaID && mirror == areaM)) return;
    for (cn = getfirst_char(); cn && area; cn = getnext_char(cn)) {
        if (!is_player(cn) || ch[cn].sID != sID || !at_depot(cn)) continue;
        if (entry(cn)->knows) entry(cn)->away = 1;
        else ch[cn].con_in = 0; // the old window can't say that it is somewhere else
    }
    let_go(n);
}

// ----- gold -----

static void tel_gold(int cn, const char *act, int amount, const struct stash *st) {
    tel("stash", "id=%d acc=%d lvl=%d act=%s what=gold amount=%d bank=%d", ch[cn].ID, st->sID, ch[cn].level, act, amount, st->gold);
}

int stash_gold(int cn, struct stash *st, int amount) {
    if (amount > 0 && ((unsigned int)amount > ch[cn].gold || amount > INT_MAX - st->gold)) return 0;
    if (amount < 0 && (amount < -INT_MAX || -amount > st->gold || (unsigned int)-amount > INT_MAX - min(ch[cn].gold, (unsigned int)INT_MAX))) return 0;
    if (!amount) return 1;

    ch[cn].gold -= amount;
    ch[cn].flags |= CF_ITEMS;
    st->gold += amount;
    stash_changed(st, -1, cn);
    if (amount > 0) dlog(cn, 0, "deposited %.2fG, new balance %.2fG (sID=%d).", amount / 100.0, st->gold / 100.0, st->sID);
    else dlog(cn, 0, "withdrew %.2fG, balance left %.2fG (sID=%d).", -amount / 100.0, st->gold / 100.0, st->sID);
    tel_gold(cn, amount > 0 ? "in" : "out", abs(amount), st);
    return 1;
}

int stash_pay(int cn, struct stash *st, int amount) {
    if (amount < 0 || amount > st->gold) return 0;
    st->gold -= amount;
    stash_changed(st, -1, cn);
    dlog(cn, 0, "paid %.2fG from the bank, balance left %.2fG (sID=%d).", amount / 100.0, st->gold / 100.0, st->sID);
    tel_gold(cn, "pay", amount, st);
    return 1;
}

void stash_give_tokens(int sID, int cnt) {
    int n = find(sID);

    if (n && slot[n].state == HERE) {
        slot[n].st->tokens += cnt;
        slot[n].st->head = 1;
        exchange_save_stash(n); // nobody is saved with it
    } else db_stash_owed(sID, cnt); // whoever takes it next finds them
}

// ----- things -----

static void refuse(int cn, const char *text) {
    char buf[1 + 200];

    if (!entry(cn)->knows) {
        log_char(cn, LOG_SYSTEM, 0, "%s", text);
        return;
    }
    buf[0] = STASH_SV_TEXT;
    snprintf(buf + 1, sizeof(buf) - 1, "%s", text);
    ext_send(ch[cn].player, EXT_SV_STASH, buf, 1 + strlen(buf + 1));
}

static void tel_item(int cn, const char *act, const struct stash *st, int tab, int in) {
    dlog(cn, in, "%s account depot tab %d (sID=%d)", !strcmp(act, "in") ? "put into" : "took from", tab + 1, st->sID);
    if (it[in].value >= ECON_ITEM) tel("stash", "id=%d acc=%d lvl=%d act=%s what=item value=%d item=%X name=%.40s", ch[cn].ID, st->sID, ch[cn].level, act, it[in].value, it[in].ID, it[in].name);
}

// A copy of what lies there, in cn's hands but in no place yet; the place is empty then. 0: failed
static int lift(int cn, struct stash *st, int tab, int place) {
    int in = alloc_item();

    if (!in) return 0;
    it[in] = st->tab[tab]->itm[place];
    it[in].carried = cn;
    stash_set(st->tab[tab], place, NULL);
    tel_item(cn, "out", st, tab, in);
    update_fix_item(in, cn); // what the grave keeper brings comes this way, with quest items in it
    stash_changed(st, tab, cn);
    ch[cn].flags |= CF_ITEMS;
    return in;
}

// in lies there from now on. He must not carry it any more, and the number is gone
static void lay_down(int cn, struct stash *st, int tab, int place, int in) {
    exchange_got(cn, in); // whoever gave it to him a moment ago
    tel_item(cn, "in", st, tab, in);
    stash_set(st->tab[tab], place, it + in);
    free_item(in);
    stash_changed(st, tab, cn);
    ch[cn].flags |= CF_ITEMS;
}

// May in go into this tab? Says why not
static int may_put(int cn, struct stash *st, int tab, int in) {
    if (stash_accepts(it + in) == STASH_NO_ITEM) refuse(cn, "This can't be kept in the depot.");
    else if (tab >= stash_usable(st)) refuse(cn, "You can only take things out of this tab.");
    else if (stash_tab(st, tab)) return 1;
    return 0;
}

static int money_in(int cn, struct stash *st, int in) { // in: on the cursor
    int value = it[in].value;

    if (value < 1 || value > INT_MAX - st->gold) return 1;
    dlog(cn, in, "dropped into the depot");
    exchange_got(cn, in);
    ch[cn].citem = 0;
    ch[cn].gold += destroy_money_item(in);
    stash_gold(cn, st, value);
    return 1;
}

static void swap_cursor(int cn, struct stash *st, int tab, int place) {
    int in = ch[cn].citem, out = 0;

    if (in) {
        if (stash_accepts(it + in) == STASH_IS_MONEY) {
            money_in(cn, st, in);
            return;
        }
        if (!may_put(cn, st, tab, in)) return;
    }
    if (st->tab[tab] && st->tab[tab]->itm[place].flags && !(out = lift(cn, st, tab, place))) return;
    ch[cn].citem = out;
    if (in) lay_down(cn, st, tab, place, in);
}

static void to_backpack(int cn, struct stash *st, int tab, int place) {
    int n, in;

    if (!st->tab[tab] || !st->tab[tab]->itm[place].flags) return;
    for (n = 30; n < INVENTORYSIZE && ch[cn].item[n]; n++);
    if (n == INVENTORYSIZE) refuse(cn, "Your backpack is full.");
    else if ((in = lift(cn, st, tab, place))) ch[cn].item[n] = in;
}

static void from_backpack(int cn, struct stash *st, int pos, int tab, int place) {
    int in, last = tab;

    if (pos < 30 || pos >= INVENTORYSIZE || !(in = ch[cn].item[pos])) return;
    if (tab == STASH_ANY) {
        tab = 0;
        last = stash_usable(st) - 1;
    }
    if (tab >= STASH_TABS || trade_refuses(cn, in) || !may_put(cn, st, tab, in)) return;
    if (place == STASH_ANY) {
        if (!stash_room(st, tab, last, &tab, &place)) {
            refuse(cn, tab == last ? "This tab is full." : "Your depot is full.");
            return;
        }
        if (!stash_tab(st, tab)) return;
    } else if (place >= STASH_SIZE || st->tab[tab]->itm[place].flags) {
        refuse(cn, "There is something in this place already.");
        return;
    }
    ch[cn].item[pos] = 0;
    lay_down(cn, st, tab, place, in);
}

// ----- the old window: the first two tabs as one depot -----

void stash_container(int cn, int nr, int flag, int fast) {
    struct stash *st = stash_get(cn);
    int tab = nr / STASH_SIZE, place = nr % STASH_SIZE, in = ch[cn].citem;

    if (!st || nr < 0 || tab >= STASH_OLD_TABS) return;
    if (!flag) {
        if (st->tab[tab] && st->tab[tab]->itm[place].flags) look_item(cn, st->tab[tab]->itm + place, 2000 + nr);
    } else if (!fast) swap_cursor(cn, st, tab, place);
    else if (!in) to_backpack(cn, st, tab, place);
    else if (stash_accepts(it + in) == STASH_IS_MONEY) money_in(cn, st, in);
    else if (stash_room(st, 0, (entry(cn)->knows ? stash_usable(st) : STASH_OLD_TABS) - 1, &tab, &place)) swap_cursor(cn, st, tab, place);
}

// ----- the window of the client -----

static void put4(unsigned char *p, unsigned int v) {
    p[0] = v, p[1] = v >> 8, p[2] = v >> 16, p[3] = v >> 24;
}

static unsigned int get4(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24; }

static int put_text(unsigned char *p, const char *text, int size) {
    int len = strnlen(text, size);

    p[0] = len;
    memcpy(p + 1, text, len);
    return len + 1;
}

static int pack_head(unsigned char *buf, const struct stash *st) {
    static const struct stash_tab empty;
    int n, len = 10, shown = stash_shown(st);

    buf[0] = STASH_SV_HEAD;
    buf[1] = STASH_IS_HERE;
    buf[2] = STASH_SIZE;
    buf[3] = stash_usable(st);
    buf[4] = STASH_TABS;
    put4(buf + 5, st->gold);
    buf[9] = shown;
    for (n = 0; n < shown; n++) {
        const struct stash_tab *tab = st->tab[n] ? st->tab[n] : &empty;

        buf[len++] = n < stash_usable(st) ? 1 : 0;
        buf[len++] = tab->color;
        buf[len++] = stash_used(tab);
        len += put_text(buf + len, tab->name, STASH_NAME);
    }
    return len;
}

static void send_head(int cn, struct window *w, const unsigned char *head, int len) {
    if (len == w->head_len && !memcmp(head, w->head, len)) return;
    memcpy(w->head, head, len);
    w->head_len = len;
    ext_send(ch[cn].player, EXT_SV_STASH, head, len);
}

// Returns how many bytes it took
static int send_tab(int cn, struct window *w, const struct stash *st, int nr) {
    static unsigned char buf[3 + STASH_SIZE * (9 + 1 + sizeof(it[0].name) + 1 + sizeof(it[0].description))];
    const struct stash_tab *tab = st->tab[nr];
    int n, len = 3, cnt = 0;

    for (n = 0; n < STASH_SIZE; n++) {
        unsigned int now = tab ? tab->nr[n] : 0;

        if (w->nr[nr][n] == now) continue;
        w->nr[nr][n] = now;
        buf[len++] = n;
        put4(buf + len, now);
        len += 4;
        if (now) {
            put4(buf + len, tab->itm[n].sprite);
            len += 4;
            len += put_text(buf + len, tab->itm[n].name, sizeof(tab->itm[n].name));
            len += put_text(buf + len, tab->itm[n].description, sizeof(tab->itm[n].description));
        }
        cnt++;
    }
    if (!cnt) return 0;
    buf[0] = STASH_SV_ITEMS;
    buf[1] = nr;
    buf[2] = cnt;
    ext_send(ch[cn].player, EXT_SV_STASH, buf, len);
    return len;
}

int stash_window(int cn) {
    unsigned char head[sizeof(known[0].win->head)];
    struct stash_char *e = entry(cn);
    struct stash *st;
    int n, len;

    if (!e->knows) return 0;
    if (!e->win && !(e->win = xcalloc(sizeof(struct window), IM_BASE))) return 1;
    if ((st = e->away ? stash_peek(cn) : stash_get(cn))) {
        e->away = 0;
        send_head(cn, e->win, head, pack_head(head, st));
        for (n = len = 0; n < STASH_TABS && len < SEND_MAX; n++) len += send_tab(cn, e->win, st, n); // the rest in the next tick
        return 1;
    }
    // what was sent last stays as it is, only the state changes
    n = e->win->head_len;
    if (n) memcpy(head, e->win->head, n);
    else {
        memset(head, 0, n = 10);
        head[0] = STASH_SV_HEAD;
        head[2] = STASH_SIZE;
    }
    if (e->away) head[1] = STASH_IS_AWAY;
    else head[1] = stash_coming(cn) ? STASH_IS_COMING : STASH_IS_LOCKED;
    send_head(cn, e->win, head, n);
    return 1;
}

void stash_window_closed(int cn) {
    static const unsigned char closed[2] = {STASH_SV_HEAD, STASH_IS_CLOSED};
    struct stash_char *e = known + cn;

    if (!e->win || e->serial != ch[cn].serial) return; // entry() clears up after somebody else
    xfree(e->win);
    e->win = NULL;
    e->away = 0;
    if (ch[cn].player) ext_send(ch[cn].player, EXT_SV_STASH, closed, sizeof(closed));
}

// What the client asked for, now that the stash is here
static void carry_out(int cn, struct stash *st, const unsigned char *data, int len) {
    struct stash_char *e = entry(cn);
    struct stash_tab *to;
    int tab = len > 1 ? data[1] : 0, place = len > 2 ? data[2] : 0;

    if (ch[cn].con_in) check_container_item(cn);
    if (!at_depot(cn) || (ch[cn].flags & CF_DEAD)) return;
    if (!st) {
        refuse(cn, "Your depot can't be reached right now. Please try again in a moment.");
        return;
    }

    switch (data[0]) {
    case STASH_CL_CURSOR:
    case STASH_CL_TAKE:
    case STASH_CL_LOOK:
        if (len < 7 || tab >= stash_shown(st) || place >= STASH_SIZE) return;
        if (get4(data + 3) != (st->tab[tab] ? st->tab[tab]->nr[place] : 0)) { // somebody else was faster
            if (data[0] != STASH_CL_LOOK) refuse(cn, "This place has just changed.");
            if (e->win) e->win->nr[tab][place] = ~(st->tab[tab] ? st->tab[tab]->nr[place] : 0); // tell him again
            return;
        }
        if (data[0] == STASH_CL_CURSOR) swap_cursor(cn, st, tab, place);
        else if (data[0] == STASH_CL_TAKE) to_backpack(cn, st, tab, place);
        else if (len >= 9 && st->tab[tab] && st->tab[tab]->itm[place].flags) look_item(cn, st->tab[tab]->itm + place, LOOK_TEXT + (data[7] + data[8] * 256) % 1000);
        break;
    case STASH_CL_PUT:
        if (len >= 4) from_backpack(cn, st, data[1], data[2], data[3]);
        break;
    case STASH_CL_TAB:
        if (len < 3 || tab >= stash_shown(st) || !(to = stash_tab(st, tab))) return;
        to->color = data[2] < STASH_COLORS ? data[2] : 0;
        stash_name(to->name, (const char *)data + 3, len - 3);
        stash_changed(st, tab, cn);
        break;
    case STASH_CL_DEPOSIT:
    case STASH_CL_WITHDRAW:
        if (len < 5 || get4(data + 1) < 1 || get4(data + 1) > INT_MAX) return;
        if (!stash_gold(cn, st, data[0] == STASH_CL_DEPOSIT ? (int)get4(data + 1) : -(int)get4(data + 1)))
            refuse(cn, data[0] == STASH_CL_DEPOSIT ? "You do not have that much gold." : "There is not that much gold in your account.");
        break;
    case STASH_CL_SORT:
        if (len < 2 || tab >= STASH_TABS || !st->tab[tab]) return;
        stash_sort(st->tab[tab]);
        stash_changed(st, tab, cn);
        break;
    }
}

void stash_receive(int cn, const unsigned char *data, int len) {
    struct stash_char *e;

    if (len < 1 || !is_player(cn)) return;
    e = entry(cn);
    if (data[0] == STASH_CL_KNOWS) {
        e->knows = 1;
        return;
    }
    if (!e->knows || !at_depot(cn)) return;
    if (data[0] == STASH_CL_CLOSE) {
        ch[cn].con_in = 0;
        return;
    }
    e->away = 0; // he is the one who uses it now
    stash_when(cn, carry_out, data, min(len, STASH_ASKED));
}

// ----- commands -----

static void sort_all(int cn, struct stash *st, const unsigned char *data, int len) {
    int n, tab = data[0];

    if (!st) {
        log_char(cn, LOG_SYSTEM, 0, "Your depot can't be reached right now. Please try again in a moment.");
        return;
    }
    for (n = 0; n < STASH_TABS; n++) {
        if (!st->tab[n] || (tab && tab != n + 1)) continue;
        stash_sort(st->tab[n]);
        stash_changed(st, n, cn);
    }
}

void stash_sort_command(int cn, int tab) {
    unsigned char data = tab;

    if (tab < 0 || tab > STASH_TABS) return;
    stash_when(cn, sort_all, &data, 1);
}

void stash_tabs_command(int cn, char *name, int bought) {
    char buf[40];

    if (!name[0] || bought > STASH_TABS - STASH_FREE) {
        log_char(cn, LOG_SYSTEM, 0, "/stashtabs <character> [bought tabs, 0 to %d]", STASH_TABS - STASH_FREE);
        return;
    }
    if (bought >= 0) dlog(cn, 0, "sets the bought stash tabs of %s to %d", name, bought);
    snprintf(buf, sizeof(buf), "B%d %d", ch[cn].ID, bought);
    db_stash(buf, name);
}
