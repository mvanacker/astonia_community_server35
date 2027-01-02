/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The market, see market.h and docs/marketplace.md.
 *
 * Nothing may be there twice and nothing may get lost, whenever a server
 * dies. So goods and gold are always in exactly one place in the database:
 * with a character, in an offer, or waiting in the table pickup. They move
 * only in the transaction that saves the character, as a "step" of it
 * (exchange_save_market()):
 *
 * O  goods he no longer has become an offer
 * B  gold he no longer has buys goods, which wait for him in pickup, or if
 *    somebody was faster his gold waits there
 * T  what waited is his now
 *
 * What a purchase brings is handed to him a moment later with a T step. If
 * the server dies in between it still waits, and he picks it up himself.
 *
 * A row of pickup that is on its way to a character is claimed for him, so
 * it can't be handed out twice. The claim ends with the T step, or when he
 * is loaded from the database again. Whoever isn't in the game has no claim.
 *
 * The database thread never touches the game: it queues notes, and
 * market_tick() acts on them.
 */

#include <ctype.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <mysql/mysql.h>
#include <mysql/errmsg.h>
#include <mysql/mysqld_error.h>

#include "server.h"
#include "bondrule.h"
#include "chat.h"
#include "client.h"
#include "create.h"
#include "database.h"
#include "date.h"
#include "drvlib.h"
#include "earrings.h"
#include "econ.h"
#include "exchange.h"
#include "ext.h"
#include "log.h"
#include "map.h"
#include "market.h"
#include "marketrule.h"
#include "mem.h"
#include "nolimit.h"
#include "save.h"
#include "talk.h"
#include "telemetry.h"
#include "tool.h"
#include "trade.h"
#include "weaponrule.h"

#define KEEPER_DIST 10 // tiles
#define PAGE 12 // lines of a list
#define BIG_MESSAGE 10000 // bytes: from here on without the lines of bonuses. All of a tick must fit into OBUFSIZE
#define TAKE_ROWS 60 // at once
#define BUY_TICKS (15 * TICKS) // how long a purchase can take before he may try again
#define AWAY 20 // seconds between logout and login, if more it was no area change
#define TRIES 5 // for what has met a deadlock
#define KEEP_SALES (90 * 24 * 60 * 60) // seconds the history of sales is kept

const char *const market_tables[] = {
    "create table if not exists market_offer (ID int not null auto_increment, sID int not null, cID int not null, created int not null, "
    "mkey binary(16) not null, pooled tinyint not null, cat tinyint not null, slots int not null, level int not null, name varchar(40) not null, "
    "m0 int not null, v0 int not null, m1 int not null, v1 int not null, m2 int not null, v2 int not null, m3 int not null, v3 int not null, m4 int not null, v4 int not null, "
    "price int unsigned not null, amount int not null, units int not null, gross bigint not null default 0, save_version int not null, item blob not null, "
    "primary key(ID), key(mkey,price,ID), key(sID)) engine=InnoDB",
    "create table if not exists market_sale (ID int not null auto_increment, sold int not null, mkey binary(16) not null, name varchar(40) not null, amount int not null, price int unsigned not null, "
    "cut bigint not null, seller int not null, buyer int not null, buyer_cID int not null, primary key(ID), key(mkey,sold), key(sold)) engine=InnoDB",
    // general on purpose: later a mail system can use it, too
    "create table if not exists pickup (ID int not null auto_increment, sID int not null, source tinyint not null, ref int not null default 0, created int not null, text varchar(80) not null, "
    "num int not null default 0, gold bigint not null default 0, amount int not null default 0, save_version int not null default 0, item blob, "
    "claim int not null default 0, mark int unsigned not null default 0, primary key(ID), key(sID), key(claim), key(ref)) engine=InnoDB",
    NULL};

_Static_assert(MAXMOD == 5, "market_offer has a column for each bonus");

extern MYSQL mysql;
extern volatile int db_store;
int mysql_query_con(MYSQL *my, const char *query);
MYSQL_RES *mysql_store_result_cnt(MYSQL *my);
void mysql_free_result_cnt(MYSQL_RES *result);

// ----- messages for the client -----

struct wire {
    int len;
    unsigned char buf[16000];
};

static void put(struct wire *w, unsigned int v, int bytes) {
    if (w->len + bytes > (int)sizeof(w->buf)) return;
    for (; bytes > 0; bytes--, v >>= 8) w->buf[w->len++] = v & 255;
}

static void put_long(struct wire *w, long long v) {
    put(w, (unsigned int)v, 4);
    put(w, (unsigned int)(v >> 32), 4);
}

static void put_str(struct wire *w, const char *text) {
    int len = min(strlen(text), 255);

    if (w->len + 1 + len > (int)sizeof(w->buf)) return;
    w->buf[w->len++] = len;
    memcpy(w->buf + w->len, text, len);
    w->len += len;
}

static void put_key(struct wire *w, const unsigned char *key) {
    int n;

    for (n = 0; n < MARKET_KEY; n++) put(w, key[n], 1);
}

static void put_item(struct wire *w, const struct item *in) { // what it looks like and all it can
    struct market_line line[MARKET_LINES];
    int n, cnt = w->len < BIG_MESSAGE ? market_lines(line, in) : 0;

    put(w, in->sprite, 4);
    put_str(w, in->name);
    put(w, in->min_level, 1);
    put(w, market_category(in), 1);
    put(w, cnt, 1);
    for (n = 0; n < cnt; n++) {
        put(w, line[n].type, 1);
        put_str(w, line[n].text);
    }
}

// ----- notes from the database thread -----

struct waiting { // one row of pickup, claimed
    int ID, amount;
    long long gold;
    struct item unit;
};

enum {
    NOTE_SEND, // wire: to the client, the answer to a question of his
    NOTE_TELL, // code, number and text: how something went
    NOTE_PAY, // what he wants to buy costs total: let him pay
    NOTE_TAKE, // row: hand it to him. code: MARKET_DONE_BOUGHT, or 0 if he picks it up. more: and something else waits
    NOTE_SOLD, // sID, total, number, text: tell all areas
    NOTE_CUT, // total: gone from the game
    NOTE_CHAT, // text: in his chat, for staff
    NOTE_WAITS, // number, total: how many things and how much gold
};

struct note {
    struct note *next;
    int type, cID, sID;
    unsigned int serial; // of the character, ch[].serial
    int code, number, piece, more;
    long long total, cut;
    char text[160];
    unsigned char key[MARKET_KEY];
    struct item unit;
    int rows;
    struct waiting *row;
    struct wire *wire;
};

static struct note *first, **last = &first;
static pthread_mutex_t note_mutex = PTHREAD_MUTEX_INITIALIZER;

static void *need(size_t size) {
    void *p = xcalloc(size, IM_BASE);

    if (!p) {
        elog("market: memory low");
        exit(1);
    }
    return p;
}

static struct note *new_note(int type, int cID, unsigned int serial) {
    struct note *nt = need(sizeof(*nt));

    nt->type = type;
    nt->cID = cID;
    nt->serial = serial;
    return nt;
}

static void free_notes(struct note *nt) {
    struct note *next;

    for (; nt; nt = next) {
        next = nt->next;
        if (nt->row) xfree(nt->row);
        if (nt->wire) xfree(nt->wire);
        xfree(nt);
    }
}

static void post(struct note *nt) { // one or a list of them, never too many: a claim would be lost with it
    if (!nt) return;
    pthread_mutex_lock(&note_mutex);
    *last = nt;
    while (*last) last = &(*last)->next;
    pthread_mutex_unlock(&note_mutex);
}

static struct note *tell_note(int cID, unsigned int serial, int code, long long number, const char *format, ...) __attribute__((format(printf, 5, 6)));
static struct note *tell_note(int cID, unsigned int serial, int code, long long number, const char *format, ...) {
    struct note *nt = new_note(NOTE_TELL, cID, serial);
    va_list args;

    nt->code = code;
    nt->total = number;
    va_start(args, format);
    vsnprintf(nt->text, sizeof(nt->text), format, args);
    va_end(args);
    return nt;
}

#define UNREACHABLE "The market can't be reached right now."

// ----- database thread -----

#define HEXED (sizeof(struct item) * 2 + 1)

static char *hex(char *buf, const void *data, size_t size) {
    const unsigned char *p = data;
    size_t n;

    for (n = 0; n < size; n++) sprintf(buf + n * 2, "%02x", p[n]);
    buf[size * 2] = 0;
    return buf;
}

static int unhex(void *data, size_t size, const char *buf) {
    unsigned char *p = data;
    unsigned int v;
    size_t n;

    if (strlen(buf) < size * 2) return 0;
    for (n = 0; n < size; n++) {
        if (sscanf(buf + n * 2, "%2x", &v) != 1) return 0;
        p[n] = v;
    }
    return 1;
}

static int deadlock(void) {
    int err = mysql_errno(&mysql);

    return err == ER_LOCK_DEADLOCK || err == ER_LOCK_WAIT_TIMEOUT;
}

// One query outside of a transaction. res: for a select, to be freed. Returns
// the number of rows, -1 if it failed. A change that lost its connection is
// done again (mysql_query_con()), so the number can be too low then.
static int db_do(MYSQL_RES **res, const char *format, ...) __attribute__((format(printf, 2, 3)));
static int db_do(MYSQL_RES **res, const char *format, ...) {
    static char buf[4000];
    va_list args;
    int len, tries, failed;

    va_start(args, format);
    len = vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    if (len >= (int)sizeof(buf)) {
        elog("market: query too long: %.80s", buf);
        return -1;
    }
    for (tries = 0; (failed = mysql_query_con(&mysql, buf)) && deadlock() && tries < TRIES; tries++);
    if (failed) {
        elog("market: %.80s: %s (%d)", buf, mysql_error(&mysql), mysql_errno(&mysql));
        return -1;
    }
    if (!res) return mysql_affected_rows(&mysql);
    if (!(*res = mysql_store_result_cnt(&mysql))) return -1;
    return mysql_num_rows(*res);
}

// The same as part of a transaction. Anything but TRX_OK: give up and return it.
static int trx_do(MYSQL_RES **res, int *rows, const char *format, ...) __attribute__((format(printf, 3, 4)));
static int trx_do(MYSQL_RES **res, int *rows, const char *format, ...) {
    static char buf[4000];
    va_list args;
    int len, ret;

    va_start(args, format);
    len = vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    if (len >= (int)sizeof(buf)) {
        elog("market: query too long: %.80s", buf);
        return TRX_REFUSED;
    }
    if ((ret = trx_query(buf)) != TRX_OK) return ret;
    if (res) {
        if (!(*res = mysql_store_result_cnt(&mysql))) {
            db_store--;
            // a select for update can meet its deadlock here
            return deadlock() || (mysql_errno(&mysql) >= CR_MIN_ERROR && mysql_errno(&mysql) <= CR_MAX_ERROR) ? TRX_AGAIN : TRX_REFUSED;
        }
        *rows = mysql_num_rows(*res);
    } else if (rows) *rows = mysql_affected_rows(&mysql);
    return TRX_OK;
}

// the item in columns c (save_version) and c + 1 (item) of a row
static int read_item(struct item *in, MYSQL_RES *res, MYSQL_ROW row, int c) {
    unsigned long *len = mysql_fetch_lengths(res);

    memset(in, 0, sizeof(*in));
    if (!row[c] || !row[c + 1] || atoi(row[c]) < SAVE_ITEM_VERSION || atoi(row[c]) > SAVE_VERSION || len[c + 1] != sizeof(*in)) {
        elog("market: cannot read the item of row %s (version %s)", row[0] ? row[0] : "?", row[c] ? row[c] : "?");
        return 0;
    }
    memcpy(in, row[c + 1], sizeof(*in));
    in->name[sizeof(in->name) - 1] = in->description[sizeof(in->description) - 1] = 0;
    earrings_convert(in);
    weaponrule_handless(in);
    strength_convert(in);

    return 1;
}

static char *esc(char *buf, size_t size, const char *text) { // never cuts an escape in two
    return sql_esc(buf, size, text);
}

// ----- steps of a transaction -----

static struct note *pending, **pending_end = &pending; // what to tell when it is written

static void later(struct note *nt) {
    *pending_end = nt;
    pending_end = &nt->next;
}

static int insert_goods(int sID, int cID, int source, int ref, const struct item *unit, int amount, long long gold, int claim, int *ID) {
    char hexed[HEXED], name[sizeof(unit->name) * 2 + 1];
    int ret;

    ret = trx_do(NULL, NULL, "insert into pickup (sID,source,ref,created,text,gold,amount,save_version,item,claim) values (%d,%d,%d,%d,'%s',%lld,%d,%d,x'%s',%d)", sID, source, ref, (int)time(NULL), esc(name, sizeof(name), unit->name), gold, amount, SAVE_VERSION, hex(hexed, unit, sizeof(*unit)), claim ? cID : 0);
    if (ID) *ID = mysql_insert_id(&mysql);
    return ret;
}

static struct note *take_note(int cID, unsigned int serial, int code, int rows) {
    struct note *nt = new_note(NOTE_TAKE, cID, serial);

    nt->code = code;
    nt->rows = rows;
    nt->row = need(sizeof(struct waiting) * rows);
    return nt;
}

// O <cID> <serial> <sID> <price> <amount> <item>
static int step_offer(const char *step) {
    struct item unit;
    char hexed[HEXED], hexkey[MARKET_KEY * 2 + 1], name[sizeof(unit.name) * 2 + 1];
    unsigned char key[MARKET_KEY];
    unsigned int serial, price;
    int cID, sID, amount, pos, ret, offers, things, ID, full;
    struct note *nt;
    MYSQL_RES *res;

    if (sscanf(step, "O%d %u %d %u %d %n", &cID, &serial, &sID, &price, &amount, &pos) != 5 || !unhex(&unit, sizeof(unit), step + pos)) {
        elog("market: unreadable step %s", step);
        return TRX_OK; // it will never be better
    }

    // locked, so two characters of an account can't both get the last place
    if ((ret = trx_do(&res, &offers, "select ID from market_offer where sID=%d for update", sID)) != TRX_OK) return ret;
    mysql_free_result_cnt(res);
    if ((ret = trx_do(&res, &things, "select ID from pickup where sID=%d and amount>0 for update", sID)) != TRX_OK) return ret;
    mysql_free_result_cnt(res);

    if ((full = offers + things >= MARKET_PLACES)) {
        if ((ret = insert_goods(sID, cID, PICKUP_BACK, 0, &unit, amount, 0, 1, &ID)) != TRX_OK) return ret;
        later(tell_note(cID, serial, MARKET_DONE_NOT, 0, "You have %d offers and things to pick up. There is no room for more.", offers + things));
        nt = take_note(cID, serial, MARKET_DONE_BACK, 1);
        nt->row[0].ID = ID;
        nt->row[0].amount = amount;
        nt->row[0].unit = unit;
        later(nt);
        return TRX_OK;
    }

    market_key(key, &unit);
    ret = trx_do(NULL, NULL,
                 "insert into market_offer (sID,cID,created,mkey,pooled,cat,slots,level,name,m0,v0,m1,v1,m2,v2,m3,v3,m4,v4,price,amount,units,save_version,item) "
                 "values (%d,%d,%d,x'%s',%d,%d,%d,%d,'%s',%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%u,%d,%d,%d,x'%s')",
                 sID, cID, (int)time(NULL), hex(hexkey, key, sizeof(key)), market_pooled(&unit), market_category(&unit), market_slots(&unit), unit.min_level, esc(name, sizeof(name), unit.name),
                 unit.mod_index[0], unit.mod_value[0], unit.mod_index[1], unit.mod_value[1], unit.mod_index[2], unit.mod_value[2], unit.mod_index[3], unit.mod_value[3], unit.mod_index[4], unit.mod_value[4],
                 price, amount, amount, SAVE_VERSION, hex(hexed, &unit, sizeof(unit)));
    if (ret != TRX_OK) return ret;
    later(tell_note(cID, serial, MARKET_DONE_OFFERED, amount, "%d %s on offer for %u.%02uG%s.", amount, unit.name, price / 100, price % 100, amount > 1 ? " each" : ""));
    return TRX_OK;
}

// Whoever can't log in because of what he did sells nothing until he can again, see find_login()
static const char *not_locked(void) {
    static char buf[300];

    snprintf(buf, sizeof(buf), "not exists (select 1 from account where account.ID=market_offer.sID and (account.banned='Y' or account.karma>=12 or account.banned_till>%d))", (int)time(NULL));
    return buf;
}

// The offers somebody can buy, cheapest first, the oldest first if they cost the same
#define OFFER_COLUMNS "select ID,sID,price,amount,gross,name,save_version,item from market_offer"
static int which(char *buf, size_t size, int sID, int piece, const char *hexkey) {
    if (piece) return snprintf(buf, size, "where ID=%d and pooled=0 and sID<>%d and %s", piece, sID, not_locked());
    return snprintf(buf, size, "where mkey=x'%s' and pooled=1 and sID<>%d and %s order by price,ID limit %d", hexkey, sID, not_locked(), MARKET_MAX_PARTS);
}

struct found {
    struct market_offer offer[MARKET_MAX_PARTS];
    long long gross[MARKET_MAX_PARTS];
    int take[MARKET_MAX_PARTS];
    int cnt;
    struct item unit;
    char name[MARKET_MAX_PARTS][41];
};

static void read_found(struct found *f, MYSQL_RES *res) {
    MYSQL_ROW row;

    f->cnt = 0;
    while (f->cnt < MARKET_MAX_PARTS && (row = mysql_fetch_row(res))) {
        struct item unit;

        if (!read_item(&unit, res, row, 6)) continue;
        if (!f->cnt) f->unit = unit;
        f->offer[f->cnt].ID = atoi(row[0]);
        f->offer[f->cnt].account = atoi(row[1]);
        f->offer[f->cnt].price = strtoul(row[2], NULL, 10);
        f->offer[f->cnt].amount = atoi(row[3]);
        f->gross[f->cnt] = atoll(row[4]);
        snprintf(f->name[f->cnt++], sizeof(f->name[0]), "%s", row[5]);
    }
    mysql_free_result_cnt(res);
}

// What is sold of one offer: the seller's gold waits for him
static int pay_seller(const struct found *f, int n, const char *hexkey, int cID, int sID, long long *cut) {
    char name[100];
    long long sum = (long long)f->take[n] * f->offer[n].price, off = market_cut(f->gross[n] + sum) - market_cut(f->gross[n]);
    int ret, rows, account = f->offer[n].account;
    struct note *nt;

    esc(name, sizeof(name), f->name[n]);
    if (f->take[n] == f->offer[n].amount) ret = trx_do(NULL, NULL, "delete from market_offer where ID=%d", f->offer[n].ID);
    else ret = trx_do(NULL, NULL, "update market_offer set amount=amount-%d,gross=gross+%lld where ID=%d", f->take[n], sum, f->offer[n].ID);
    if (ret != TRX_OK) return ret;

    // one line for everything that is sold of an offer until he picks it up. There can be two: one was on its way to
    // him while more was sold, and came back. So only the first, or he is paid twice
    if ((ret = trx_do(NULL, &rows, "update pickup set num=num+%d,gold=gold+%lld where ref=%d and source=%d and claim=0 order by ID limit 1", f->take[n], sum - off, f->offer[n].ID, PICKUP_SALE)) != TRX_OK) return ret;
    if (!rows && (ret = trx_do(NULL, NULL, "insert into pickup (sID,source,ref,created,text,num,gold) values (%d,%d,%d,%d,'%s',%d,%lld)", account, PICKUP_SALE, f->offer[n].ID, (int)time(NULL), name, f->take[n], sum - off)) != TRX_OK) return ret;

    ret = trx_do(NULL, NULL, "insert into market_sale (sold,mkey,name,amount,price,cut,seller,buyer,buyer_cID) values (%d,x'%s','%s',%d,%u,%lld,%d,%d,%d)", (int)time(NULL), hexkey, name, f->take[n], f->offer[n].price, off, account, sID, cID);
    if (ret != TRX_OK) return ret;

    nt = new_note(NOTE_SOLD, 0, 0);
    nt->sID = account;
    nt->number = f->take[n];
    nt->total = sum - off;
    snprintf(nt->text, sizeof(nt->text), "%s", f->name[n]);
    later(nt);
    *cut += off;
    return TRX_OK;
}

// B <cID> <serial> <sID> <piece> <amount> <gold> <key> <item>: he paid so much
static int step_buy(const char *step) {
    static struct found f;
    unsigned char key[MARKET_KEY];
    char hexkey[MARKET_KEY * 2 + 1], cond[500];
    struct item unit;
    unsigned int serial;
    long long paid, total, cut = 0;
    int cID, sID, piece, amount, pos, ret, rows, n, got, ID;
    struct note *nt;
    MYSQL_RES *res;

    if (sscanf(step, "B%d %u %d %d %d %lld %32s %n", &cID, &serial, &sID, &piece, &amount, &paid, hexkey, &pos) != 7 || !unhex(&unit, sizeof(unit), step + pos)) {
        elog("market: unreadable step %s", step);
        return TRX_OK;
    }
    which(cond, sizeof(cond), sID, piece, hexkey);
    if ((ret = trx_do(&res, &rows, OFFER_COLUMNS " %s for update", cond)) != TRX_OK) return ret;
    read_found(&f, res);
    got = market_fill(f.offer, f.cnt, amount, f.take, &total);

    if (got < amount || total > paid) { // somebody was faster
        ret = trx_do(NULL, NULL, "insert into pickup (sID,source,created,text,gold,claim) values (%d,%d,%d,'Your gold back',%lld,%d)", sID, PICKUP_REFUND, (int)time(NULL), paid, cID);
        if (ret != TRX_OK) return ret;
        nt = take_note(cID, serial, MARKET_DONE_NOT, 1);
        nt->row[0].ID = mysql_insert_id(&mysql);
        nt->row[0].gold = paid;
        later(nt);
        if (got < amount) later(tell_note(cID, serial, MARKET_DONE_FEWER, got, "Somebody was faster: there are only %d left. You bought nothing.", got));
        else later(tell_note(cID, serial, MARKET_DONE_PRICE, total, "Somebody was faster: %d cost %lld.%02dG now. You bought nothing.", amount, total / 100, (int)(total % 100)));
        return TRX_OK;
    }

    market_key(key, &unit);
    hex(hexkey, key, sizeof(key)); // a piece came without
    for (n = 0; n < f.cnt; n++) {
        if (f.take[n] && (ret = pay_seller(&f, n, hexkey, cID, sID, &cut)) != TRX_OK) return ret;
    }
    if ((ret = insert_goods(sID, cID, PICKUP_BOUGHT, 0, &f.unit, amount, paid - total, 1, &ID)) != TRX_OK) return ret;

    nt = new_note(NOTE_CUT, cID, serial);
    nt->total = total;
    nt->cut = cut;
    nt->number = amount;
    nt->unit = f.unit;
    later(nt);
    nt = take_note(cID, serial, MARKET_DONE_BOUGHT, 1);
    nt->total = total;
    nt->row[0].ID = ID;
    nt->row[0].amount = amount;
    nt->row[0].gold = paid - total;
    nt->row[0].unit = f.unit;
    later(nt);
    return TRX_OK;
}

// T <cID> <row> <amount> <gold>: he has it
static int step_take(const char *step) {
    int cID, ID, amount, ret, rows;
    long long gold;

    if (sscanf(step, "T%d %d %d %lld", &cID, &ID, &amount, &gold) != 4) {
        elog("market: unreadable step %s", step);
        return TRX_OK;
    }
    ret = trx_do(NULL, &rows, "update pickup set amount=amount-%d,gold=gold-%lld,claim=0 where ID=%d and claim=%d and amount>=%d and gold>=%lld", amount, gold, ID, cID, amount, gold);
    if (ret != TRX_OK) return ret;
    if (rows != 1) elog("market: cID %d has %d things and %lld silver of row %d, which isn't there", cID, amount, gold, ID); // can't happen while he is in the game
    return trx_do(NULL, NULL, "delete from pickup where ID=%d and amount=0 and gold=0", ID);
}

int market_trx_step(const char *step) {
    switch (*step) {
    case 'O':
        return step_offer(step);
    case 'B':
        return step_buy(step);
    case 'T':
        return step_take(step);
    }
    elog("market: unknown step %s", step);
    return TRX_OK;
}

// Steps of saves that were refused: in the game they happened. So they belong
// to his next save that is written. If he is loaded again before that, they
// never happened.
static struct owed {
    struct owed *next;
    int cID;
    char step[1];
} *owed;

void market_owe(const char *step) {
    struct owed *o = need(sizeof(*o) + strlen(step)), **p;

    o->cID = atoi(step + 1);
    strcpy(o->step, step);
    for (p = &owed; *p; p = &(*p)->next); // in their order
    *p = o;
    elog("market: not written, cID %d owes %.60s", o->cID, step);
}

int market_trx_saved(int cID) {
    struct owed *o;
    int ret;

    for (o = owed; o; o = o->next) {
        if (o->cID == cID && (ret = market_trx_step(o->step)) != TRX_OK) return ret;
    }
    return TRX_OK;
}

void market_saved(int cID) {
    struct owed **p = &owed, *o;

    while ((o = *p)) {
        if (o->cID == cID) {
            *p = o->next;
            xfree(o);
        } else p = &o->next;
    }
}

void market_trx_start(void) {
    free_notes(pending);
    pending = NULL;
    pending_end = &pending;
}

void market_trx_end(int written) {
    if (written) {
        post(pending);
        pending = NULL;
    }
    market_trx_start();
}

void market_loaded(int cID) {
    market_saved(cID);
    db_do(NULL, "update pickup set claim=0 where claim=%d", cID);
}

// ----- questions -----

// A row that is on its way to nobody. Who isn't in the game has no claim, whatever the row says.
#define UNCLAIMED "(claim=0 or not exists (select 1 from chars where chars.ID=pickup.claim and chars.current_area<>0))"

struct question { // what every job starts with
    char what;
    int cID;
    unsigned int serial;
    int sID;
    const char *args;
};

static void answer(const struct question *q, struct wire *w) {
    struct note *nt = new_note(NOTE_SEND, q->cID, q->serial);

    nt->wire = w;
    post(nt);
}

static const char *const sort_by[] = {"g.nam,g.lvl,cost", "cost,g.nam", "cost desc,g.nam", "g.lvl,g.nam,cost", "g.lvl desc,g.nam,cost"};

// <number> <cat> <sort> <page> <slots> <bonus> <at least> <level from> <to> <text>
static void db_list(const struct question *q) {
    unsigned int nr, cat, sort, page, slots, bonus, least, from, to;
    char cond[1000], text[42] = "";
    struct wire *w = need(sizeof(*w));
    struct item in;
    MYSQL_RES *res;
    MYSQL_ROW row;
    int len, pos = 0, n, cnt, at;

    sscanf(q->args, "%u %u %u %u %u %u %u %u %u %n", &nr, &cat, &sort, &page, &slots, &bonus, &least, &from, &to, &pos);
    snprintf(text, sizeof(text), "%s", q->args + pos);

    len = snprintf(cond, sizeof(cond), "where level>=%u and level<=%u and %s", from, to, not_locked());
    if (cat) len += snprintf(cond + len, sizeof(cond) - len, " and cat=%u", cat);
    if (slots) len += snprintf(cond + len, sizeof(cond) - len, " and (slots&%u)<>0", slots);
    if (bonus < V_MAX) {
        for (n = 0; n < MAXMOD; n++) len += snprintf(cond + len, sizeof(cond) - len, "%s(m%d=%u and v%d>=%u)", n ? " or " : " and (", n, bonus, n, max(1, least));
        len += snprintf(cond + len, sizeof(cond) - len, ")");
    }
    if (text[0]) snprintf(cond + len, sizeof(cond) - len, " and name like '%%%s%%'", text); // letters, digits and spaces only

    put(w, MARKET_SV_LIST, 1);
    put(w, nr, 1);
    put(w, page, 1);
    at = w->len;
    put(w, 0, 2); // more, how many

    n = db_do(&res,
              "select o.ID,o.save_version,o.item,o.pooled,ifnull(g.price,g.own_price) as cost,g.amount,g.own,o.mkey from "
              "(select min(ID) as id,min(if(sID=%d,null,price)) as price,min(price) as own_price,sum(if(sID=%d,0,amount)) as amount,sum(if(sID=%d,amount,0)) as own,max(level) as lvl,max(name) as nam "
              "from market_offer %s group by if(pooled=1,hex(mkey),ID)) g join market_offer o on o.ID=g.id order by %s,g.id limit %d,%d",
              q->sID, q->sID, q->sID, cond, sort_by[min(sort, ARRAYSIZE(sort_by) - 1)], page * PAGE, PAGE + 1);
    if (n < 0) {
        post(tell_note(q->cID, q->serial, MARKET_DONE_NOT, 0, UNREACHABLE));
    } else {
        for (cnt = 0; cnt < PAGE && (row = mysql_fetch_row(res));) {
            if (!read_item(&in, res, row, 1)) continue;
            put_key(w, (unsigned char *)row[7]); // what the offers are found by
            put(w, atoi(row[3]) ? 0 : atoi(row[0]), 4);
            put(w, strtoul(row[4], NULL, 10), 4);
            put(w, min(atoll(row[5]), 0x7fffffffll), 4);
            put(w, min(atoll(row[6]), 0x7fffffffll), 4);
            put_item(w, &in);
            cnt++;
        }
        mysql_free_result_cnt(res);
        w->buf[at] = n > PAGE;
        w->buf[at + 1] = cnt;
    }
    answer(q, w);
}

// The suggested price, and what it rests on
struct worth {
    unsigned int price, cheapest, merchants;
    int from;
    long long offered, sold;
};

static int find_worth(struct worth *wo, int sID, const char *hexkey, const struct item *unit) {
    static struct market_sale sale[MARKET_SALES];
    int sales = 0;
    MYSQL_RES *res;
    MYSQL_ROW row;

    memset(wo, 0, sizeof(*wo));
    wo->merchants = unit ? market_merchants(item_price(unit)) : 0;
    // what somebody bought in a day is one line, or a lot of small purchases would push out all others
    if (db_do(&res,
              "select buyer,sum(price*amount) div sum(amount),least(sum(amount),2000000000),min(seller),max(seller) from market_sale "
              "where mkey=x'%s' and sold>%d group by buyer,sold div 86400 order by max(sold) desc limit %d",
              hexkey, (int)time(NULL) - MARKET_RECENT, MARKET_SALES) < 0) return 0;
    while (sales < ARRAYSIZE(sale) && (row = mysql_fetch_row(res))) {
        sale[sales].buyer = atoi(row[0]);
        sale[sales].price = strtoul(row[1], NULL, 10);
        sale[sales].amount = atoi(row[2]);
        sale[sales].seller[0] = atoi(row[3]);
        sale[sales].seller[1] = atoi(row[4]);
        wo->sold += sale[sales++].amount;
    }
    mysql_free_result_cnt(res);

    if (db_do(&res, "select ifnull(min(price),0),ifnull(sum(amount),0) from market_offer where mkey=x'%s' and sID<>%d and %s", hexkey, sID, not_locked()) < 0) return 0;
    if ((row = mysql_fetch_row(res))) {
        wo->cheapest = strtoul(row[0], NULL, 10);
        wo->offered = atoll(row[1]);
    }
    mysql_free_result_cnt(res);

    wo->price = market_suggest(sale, sales, item_price(unit ? unit : &(struct item){0}));
    wo->from = wo->price ? MARKET_FROM_SALES : MARKET_FROM_NOTHING;
    return 1;
}

static void put_worth(struct wire *w, const struct worth *wo) {
    put(w, wo->price, 4);
    put(w, wo->from, 1);
    put(w, wo->cheapest, 4);
    put(w, min(wo->offered, 0x7fffffffll), 4);
    put(w, min(wo->sold, 0x7fffffffll), 4);
    put(w, wo->merchants, 4);
}

// <piece> <key>: what it costs to buy one, two, a hundred
static void db_ladder(const struct question *q) {
    static struct found f;
    char hexkey[MARKET_KEY * 2 + 1] = "", cond[500];
    unsigned char key[MARKET_KEY];
    struct wire *w = need(sizeof(*w));
    struct worth wo;
    MYSQL_RES *res;
    int piece = 0, n, at;

    memset(&wo, 0, sizeof(wo));
    f.cnt = 0;
    if (sscanf(q->args, "%d %32s", &piece, hexkey) != 2 || strlen(hexkey) != MARKET_KEY * 2 || !unhex(key, sizeof(key), hexkey)) memset(key, 0, sizeof(key));
    else {
        which(cond, sizeof(cond), q->sID, piece, hexkey);
        if (db_do(&res, OFFER_COLUMNS " %s", cond) >= 0) {
            read_found(&f, res);
            find_worth(&wo, q->sID, hexkey, f.cnt ? &f.unit : NULL);
        }
    }

    put(w, MARKET_SV_LADDER, 1);
    put_key(w, key);
    put(w, piece, 4);
    put(w, f.cnt ? market_stack_most(&f.unit) : 1, 4);
    put_worth(w, &wo);
    at = w->len;
    put(w, 0, 1);
    for (n = 0; n < f.cnt; n++) {
        if (n && f.offer[n].price == f.offer[n - 1].price) { // in one step
            int pos = w->len - 4;
            unsigned int sum = w->buf[pos] | w->buf[pos + 1] << 8 | w->buf[pos + 2] << 16 | (unsigned int)w->buf[pos + 3] << 24;

            w->len = pos;
            put(w, sum + f.offer[n].amount, 4);
            continue;
        }
        put(w, f.offer[n].price, 4);
        put(w, f.offer[n].amount, 4);
        w->buf[at]++;
    }
    answer(q, w);
}

// <slot> <serial of the item> <units he has>, opt2: the item
static void db_quote(const struct question *q, const char *item) {
    char hexkey[MARKET_KEY * 2 + 1];
    unsigned char key[MARKET_KEY];
    struct wire *w = need(sizeof(*w));
    struct worth wo;
    struct item unit;
    int slot = 0, units = 0, places = -1;
    unsigned int serial = 0;
    MYSQL_RES *res;
    MYSQL_ROW row;

    sscanf(q->args, "%d %u %d", &slot, &serial, &units);
    if (!unhex(&unit, sizeof(unit), item)) memset(&unit, 0, sizeof(unit));
    market_key(key, &unit);
    if (!find_worth(&wo, q->sID, hex(hexkey, key, sizeof(key)), &unit)) post(tell_note(q->cID, q->serial, MARKET_DONE_NOT, 0, UNREACHABLE));
    if (db_do(&res, "select (select count(*) from market_offer where sID=%d)+(select count(*) from pickup where sID=%d and amount>0)", q->sID, q->sID) >= 0) {
        if ((row = mysql_fetch_row(res)) && row[0]) places = atoi(row[0]);
        mysql_free_result_cnt(res);
    }

    put(w, MARKET_SV_QUOTE, 1);
    put(w, slot, 1);
    put(w, serial, 4);
    put(w, MARKET_OK, 1);
    put(w, units, 4);
    put(w, places < 0 ? 0 : max(0, MARKET_PLACES - places), 1);
    put_worth(w, &wo);
    put_item(w, &unit);
    answer(q, w);
}

// his offers and what waits for him
static void db_mine(const struct question *q) {
    struct wire *w = need(sizeof(*w));
    struct item in;
    MYSQL_RES *res;
    MYSQL_ROW row;
    int at, cnt, now = time(NULL);

    put(w, MARKET_SV_MINE, 1);
    at = w->len;
    put(w, 0, 1);
    if (db_do(&res, "select ID,save_version,item,price,amount,units from market_offer where sID=%d order by ID desc limit %d", q->sID, MARKET_PLACES) >= 0) {
        while ((row = mysql_fetch_row(res))) {
            if (!read_item(&in, res, row, 1)) continue;
            put(w, atoi(row[0]), 4);
            put(w, strtoul(row[3], NULL, 10), 4);
            put(w, atoi(row[4]), 4);
            put(w, atoi(row[5]), 4);
            put_item(w, &in);
            w->buf[at]++;
        }
        mysql_free_result_cnt(res);
    } else post(tell_note(q->cID, q->serial, MARKET_DONE_NOT, 0, UNREACHABLE));

    at = w->len;
    put(w, 0, 2); // how many, and is there more
    cnt = db_do(&res, "select ID,source,text,num,gold,amount,created,save_version,item from pickup where sID=%d and " UNCLAIMED " order by ID limit %d", q->sID, TAKE_ROWS + 1);
    if (cnt >= 0) {
        while (w->buf[at] < TAKE_ROWS && (row = mysql_fetch_row(res))) {
            put(w, atoi(row[0]), 4);
            put(w, atoi(row[1]), 1);
            put_str(w, row[2]);
            put(w, atoi(row[3]), 4);
            put_long(w, atoll(row[4]));
            put(w, atoi(row[5]), 4);
            put(w, max(0, now - atoi(row[6])), 4);
            put(w, atoi(row[5]) && read_item(&in, res, row, 7) ? in.sprite : 0, 4);
            w->buf[at]++;
        }
        mysql_free_result_cnt(res);
        w->buf[at + 1] = cnt > TAKE_ROWS;
    }
    answer(q, w);
}

// <tell>
static void db_waits(const struct question *q) {
    struct note *nt;
    MYSQL_RES *res;
    MYSQL_ROW row;

    if (db_do(&res, "select count(*),ifnull(sum(gold),0),ifnull(sum(amount>0),0) from pickup where sID=%d and " UNCLAIMED, q->sID) < 0) return;
    if ((row = mysql_fetch_row(res))) {
        nt = new_note(NOTE_WAITS, q->cID, q->serial);
        nt->code = atoi(q->args);
        nt->rows = 0;
        nt->total = atoll(row[1]);
        nt->number = atoi(row[2]);
        post(nt);
    }
    mysql_free_result_cnt(res);
}

// <piece> <amount> <total he agreed to> <key>: would it work? He hasn't paid yet.
static void db_check(const struct question *q) {
    static struct found f;
    char hexkey[MARKET_KEY * 2 + 1] = "", cond[500];
    struct note *nt;
    MYSQL_RES *res;
    long long agreed = 0, total;
    int piece = 0, amount = 0, got;

    if (sscanf(q->args, "%d %d %lld %32s", &piece, &amount, &agreed, hexkey) != 4 || amount < 1) {
        post(tell_note(q->cID, q->serial, MARKET_DONE_NOT, 0, "How many?"));
        return;
    }
    which(cond, sizeof(cond), q->sID, piece, hexkey);
    if (db_do(&res, OFFER_COLUMNS " %s", cond) < 0) {
        post(tell_note(q->cID, q->serial, MARKET_DONE_NOT, 0, UNREACHABLE));
        return;
    }
    read_found(&f, res);
    got = market_fill(f.offer, f.cnt, amount, f.take, &total);
    if (got < amount) {
        if (got) post(tell_note(q->cID, q->serial, MARKET_DONE_FEWER, got, "You can get only %d right now.", got));
        else post(tell_note(q->cID, q->serial, MARKET_DONE_FEWER, 0, "It is sold already."));
        return;
    }
    if (total > agreed) {
        post(tell_note(q->cID, q->serial, MARKET_DONE_PRICE, total, "The price went up: %d cost %lld.%02dG now.", amount, total / 100, (int)(total % 100)));
        return;
    }
    nt = new_note(NOTE_PAY, q->cID, q->serial);
    nt->number = amount;
    nt->piece = piece;
    nt->total = total;
    nt->unit = f.unit;
    unhex(nt->key, sizeof(nt->key), hexkey);
    post(nt);
}

static struct note *chat_note(const struct question *q, const char *format, ...) __attribute__((format(printf, 2, 3)));
static struct note *chat_note(const struct question *q, const char *format, ...) {
    struct note *nt = new_note(NOTE_CHAT, q->cID, q->serial);
    va_list args;

    va_start(args, format);
    vsnprintf(nt->text, sizeof(nt->text), format, args);
    va_end(args);
    return nt;
}

// <offer>: what is left of it waits for him. staff: whoever it belongs to
static void db_back(const struct question *q, int staff) {
    struct item unit = {0};
    char whose[40] = "";
    MYSQL_RES *res;
    MYSQL_ROW row;
    int ID = atoi(q->args), ret, rows, amount = 0, sID = 0, tries, unsure = 0;

    if (!staff) snprintf(whose, sizeof(whose), " and sID=%d", q->sID);
    for (tries = 0; tries < TRIES; tries++) {
        if ((ret = trx_query("start transaction")) == TRX_OK) ret = trx_do(&res, &rows, "select ID,amount,save_version,item,sID from market_offer where ID=%d%s for update", ID, whose);
        if (ret == TRX_OK && !(row = mysql_fetch_row(res))) {
            mysql_free_result_cnt(res);
            rows = 0; // the answer to the commit was lost: did it work?
            if (unsure && (ret = trx_do(&res, &rows, "select amount from pickup where ref=%d and source=%d and sID=%d", ID, PICKUP_BACK, sID)) == TRX_OK) mysql_free_result_cnt(res);
            mysql_query_con(&mysql, "rollback");
            if (ret == TRX_AGAIN) continue;
            if (ret != TRX_OK) break;
            if (rows) goto done;
            if (staff) post(chat_note(q, "There is no offer %d.", ID));
            else post(tell_note(q->cID, q->serial, MARKET_DONE_NOT, 0, "That is sold or taken back already."));
            return;
        }
        if (ret == TRX_OK) {
            if (!read_item(&unit, res, row, 2)) ret = TRX_REFUSED;
            amount = atoi(row[1]);
            sID = atoi(row[4]);
            mysql_free_result_cnt(res);
        }
        if (ret == TRX_OK) ret = insert_goods(sID, q->cID, PICKUP_BACK, ID, &unit, amount, 0, 0, NULL);
        if (ret == TRX_OK) ret = trx_do(NULL, NULL, "delete from market_offer where ID=%d", ID);
        if (ret == TRX_OK) {
            if ((ret = trx_query("commit")) == TRX_OK) goto done;
            unsure = 1;
        }
        mysql_query_con(&mysql, "rollback"); // which connects again, if need be
        if (ret == TRX_REFUSED) break;
    }
    if (staff) post(chat_note(q, UNREACHABLE));
    else post(tell_note(q->cID, q->serial, MARKET_DONE_NOT, 0, UNREACHABLE));
    return;

done:
    if (staff) {
        post(chat_note(q, "Offer %d is gone from the market: %d %s. The goods wait for their owner (account %d).", ID, amount, unit.name, sID));
        xlog("market: cID %d of the staff removed offer %d of account %d (%d %s)", q->cID, ID, sID, amount, unit.name);
    } else post(tell_note(q->cID, q->serial, MARKET_DONE_BACK, amount, "%d %s taken back. Pick %s up when you like.", amount, unit.name, amount > 1 ? "them" : "it"));
}

// <name>: what the account of a character offers, for staff
static void db_offers_of(const struct question *q) {
    MYSQL_RES *res;
    MYSQL_ROW row;
    int cnt;

    cnt = db_do(&res, "select market_offer.ID,market_offer.name,amount,price,%s from market_offer join chars on chars.sID=market_offer.sID where chars.name='%s' order by market_offer.ID limit %d", not_locked(), q->args, MARKET_PLACES);
    if (cnt < 1) post(chat_note(q, "%s", cnt ? UNREACHABLE : "No such offers."));
    if (cnt < 0) return;
    while ((row = mysql_fetch_row(res))) {
        unsigned int price = strtoul(row[3], NULL, 10);

        post(chat_note(q, "Offer %s: %s %s for %u.%02uG each%s", row[0], row[2], row[1], price / 100, price % 100, atoi(row[4]) ? "" : " (account locked, not shown)"));
    }
    mysql_free_result_cnt(res);
}

// Claimed, and then the database couldn't say what: nobody gets these, so they must be free again
static struct stuck {
    struct stuck *next;
    int cID;
    unsigned int mark;
} *stuck;

static void free_stuck(void) {
    struct stuck *s;

    while ((s = stuck) && db_do(NULL, "update pickup set claim=0 where claim=%d and mark=%u", s->cID, s->mark) >= 0) {
        stuck = s->next;
        xfree(s);
    }
}

// <row, or 0 for all>
static void db_take(const struct question *q) {
    static unsigned int mark;
    struct note *nt;
    MYSQL_RES *res;
    MYSQL_ROW row;
    int ID = atoi(q->args), claimed, cnt, n = 0;

    if (!mark) mark = time(NULL);
    mark++;
    claimed = db_do(NULL,
                    "update pickup set claim=%d,mark=%u where sID=%d and (%d=0 or ID=%d) and " UNCLAIMED " order by ID limit %d",
                    q->cID, mark, q->sID, ID, ID, TAKE_ROWS);
    // whatever the answer was: with a lost connection it can say 0 and have claimed them
    if ((cnt = db_do(&res, "select ID,save_version,item,amount,gold from pickup where claim=%d and mark=%u order by ID", q->cID, mark)) < 0) {
        struct stuck *s = need(sizeof(*s));

        s->cID = q->cID;
        s->mark = mark;
        s->next = stuck;
        stuck = s;
        free_stuck();
        post(tell_note(q->cID, q->serial, MARKET_DONE_NOT, 0, UNREACHABLE));
        return;
    }
    if (!cnt) {
        mysql_free_result_cnt(res);
        post(tell_note(q->cID, q->serial, MARKET_DONE_NOT, 0, "%s", claimed < 0 ? UNREACHABLE : "Nothing waits for you."));
        return;
    }
    nt = take_note(q->cID, q->serial, MARKET_DONE_TAKEN, cnt);
    while (n < cnt && (row = mysql_fetch_row(res))) {
        struct waiting *wa = nt->row + n;

        wa->ID = atoi(row[0]);
        wa->amount = atoi(row[3]);
        wa->gold = atoll(row[4]);
        if (wa->amount && !read_item(&wa->unit, res, row, 1)) wa->amount = 0; // stays in the table
        n++;
    }
    mysql_free_result_cnt(res);
    nt->rows = n;
    nt->more = cnt == TAKE_ROWS;
    post(nt);
}

// Stones and orbs that were offered before the switch of docs/skill-limit.md
// are what new ones are now, and alike with them. Every area server does it
// when it starts, doing it twice changes nothing.
static void db_convert(void) {
    unsigned char key[MARKET_KEY];
    char hexed[HEXED], hexkey[MARKET_KEY * 2 + 1];
    struct item in;
    MYSQL_RES *res;
    MYSQL_ROW row;
    int cnt = 0;

    if (!nolimit_on || db_do(&res, "select ID,save_version,item,mkey from market_offer where cat in (%d,%d)", MARKET_MATERIALS, MARKET_ORBS) < 0) return;
    while ((row = mysql_fetch_row(res))) {
        if (!read_item(&in, res, row, 1)) continue;
        market_key(key, &in);
        if (!memcmp(key, row[3], sizeof(key))) continue;
        if (db_do(NULL, "update market_offer set mkey=x'%s',item=x'%s',save_version=%d where ID=%d", hex(hexkey, key, sizeof(key)), hex(hexed, &in, sizeof(in)), SAVE_VERSION, atoi(row[0])) > 0) cnt++;
    }
    mysql_free_result_cnt(res);
    if (cnt) xlog("market: converted %d offers of stones and orbs", cnt);
}

void market_db(const char *opt1, const char *opt2) {
    struct question q;
    int pos = 0;

    if (!opt1 || sscanf(opt1, "%c%d %u %d %n", &q.what, &q.cID, &q.serial, &q.sID, &pos) != 4) return;
    q.args = opt1 + pos;
    free_stuck();

    switch (q.what) {
    case 'L':
        db_list(&q);
        break;
    case 'P':
        db_ladder(&q);
        break;
    case 'Q':
        db_quote(&q, opt2 ? opt2 : "");
        break;
    case 'M':
        db_mine(&q);
        break;
    case 'N':
        db_waits(&q);
        break;
    case 'C':
        db_check(&q);
        break;
    case 'K':
        db_back(&q, 0);
        break;
    case 'R':
        db_back(&q, 1);
        break;
    case 'O':
        db_offers_of(&q);
        break;
    case 'T':
        db_take(&q);
        break;
    case 'F': // there was no room for it
        db_do(NULL, "update pickup set claim=0 where ID=%d and claim=%d", atoi(q.args), q.cID);
        break;
    case 'D': // once, when the server starts
        db_do(NULL, "delete from market_sale where sold<%d", (int)time(NULL) - KEEP_SALES);
        db_convert();
        break;
    }
}

// ----- game thread -----

enum { VIEW_LIST,
       VIEW_LADDER,
       VIEW_QUOTE,
       VIEW_MINE,
       VIEWS }; // questions whose answer can be long

struct market_char { // by character number
    unsigned int serial; // ch[].serial this belongs to
    int window; // his client has one
    int keeper; // who he talks to, and is that still the same
    unsigned int keeper_serial;
    int looked; // asked what waits for him since he came
    int buying; // ticker until which he waits for a purchase
    int asked; // ticker until which he waits for the answer to a question
    int next_act, next_look;
    unsigned char want_len[VIEWS], want[VIEWS][EXT_CL_MAX + 1]; // only the last one of each kind counts
};
static struct market_char known[TOTAL_MAXCHARS];

static struct market_char *entry(int cn) {
    struct market_char *e = known + cn;

    if (e->serial != ch[cn].serial) {
        memset(e, 0, sizeof(*e));
        e->serial = ch[cn].serial;
    }
    return e;
}

static void queue(char what, int cn, const char *opt2, const char *format, ...) __attribute__((format(printf, 4, 5)));
static void queue(char what, int cn, const char *opt2, const char *format, ...) {
    char buf[400];
    va_list args;
    int len = snprintf(buf, sizeof(buf), "%c%d %u %d ", what, ch[cn].ID, ch[cn].serial, ch[cn].sID);

    va_start(args, format);
    vsnprintf(buf + len, sizeof(buf) - len, format, args);
    va_end(args);
    if (!db_market(buf, (char *)opt2)) elog("market: could not queue '%s'", buf);
}

static void send_wire(int cn, const struct wire *w) { ext_send(ch[cn].player, EXT_SV_MARKET, w->buf, w->len); }

// how something went. In the chat, too, if the client has no window
static void result(int cn, int code, long long number, const char *text) {
    struct wire w = {0};

    if (!entry(cn)->window) {
        log_char(cn, LOG_SYSTEM, 0, "%s", text);
        return;
    }
    put(&w, MARKET_SV_RESULT, 1);
    put(&w, code, 1);
    put_long(&w, number);
    put_str(&w, text);
    send_wire(cn, &w);
}

static const char *gold_text(char *buf, size_t size, long long silver) {
    if (silver % 100) snprintf(buf, size, "%lld.%02dG", silver / 100, (int)(silver % 100));
    else snprintf(buf, size, "%lldG", silver / 100);
    return buf;
}

static int find_player(int cID, unsigned int serial) {
    const int *list;
    int n, cnt = exchange_players(&list);

    for (n = 0; n < cnt; n++) {
        if (ch[list[n]].ID == cID && ch[list[n]].serial == serial && (ch[list[n]].flags & CF_PLAYER)) return list[n];
    }
    return 0;
}

static int keeper_near(int cn) {
    struct market_char *e = entry(cn);
    int co = e->keeper;

    return co && ch[co].flags && ch[co].serial == e->keeper_serial && !(ch[cn].flags & CF_DEAD) && char_dist(cn, co) <= KEEPER_DIST;
}

// ----- goods in the backpack -----

// What is on offer in the trade window is locked there: not sold, and no stack to fill up
static int accepts(int cn, int in) {
    int code = market_accepts(it + in);

    return code == MARKET_OK && trade_locked(cn, in) ? MARKET_TRADED : code;
}

static int alike(int cn, int in, const unsigned char *key) {
    unsigned char other[MARKET_KEY];

    if (!in || accepts(cn, in) != MARKET_OK) return 0;
    market_key(other, it + in);
    return !memcmp(key, other, MARKET_KEY);
}

// An item that stays where it is has n units now
static void set_units(int in, const struct item *unit, int n) {
    struct item tmp;

    market_stack(&tmp, unit, n);
    tmp.carried = it[in].carried;
    tmp.contained = it[in].contained;
    tmp.serial = it[in].serial;
    tmp.next = it[in].next;
    it[in] = tmp;
}

static long long room_for(int cn, const struct item *unit) {
    unsigned char key[MARKET_KEY];
    long long room = 0;
    int n, in, most = market_stack_most(unit);

    market_key(key, unit);
    for (n = 30; n < INVENTORYSIZE; n++) {
        if (!(in = ch[cn].item[n])) room += most;
        else if (market_stacks(unit) && it[in].driver == unit->driver && alike(cn, in, key)) room += most - market_units(it + in);
    }
    return room;
}

// Returns how many he could take
static int give_goods(int cn, const struct item *unit, int amount) {
    unsigned char key[MARKET_KEY];
    int n, in, part, left = amount, most = market_stack_most(unit);

    market_key(key, unit);
    for (n = 30; n < INVENTORYSIZE && left && market_stacks(unit); n++) {
        if (!(in = ch[cn].item[n]) || it[in].driver != unit->driver || !alike(cn, in, key)) continue;
        if ((part = min(left, most - market_units(it + in))) < 1) continue;
        set_units(in, unit, market_units(it + in) + part);
        left -= part;
    }
    for (n = 30; n < INVENTORYSIZE && left; n++) {
        if (ch[cn].item[n]) continue;
        if (!(in = alloc_item())) break;
        part = min(left, most);
        market_stack(it + in, unit, part);
        it[in].flags |= IF_USED;
        it[in].serial = serin++;
        it[in].carried = cn;
        ch[cn].item[n] = in;
        left -= part;
    }
    if (left < amount) {
        ch[cn].flags |= CF_ITEMS;
        update_char(cn);
        dlog(cn, 0, "market: got %d %s", amount - left, unit->name);
    }
    return amount - left;
}

static int units_of(int cn, int slot, const struct item *unit) {
    unsigned char key[MARKET_KEY];
    long long sum = 0;
    int n;

    if (!market_pooled(unit)) return 1;
    market_key(key, unit);
    for (n = 30; n < INVENTORYSIZE; n++) {
        if (n == slot || alike(cn, ch[cn].item[n], key)) sum += market_units(it + ch[cn].item[n]);
    }
    return min(sum, MARKET_MAX_UNITS);
}

// slot first, then whatever else is alike. There are enough, units_of() says so
static void remove_goods(int cn, int slot, const struct item *unit, int left) {
    unsigned char key[MARKET_KEY];
    int n, i, in, has;

    market_key(key, unit);
    for (i = 29; i < INVENTORYSIZE && left; i++) {
        n = i == 29 ? slot : i;
        if (!(in = ch[cn].item[n]) || (n != slot && !alike(cn, in, key))) continue;
        has = market_units(it + in);
        if (has > left) {
            set_units(in, unit, has - left);
            left = 0;
        } else {
            dlog(cn, in, "market: put up for sale");
            remove_item_char(in);
            destroy_item(in);
            left -= has;
        }
    }
    ch[cn].flags |= CF_ITEMS;
    update_char(cn);
}

// ----- acting on notes -----

static void hand_over(int cn, struct note *nt) {
    char (*text)[80] = need(sizeof(*text) * nt->rows), gold[40], msg[200];
    const char **step = need(sizeof(*step) * nt->rows), *name = "";
    long long silver = 0, all = 0;
    int n, steps = 0, got, things = 0, missing = 0;

    for (n = 0; n < nt->rows; n++) {
        struct waiting *wa = nt->row + n;
        long long part = min(wa->gold, max(0ll, (long long)MARKET_MAX_PURSE - ch[cn].gold));

        got = 0;
        if (ch[cn].flags & CF_DEAD) part = 0;
        else if (wa->amount) got = give_goods(cn, &wa->unit, wa->amount);
        if (got) name = wa->unit.name;
        ch[cn].gold += part;
        silver += part;
        things += got;
        all += (long long)wa->amount;
        if (got < wa->amount || part < wa->gold) missing = 1;
        if (!got && !part) queue('F', cn, NULL, "%d", wa->ID);
        else {
            snprintf(text[steps], sizeof(text[0]), "T%d %d %d %lld", ch[cn].ID, wa->ID, got, part);
            step[steps] = text[steps];
            steps++;
        }
    }
    if (silver) {
        ch[cn].flags |= CF_ITEMS;
        dlog(cn, 0, "market: got %lld silver", silver);
    }
    if (steps) exchange_save_market(cn, step, steps);

    gold_text(gold, sizeof(gold), silver);
    if (nt->code == MARKET_DONE_BOUGHT) {
        snprintf(msg, sizeof(msg), "You bought %lld %s for %s.%s", all, nt->row[0].unit.name, gold_text(gold, sizeof(gold), nt->total), missing ? " Not all of it found room: the rest waits for you to pick it up." : "");
        result(cn, MARKET_DONE_BOUGHT, nt->total, msg);
    } else if (nt->code == MARKET_DONE_TAKEN) {
        if (!silver && !things) snprintf(msg, sizeof(msg), "You can't carry that.");
        else {
            snprintf(msg, sizeof(msg), "You pick up %s", silver ? gold : "");
            if (things) snprintf(msg + strlen(msg), sizeof(msg) - strlen(msg), "%s%d %s", silver ? " and " : "", things, steps == 1 || things == 1 ? name : "things");
            snprintf(msg + strlen(msg), sizeof(msg) - strlen(msg), ".%s%s", missing ? " You can't carry the rest." : "", nt->more ? " There is more." : "");
        }
        result(cn, silver || things ? MARKET_DONE_TAKEN : MARKET_DONE_NOT, silver, msg);
        if (silver || things) tel("marketpickup", "id=%d lvl=%d gold=%lld things=%d rows=%d", ch[cn].ID, ch[cn].level, silver, things, steps);
    }
    if (nt->code == MARKET_DONE_TAKEN || missing) queue('N', cn, NULL, "0");
    xfree(text);
    xfree(step);
}

// He agreed, and a moment ago it was to be had at that price
static void pay(int cn, const struct note *nt) {
    char step[HEXED + MARKET_KEY * 2 + 120], hexkey[MARKET_KEY * 2 + 1], hexed[HEXED];
    const char *steps[1] = {step};

    if (ch[cn].flags & CF_DEAD) return;
    if (ch[cn].gold < nt->total) {
        result(cn, MARKET_DONE_NOT, 0, "You don't carry that much gold.");
        return;
    }
    if (ch[cn].gold - min(ch[cn].gold, trade_gold_offered(cn)) < nt->total) {
        result(cn, MARKET_DONE_NOT, 0, "Some of your gold is on offer in your trade. The rest isn't enough.");
        return;
    }
    if (room_for(cn, &nt->unit) < nt->number) {
        result(cn, MARKET_DONE_NOT, 0, "There is not enough room in your backpack.");
        return;
    }
    ch[cn].gold -= nt->total;
    ch[cn].flags |= CF_ITEMS;
    dlog(cn, 0, "market: paid %lld silver for %d %s", nt->total, nt->number, nt->unit.name);
    snprintf(step, sizeof(step), "B%d %u %d %d %d %lld %s %s", ch[cn].ID, ch[cn].serial, ch[cn].sID, nt->piece, nt->number, nt->total, hex(hexkey, nt->key, sizeof(nt->key)), hex(hexed, &nt->unit, sizeof(nt->unit)));
    entry(cn)->buying = ticker + BUY_TICKS;
    exchange_save_market(cn, steps, 1);
}

static void act_on(struct note *nt) {
    char text[200], gold[40];
    struct market_char *e;
    int cn, n;

    if (nt->type == NOTE_SOLD) {
        snprintf(text, sizeof(text), "%d %lld %d %s", nt->sID, nt->total, nt->number, nt->text);
        server_chat(MARKET_CHAT_SOLD, text);
        return;
    }
    cn = find_player(nt->cID, nt->serial);
    if (nt->type == NOTE_CUT) { // also if the buyer is gone
        econ_gold(cn, ECON_MARKET, -(int)min(nt->cut, MARKET_MAX_PURSE));
        snprintf(text, sizeof(text), "%s", nt->unit.name);
        for (n = 0; text[n]; n++)
            if (text[n] == ' ') text[n] = '_';
        tel("marketsale", "id=%d lvl=%d units=%d total=%lld cut=%lld item=%s need=%d", nt->cID, cn ? (int)ch[cn].level : 0, nt->number, nt->total, nt->cut, text, nt->unit.min_level);
        return;
    }
    if (!cn) return; // his claims end when he is loaded again
    e = entry(cn);

    switch (nt->type) {
    case NOTE_SEND:
        e->asked = 0;
        if (e->window && e->keeper) send_wire(cn, nt->wire);
        break;
    case NOTE_TELL:
        if (nt->code == MARKET_DONE_PRICE || nt->code == MARKET_DONE_FEWER || nt->code == MARKET_DONE_NOT) e->buying = 0;
        result(cn, nt->code, nt->total, nt->text);
        if (nt->code == MARKET_DONE_BACK) queue('N', cn, NULL, "0");
        break;
    case NOTE_PAY:
        e->buying = 0;
        pay(cn, nt);
        break;
    case NOTE_TAKE:
        if (nt->code != MARKET_DONE_TAKEN) e->buying = 0;
        hand_over(cn, nt);
        break;
    case NOTE_CHAT:
        log_char(cn, LOG_SYSTEM, 0, "%s", nt->text);
        break;
    case NOTE_WAITS:
        if (e->window) {
            struct wire w = {0};

            put(&w, MARKET_SV_WAITS, 1);
            put_long(&w, nt->total);
            put(&w, min(nt->number, 65535), 2);
            send_wire(cn, &w);
        }
        if (nt->code && (nt->total || nt->number)) {
            if (nt->number) snprintf(text, sizeof(text), "%d %s", nt->number, nt->number == 1 ? "thing" : "things");
            log_char(cn, LOG_SYSTEM, 0, "\260c2At the market %s%s%s %s for you.", nt->total ? gold_text(gold, sizeof(gold), nt->total) : "", nt->total && nt->number ? " and " : "", nt->number ? text : "", nt->number > 1 || (nt->total && nt->number) ? "wait" : "waits");
        } else if (nt->code == 2) log_char(cn, LOG_SYSTEM, 0, "Nothing waits for you at the market.");
        break;
    }
}

// What he asked last, one at a time: all answers of a tick must fit into his buffer
static void ask(int cn, struct market_char *e) {
    static int turn;
    const unsigned char *d;
    char hexkey[MARKET_KEY * 2 + 1], hexed[HEXED], text[41];
    struct item unit;
    int i, n, in, slot, code, len;

    if (ticker < e->asked) return;
    for (i = 0; i < VIEWS && !e->want_len[(turn + i) % VIEWS]; i++);
    if (i == VIEWS) return;
    i = (turn + i) % VIEWS;
    turn = (i + 1) % VIEWS;
    d = e->want[i];
    len = e->want_len[i];
    e->want_len[i] = 0;
    e->asked = ticker + BUY_TICKS;

    switch (i) {
    case VIEW_LIST:
        for (n = 0; n < (int)sizeof(text) - 1 && 13 + n < len && n < d[12]; n++) text[n] = isalnum(d[13 + n]) || d[13 + n] == '+' ? d[13 + n] : ' ';
        text[n] = 0;
        queue('L', cn, NULL, "%u %u %u %u %u %u %u %u %u %s", d[1], d[2], d[3], d[4], d[5] | d[6] << 8, d[7], d[8] | d[9] << 8, d[10], d[11], text);
        break;
    case VIEW_LADDER:
        queue('P', cn, NULL, "%d %s", (int)(d[1] | d[2] << 8 | d[3] << 16 | (unsigned int)d[4] << 24), hex(hexkey, d + 5, MARKET_KEY));
        break;
    case VIEW_QUOTE:
        slot = d[1];
        in = slot >= 30 && slot < INVENTORYSIZE ? ch[cn].item[slot] : 0;
        code = in ? accepts(cn, in) : MARKET_NOTHING;
        if (code == MARKET_OK) {
            market_unit(&unit, it + in);
            queue('Q', cn, hex(hexed, &unit, sizeof(unit)), "%d %u %d", slot, (unsigned int)it[in].serial, units_of(cn, slot, &unit));
        } else {
            struct wire w = {0};

            put(&w, MARKET_SV_QUOTE, 1);
            put(&w, slot, 1);
            put(&w, in ? it[in].serial : 0, 4);
            put(&w, code, 1);
            put_str(&w, market_refusal(code));
            send_wire(cn, &w);
            e->asked = 0;
        }
        break;
    case VIEW_MINE:
        queue('M', cn, NULL, "0");
        break;
    }
}

void market_tick(void) {
    struct note *todo, *nt;
    struct market_char *e;
    const int *list;
    int n, cnt, cn;

    pthread_mutex_lock(&note_mutex);
    todo = first;
    first = NULL;
    last = &first;
    pthread_mutex_unlock(&note_mutex);
    for (nt = todo; nt; nt = nt->next) act_on(nt);
    free_notes(todo);

    cnt = exchange_players(&list);
    for (n = 0; n < cnt; n++) {
        cn = list[n];
        if (!(ch[cn].flags & CF_PLAYER) || !ch[cn].player) continue;
        e = entry(cn);
        if (!e->looked) {
            e->looked = 1;
            queue('N', cn, NULL, "%d", ch[cn].login_time - ch[cn].logout_time > AWAY);
        }
        if (!e->keeper) continue;
        if (!keeper_near(cn)) {
            struct wire w = {0};

            e->keeper = 0;
            memset(e->want_len, 0, sizeof(e->want_len));
            put(&w, MARKET_SV_CLOSED, 1);
            if (e->window) send_wire(cn, &w);
            continue;
        }
        ask(cn, e);
    }
}

void market_chat(const char *text) {
    const int *list;
    char gold[40];
    long long silver;
    int n, cnt, sID, units, pos, cn;

    if (sscanf(text, "%d %lld %d %n", &sID, &silver, &units, &pos) != 3) return;
    cnt = exchange_players(&list);
    for (n = 0; n < cnt; n++) {
        cn = list[n];
        if (ch[cn].sID != sID || !(ch[cn].flags & CF_PLAYER)) continue;
        log_char(cn, LOG_SYSTEM, 0, "\260c2Sold at the market: %d %s. %s waits for you there.", units, text + pos, gold_text(gold, sizeof(gold), silver));
        queue('N', cn, NULL, "0");
    }
}

// ----- what players do -----

static void offer(int cn, int slot, unsigned int serial, int amount, unsigned int price) {
    char step[HEXED + 100], hexed[HEXED], text[41];
    const char *steps[1] = {step};
    struct item unit;
    int in = slot >= 30 && slot < INVENTORYSIZE ? ch[cn].item[slot] : 0, code, n;

    if (!in || (unsigned int)it[in].serial != serial) {
        result(cn, MARKET_DONE_NOT, 0, "That isn't in your backpack any more.");
        return;
    }
    trade_refuses(cn, in); // tells him in the trade window, too
    if ((code = accepts(cn, in)) != MARKET_OK) {
        result(cn, MARKET_DONE_NOT, 0, market_refusal(code));
        return;
    }
    if (price < 1 || price > MARKET_MAX_PRICE) {
        result(cn, MARKET_DONE_NOT, 0, "That is no price.");
        return;
    }
    market_unit(&unit, it + in);
    if (amount < 1 || amount > units_of(cn, slot, &unit)) {
        result(cn, MARKET_DONE_NOT, 0, "You don't have that many.");
        return;
    }
    dlog(cn, in, "market: offers %d %s for %u silver each", amount, unit.name, price);
    remove_goods(cn, slot, &unit, amount);
    snprintf(step, sizeof(step), "O%d %u %d %u %d %s", ch[cn].ID, ch[cn].serial, ch[cn].sID, price, amount, hex(hexed, &unit, sizeof(unit)));
    exchange_save_market(cn, steps, 1);

    snprintf(text, sizeof(text), "%s", unit.name);
    for (n = 0; text[n]; n++)
        if (text[n] == ' ') text[n] = '_';
    tel("marketoffer", "id=%d lvl=%d units=%d price=%u item=%s need=%d", ch[cn].ID, ch[cn].level, amount, price, text, unit.min_level);
}

static unsigned int get(const unsigned char *d) { return d[0] | d[1] << 8 | d[2] << 16 | (unsigned int)d[3] << 24; }

void market_receive(int cn, const unsigned char *data, int len) {
    static const unsigned char size[] = {2, 13, 21, 2, 1, 29, 14, 5, 5, 1}; // at least, by kind
    char hexkey[MARKET_KEY * 2 + 1];
    struct market_char *e;
    int view;

    if (len < 1 || !(ch[cn].flags & CF_PLAYER) || data[0] >= ARRAYSIZE(size) || len < size[data[0]] || len > EXT_CL_MAX) return;
    e = entry(cn);

    if (data[0] == MARKET_CL_HELLO) {
        e->window = 1;
        if (ticker >= e->next_look) queue('N', cn, NULL, "0");
        e->next_look = ticker + TICKS;
        return;
    }
    if (data[0] == MARKET_CL_CLOSE) {
        e->keeper = 0;
        return;
    }
    if (!keeper_near(cn)) return; // market_tick() tells him

    view = data[0] == MARKET_CL_LIST ? VIEW_LIST : data[0] == MARKET_CL_LADDER ? VIEW_LADDER
        : data[0] == MARKET_CL_QUOTE                                           ? VIEW_QUOTE
        : data[0] == MARKET_CL_MINE                                            ? VIEW_MINE
                                                                               : VIEWS;
    if (view != VIEWS) {
        memcpy(e->want[view], data, len);
        e->want_len[view] = len;
        return;
    }

    if (ticker < e->next_act || (data[0] == MARKET_CL_BUY && ticker < e->buying)) {
        result(cn, MARKET_DONE_NOT, 0, "One moment, please.");
        return;
    }
    e->next_act = ticker + TICKS / 4;

    switch (data[0]) {
    case MARKET_CL_BUY: // piece, key, amount, total
        e->buying = ticker + BUY_TICKS;
        queue('C', cn, NULL, "%d %d %u %s", (int)get(data + 1), (int)min(get(data + 21), MARKET_MAX_UNITS), get(data + 25), hex(hexkey, data + 5, MARKET_KEY));
        break;
    case MARKET_CL_OFFER: // slot, serial, amount, price
        offer(cn, data[1], get(data + 2), (int)min(get(data + 6), MARKET_MAX_UNITS + 1u), get(data + 10));
        break;
    case MARKET_CL_BACK:
        queue('K', cn, NULL, "%d", (int)get(data + 1));
        break;
    case MARKET_CL_TAKE:
        queue('T', cn, NULL, "%d", (int)get(data + 1));
        break;
    }
}

void market_command(int cn) {
    struct market_char *e = entry(cn);

    if (ticker < e->next_look) return;
    e->next_look = ticker + TICKS;
    queue('N', cn, NULL, "2");
    log_char(cn, LOG_SYSTEM, 0, "Talk to a market keeper to buy, sell and pick up. There is one in Cameron, in Aston and in Brannington.");
}

void market_staff(int cn, const char *ptr, int remove) {
    char name[41];
    int n;

    while (isspace(*ptr)) ptr++;
    if (remove) {
        if (atoi(ptr) < 1) log_char(cn, LOG_SYSTEM, 0, "Usage: /marketremove <number of the offer>. /marketoffers <character> shows the numbers.");
        else {
            dlog(cn, 0, "removes offer %d from the market", atoi(ptr));
            queue('R', cn, NULL, "%d", atoi(ptr));
        }
        return;
    }
    for (n = 0; n < 40 && isalpha(ptr[n]); n++) name[n] = ptr[n];
    name[n] = 0;
    if (!n) log_char(cn, LOG_SYSTEM, 0, "Usage: /marketoffers <character>");
    else queue('O', cn, NULL, "%s", name);
}

void market_open(int cn, int keeper) {
    struct market_char *e;
    struct wire w = {0};

    if (!(ch[cn].flags & CF_PLAYER) || (ch[cn].flags & CF_DEAD) || char_dist(cn, keeper) > KEEPER_DIST) return;
    e = entry(cn);
    if (!e->window) {
        quiet_say(keeper, "Thou needest the Astonia 4 client to see my books, %s.", ch[cn].name);
        return;
    }
    e->keeper = keeper;
    e->keeper_serial = ch[keeper].serial;
    put(&w, MARKET_SV_OPEN, 1);
    put(&w, keeper, 2);
    put(&w, MARKET_CUT, 1);
    put(&w, MARKET_PLACES, 1);
    put(&w, MARKET_MAX_PRICE, 4);
    put_str(&w, ch[keeper].name);
    send_wire(cn, &w);
    queue('N', cn, NULL, "0");
}
