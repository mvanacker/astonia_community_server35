/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Clan armories, see armory.h and docs/armory.md.
 *
 * The database thread makes every change, with conditions in the query itself,
 * so two areas can't lend the same item twice. It never touches the game: it
 * queues notes, and armory_tick() acts on them.
 *
 * A player asks with /armory or in the window of his client (EXT_CL_ARMORY).
 * Both do the same; the answers go where he asked last.
 *
 * Giving an item to the clan is the one step where something moves from a
 * character to the table. It is part of the transaction that saves him without
 * the item (exchange_save_gift()): a crash leaves the item in one of the two
 * places, never in both.
 */

#include <ctype.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <mysql/mysql.h>

#include "server.h"
#include "nolimit.h"
#include "armory.h"
#include "chat.h"
#include "clan.h"
#include "client.h"
#include "command.h"
#include "create.h"
#include "database.h"
#include "date.h"
#include "drdata.h"
#include "drvlib.h"
#include "earrings.h"
#include "exchange.h"
#include "ext.h"
#include "gearrule.h"
#include "log.h"
#include "map.h"
#include "mem.h"
#include "save.h"
#include "skill.h"
#include "weaponrule.h"
#include "talk.h"
#include "telemetry.h"
#include "tool.h"

#define COMMAND_TICKS TICKS // one command that needs the database per second
#define LOOKS_PER_SECOND 6 // descriptions in the window
#define LOOK_TEXT 5000 // ITEMDESC number of their answers, plus what the client sent (0 to 999)
#define CHECK_TICKS (60 * TICKS) // how often borrowed items are looked at
#define CONFIRM_TIME 60 // seconds to confirm a gift or that something is thrown away
#define MAXHELD (ARMORY_LOANS * 2) // borrowed copies looked at in one go; the rest waits for the next

extern MYSQL mysql;
extern volatile int db_store;
int mysql_query_con(MYSQL *my, const char *query);
MYSQL_RES *mysql_store_result_cnt(MYSQL *my);
void mysql_free_result_cnt(MYSQL_RES *result);

// ----- notes from the database thread -----

enum { NOTE_TEXT,
       NOTE_LENT, // item: the clan's, nr and loan
       NOTE_GONE, // nr and loan: this copy is worthless
       NOTE_ANNOUNCE, // tell all areas to look at cID's copies
       NOTE_ROOM, // there is room for a gift
       NOTE_LIST, // data: an EXT_SV_ARMORY list, to be freed
       NOTE_LOOK }; // item: one of the clan's, nr: the number for the answer

struct note {
    int type, cID;
    unsigned int nr, loan;
    char text[200];
    struct item item;
    unsigned char *data;
    int len;
};

#define MAXNOTE 128

static struct note note[MAXNOTE];
static int notes = 0;
static pthread_mutex_t note_mutex = PTHREAD_MUTEX_INITIALIZER;

static void post(const struct note *nt) {
    int tries;

    for (tries = 0; tries < 200; tries++) {
        pthread_mutex_lock(&note_mutex);
        if (notes < MAXNOTE) {
            note[notes++] = *nt;
            pthread_mutex_unlock(&note_mutex);
            return;
        }
        pthread_mutex_unlock(&note_mutex);
        if (!multi) break; // we are the game thread, waiting doesn't help
        usleep(10000);
    }
    elog("armory: note %d for %d lost", nt->type, nt->cID);
    if (nt->data) xfree(nt->data);
}

static void post_item(int type, int cID, unsigned int nr, unsigned int loan, const struct item *in) {
    struct note nt;

    memset(&nt, 0, sizeof(nt));
    nt.type = type;
    nt.cID = cID;
    nt.nr = nr;
    nt.loan = loan;
    if (in) nt.item = *in;
    post(&nt);
}

static void post_text(int cID, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void post_text(int cID, const char *format, ...) {
    struct note nt;
    va_list args;

    memset(&nt, 0, sizeof(nt));
    nt.type = NOTE_TEXT;
    nt.cID = cID;
    va_start(args, format);
    vsnprintf(nt.text, sizeof(nt.text), format, args);
    va_end(args);
    post(&nt);
}

// ----- database thread -----

// Returns the number of rows changed, or found for a select; -1 if it failed.
static int db_do(const char *format, ...) __attribute__((format(printf, 1, 2)));
static int db_do(const char *format, ...) {
    char buf[1200];
    va_list args;
    int len;

    va_start(args, format);
    len = vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    if (len >= (int)sizeof(buf)) {
        elog("armory: query too long: %.80s", buf);
        return -1;
    }
    if (mysql_query_con(&mysql, buf)) {
        elog("armory: %.80s: %s (%d)", buf, mysql_error(&mysql), mysql_errno(&mysql));
        return -1;
    }

    return mysql_field_count(&mysql) ? 0 : (int)mysql_affected_rows(&mysql);
}

// first column of the first row, def if there is none or it failed
static int db_int(int def, const char *format, ...) __attribute__((format(printf, 2, 3)));
static int db_int(int def, const char *format, ...) {
    char buf[600];
    va_list args;
    MYSQL_RES *res;
    MYSQL_ROW row;

    va_start(args, format);
    vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    if (db_do("%s", buf) < 0 || !(res = mysql_store_result_cnt(&mysql))) return def;
    if ((row = mysql_fetch_row(res)) && row[0]) def = atoi(row[0]);
    mysql_free_result_cnt(res);

    return def;
}

static char *hex(char *buf, const struct item *in) {
    const unsigned char *p = (const unsigned char *)in;
    size_t n;

    for (n = 0; n < sizeof(*in); n++) sprintf(buf + n * 2, "%02x", p[n]);
    return buf;
}

static int unhex(struct item *in, const char *buf) {
    unsigned char *p = (unsigned char *)in;
    unsigned int v;
    size_t n;

    if (strlen(buf) != sizeof(*in) * 2) return 0;
    for (n = 0; n < sizeof(*in); n++) {
        if (sscanf(buf + n * 2, "%2x", &v) != 1) return 0;
        p[n] = v;
    }
    return 1;
}

// the item in columns c (save_version) and c + 1 (item) of a row
static int read_item(struct item *in, MYSQL_RES *res, MYSQL_ROW row, int c) {
    unsigned long *len = mysql_fetch_lengths(res);

    if (!row[c] || !row[c + 1] || atoi(row[c]) < SAVE_ITEM_VERSION || atoi(row[c]) > SAVE_VERSION || len[c + 1] != sizeof(*in)) {
        elog("armory: cannot read item #%s (version %s)", row[0] ? row[0] : "?", row[c] ? row[c] : "?");
        return 0;
    }
    memcpy(in, row[c + 1], sizeof(*in));
    in->name[sizeof(in->name) - 1] = in->description[sizeof(in->description) - 1] = 0;
    earrings_convert(in);
    weaponrule_handless(in);

    return 1;
}

static void item_text(char *buf, size_t size, const struct item *in) {
    int n, len;

    len = snprintf(buf, size, "%s", in->name);
    for (n = 0; n < MAXMOD; n++) {
        if (in->mod_value[n] < 1 || !is_gear_stat(in->mod_index[n]) || len >= (int)size) continue;
        len += snprintf(buf + len, size - len, "%s%s +%d", strchr(buf, '(') ? ", " : " (", skill[in->mod_index[n]].name, in->mod_value[n]);
    }
    if (len < (int)size && strchr(buf, '(')) snprintf(buf + len, size - len, ")");
}

static void db_list(int cID, int clan, int serial) {
    MYSQL_RES *res;
    MYSQL_ROW row;
    struct item in;
    char text[120], where[60];
    int cnt = 0;

    if (db_do("select a.ID,a.save_version,a.item,a.borrower,c.name from clan_armory a left join chars c on c.ID=a.borrower where a.clan=%d and a.clan_serial=%d order by a.ID limit %d", clan, serial, ARMORY_SIZE * 2) < 0 ||
        !(res = mysql_store_result_cnt(&mysql))) {
        post_text(cID, "The armory can't be reached right now.");
        return;
    }
    while ((row = mysql_fetch_row(res))) {
        if (!read_item(&in, res, row, 1)) continue;
        item_text(text, sizeof(text), &in);
        if (!atoi(row[3])) snprintf(where, sizeof(where), "free");
        else if (atoi(row[3]) == cID) snprintf(where, sizeof(where), "you have it");
        else snprintf(where, sizeof(where), "lent to %.40s", row[4] ? row[4] : "somebody");
        post_text(cID, "#%s: %s, level %d, %s.", row[0], text, in.min_level, where);
        cnt++;
    }
    mysql_free_result_cnt(res);
    post_text(cID, "%d of %d places are taken. /armory help tells what you can do.", cnt, ARMORY_SIZE);
}

// the same for the window, without the player's rights: act_on() knows them
static void db_window_list(int cID, int clan, int serial) {
    MYSQL_RES *res;
    MYSQL_ROW row;
    struct item in;
    struct armory_entry e;
    struct note nt;
    char *stats;
    int now = time(NULL), cnt = 0;

    memset(&nt, 0, sizeof(nt));
    nt.type = NOTE_LIST;
    nt.cID = cID;
    if (!(nt.data = xmalloc(ARMORY_LIST_HEAD + ARMORY_SIZE * 2 * ARMORY_ENTRY_MAX, IM_TEMP))) return;
    nt.len = ARMORY_LIST_HEAD;
    nt.data[0] = ARMORY_SV_LIST;
    nt.data[1] = ARMORY_OK;
    nt.data[2] = 0;
    nt.data[3] = ARMORY_SIZE;
    nt.data[4] = ARMORY_LOANS;

    if (db_do("select a.ID,a.save_version,a.item,a.borrower,a.lent,c.name from clan_armory a left join chars c on c.ID=a.borrower where a.clan=%d and a.clan_serial=%d order by a.ID limit %d", clan, serial, ARMORY_SIZE * 2) < 0 ||
        !(res = mysql_store_result_cnt(&mysql))) {
        nt.data[1] = ARMORY_UNREACHABLE;
    } else {
        while ((row = mysql_fetch_row(res))) {
            if (!read_item(&in, res, row, 1)) continue;
            memset(&e, 0, sizeof(e));
            e.nr = atoi(row[0]);
            e.sprite = in.sprite;
            e.level = in.min_level;
            if (atoi(row[3])) {
                e.who = atoi(row[3]) == cID ? ARMORY_YOURS : ARMORY_LENT;
                e.since = max(0, now - atoi(row[4]));
                snprintf(e.borrower, sizeof(e.borrower), "%.40s", row[5] ? row[5] : "somebody");
            }
            item_text(e.stats, sizeof(e.stats), &in);
            stats = e.stats + strlen(in.name); // " (Attack +3, Parry +3)" or nothing
            if (stats[0]) {
                stats[strlen(stats) - 1] = 0;
                memmove(e.stats, stats + 2, strlen(stats + 2) + 1);
            } else e.stats[0] = 0;
            snprintf(e.name, sizeof(e.name), "%.40s", in.name);
            nt.len += armory_pack(nt.data + nt.len, &e);
            cnt++;
        }
        mysql_free_result_cnt(res);
    }
    nt.data[5] = cnt;
    post(&nt);
}

static void db_look(int cID, int clan, int serial, int nr, int answer) {
    MYSQL_RES *res;
    MYSQL_ROW row;
    struct item in;

    if (db_do("select ID,save_version,item from clan_armory where ID=%d and clan=%d and clan_serial=%d", nr, clan, serial) < 0 || !(res = mysql_store_result_cnt(&mysql))) return;
    if ((row = mysql_fetch_row(res)) && read_item(&in, res, row, 1)) post_item(NOTE_LOOK, cID, answer, 0, &in);
    mysql_free_result_cnt(res);
}

static int count(int clan, int serial) {
    return db_int(-1, "select count(*) from clan_armory where clan=%d and clan_serial=%d", clan, serial);
}

// ----- gifts: steps of the transaction that saves the giver, see run_batch() -----

// What a refused save should have given. In the database the giver still has
// it, in the game nobody: his next save that works takes it from him there,
// so that one hands it to the grave keeper in the same transaction.
#define MAXOWED 64
static struct owed {
    int cID;
    struct item item;
} owed[MAXOWED];

static int gift_nr, gift_full; // of the last armory_trx_gift()

static int read_gift(const char *gift, int *cID, int *clan, int *serial, struct item *in) {
    int len;

    if (sscanf(gift, "%d %d %d %n", cID, clan, serial, &len) == 3 && unhex(in, gift + len)) return 1;
    elog("armory: unreadable gift: %s", gift);
    return 0;
}

static int trx_grave(int cID, const struct item *in) {
    struct item tmp = *in;
    char hexed[sizeof(tmp) * 2 + 1], buf[sizeof(hexed) + 200];

    tmp.x = tmp.y = tmp.carried = tmp.contained = 0;
    snprintf(buf, sizeof(buf), "insert into graves (cID,created,save_version,area,mirror,keep,item) values (%d,%d,%d,0,0,0,x'%s')", cID, (int)time(NULL), SAVE_VERSION, hex(hexed, &tmp));
    return trx_query(buf);
}

int armory_trx_gift(const char *gift) {
    struct item in;
    char hexed[sizeof(in) * 2 + 1], buf[sizeof(hexed) + 200];
    MYSQL_RES *res;
    int cID, clan, serial, ret;

    if (!read_gift(gift, &cID, &clan, &serial, &in)) return TRX_REFUSED;

    // locked, so two gifts at the same time can't both get the last place
    snprintf(buf, sizeof(buf), "select ID from clan_armory where clan=%d and clan_serial=%d for update", clan, serial);
    if ((ret = trx_query(buf)) != TRX_OK) return ret;
    if (!(res = mysql_store_result_cnt(&mysql))) {
        db_store--;
        return TRX_REFUSED; // or again, if the connection is lost: run_batch() looks
    }
    gift_full = mysql_num_rows(res) >= ARMORY_SIZE;
    mysql_free_result_cnt(res);
    if (gift_full) return trx_grave(cID, &in); // somebody was faster: like with a body, the grave keeper keeps it for the owner

    armory_keep(&in);
    snprintf(buf, sizeof(buf), "insert into clan_armory (clan,clan_serial,donor,donated,save_version,item) values (%d,%d,%d,%d,%d,x'%s')", clan, serial, cID, (int)time(NULL), SAVE_VERSION, hex(hexed, &in));
    ret = trx_query(buf);
    gift_nr = mysql_insert_id(&mysql);
    return ret;
}

int armory_trx_saved(int cID) {
    int n, ret;

    for (n = 0; n < MAXOWED; n++) {
        if (owed[n].cID == cID && (ret = trx_grave(cID, &owed[n].item)) != TRX_OK) return ret;
    }
    return TRX_OK;
}

// The grave keeper has it, or he was loaded again with it
void armory_saved(int cID) {
    int n;

    for (n = 0; n < MAXOWED; n++) {
        if (owed[n].cID == cID) owed[n].cID = 0;
    }
}

// The transaction is over
void armory_gift_done(const char *gift, int written) {
    struct item in;
    int cID, clan, serial, n;

    if (!read_gift(gift, &cID, &clan, &serial, &in)) return;
    if (written) {
        if (gift_full) post_text(cID, "Somebody else just filled the armory. The grave keeper has your %s: it will be in your depot when you log in again.", in.name);
        else post_text(cID, "The %s belongs to your clan now. It is #%d in the armory.", in.name, gift_nr);
        return;
    }

    for (n = 0; n < MAXOWED && owed[n].cID; n++);
    if (n == MAXOWED) { // rather lost than doubled
        elog("armory: gift lost, too many refused: %s", gift);
        return;
    }
    owed[n].item = in;
    owed[n].cID = cID;
    elog("armory: the save of cID %d was refused, he gets his %s back", cID, in.name);
    post_text(cID, "The armory can't be reached right now. You get your %s back: it will be in your depot when you log in again.", in.name);
}

static void db_borrow(int cID, int clan, int serial, int nr) {
    MYSQL_RES *res;
    MYSQL_ROW row;
    struct item in;
    int cnt;

    cnt = db_int(-1, "select count(*) from clan_armory where borrower=%d and ID<>%d", cID, nr);
    if (cnt < 0) {
        post_text(cID, "The armory can't be reached right now.");
        return;
    }
    if (cnt >= ARMORY_LOANS) {
        post_text(cID, "You have %d items of the clan already. Hand one back first.", cnt);
        return;
    }
    // whoever has it can take it again, in case his copy was lost: the old one is worthless then
    cnt = db_do("update clan_armory set borrower=%d,loan=loan+1,lent=%d where ID=%d and clan=%d and clan_serial=%d and borrower in (0,%d)", cID, (int)time(NULL), nr, clan, serial, cID);
    if (cnt != 1) {
        post_text(cID, "#%d isn't free.", nr);
        return;
    }
    if (db_do("select ID,save_version,item,loan from clan_armory where ID=%d and borrower=%d", nr, cID) < 0 || !(res = mysql_store_result_cnt(&mysql))) return;
    if ((row = mysql_fetch_row(res)) && read_item(&in, res, row, 1)) post_item(NOTE_LENT, cID, nr, atoi(row[3]), &in);
    else post_text(cID, "#%d can't be read. Please tell the staff.", nr);
    mysql_free_result_cnt(res);
}

// The loan is over, and with it every copy of the item. quality: of the copy, 0 if it is gone
static void db_return(int cID, int nr, unsigned int loan, int quality, int tell) {
    MYSQL_RES *res;
    MYSQL_ROW row;
    struct item in;
    char buf[sizeof(in) * 2 + 1];
    int ok = 0;

    if (db_do("select ID,save_version,item,loan from clan_armory where ID=%d and borrower=%d", nr, cID) >= 0 && (res = mysql_store_result_cnt(&mysql))) {
        if ((row = mysql_fetch_row(res))) {
            ok = 1;
            if (quality && loan == (unsigned int)atoi(row[3]) && read_item(&in, res, row, 1)) {
                in.quality = armory_quality(&in, quality);
                if (!(in.flags & IF_NOENHANCE) && in.complexity > 0) in.value = gear_value(in.quality);
            } else quality = 0;
        }
        mysql_free_result_cnt(res);
    }
    if (ok && quality) ok = db_do("update clan_armory set borrower=0,loan=loan+1,save_version=%d,item=x'%s' where ID=%d and borrower=%d and loan=%u", SAVE_VERSION, hex(buf, &in), nr, cID, loan) == 1;
    else if (ok) ok = db_do("update clan_armory set borrower=0,loan=loan+1 where ID=%d and borrower=%d", nr, cID) == 1;

    if (tell) post_text(cID, ok ? "#%d is back in the armory." : "You don't have #%d.", nr);
}

static void db_recall(int cID, int clan, int serial, int nr) {
    int borrower = db_int(0, "select borrower from clan_armory where ID=%d and clan=%d and clan_serial=%d", nr, clan, serial);

    if (!borrower || db_do("update clan_armory set borrower=0,loan=loan+1 where ID=%d and clan=%d and clan_serial=%d and borrower=%d", nr, clan, serial, borrower) != 1) {
        post_text(cID, "#%d isn't lent to anybody.", nr);
        return;
    }
    post_text(cID, "#%d is back in the armory.", nr);
    post_item(NOTE_ANNOUNCE, borrower, 0, 0, NULL);
}

static void db_destroy(int cID, int clan, int serial, int nr) {
    if (db_do("delete from clan_armory where ID=%d and clan=%d and clan_serial=%d and borrower=0", nr, clan, serial) == 1) {
        xlog("armory: cID %d threw #%d of clan %d away", cID, nr, clan);
        post_text(cID, "#%d is gone for good.", nr);
    } else post_text(cID, "#%d isn't in the armory right now.", nr);
}

// Which of these copies are worthless? list: "<nr>:<loan>,...". A member who
// left the clan can't keep anything either.
static void db_check(int cID, int clan, int serial, const char *list) {
    unsigned int nr, loan;
    int n, good;

    while (sscanf(list, "%u:%u,%n", &nr, &loan, &n) == 2) {
        list += n;
        good = db_int(-1, "select count(*) from clan_armory where ID=%u and loan=%u and borrower=%d and clan=%d and clan_serial=%d", nr, loan, cID, clan, serial);
        if (good) continue; // or we can't tell
        db_do("update clan_armory set borrower=0,loan=loan+1 where ID=%u and loan=%u and borrower=%d", nr, loan, cID);
        post_item(NOTE_GONE, cID, nr, loan, NULL);
    }
}

void armory_db(char *opt1, char *opt2) {
    int cID = 0, clan = 0, serial = 0, nr = 0, quality = 0;
    unsigned int loan = 0;

    if (!opt1 || !*opt1) return;
    sscanf(opt1 + 1, "%d %d %d %d %u %d", &cID, &clan, &serial, &nr, &loan, &quality);

    switch (opt1[0]) {
    case 'L':
        db_list(cID, clan, serial);
        break;
    case 'W':
        db_window_list(cID, clan, serial);
        break;
    case 'S':
        db_look(cID, clan, serial, nr, quality);
        break;
    case 'N': // is there room?
        nr = count(clan, serial);
        if (nr < 0) post_text(cID, "The armory can't be reached right now.");
        else if (nr >= ARMORY_SIZE) post_text(cID, "The armory is full (%d items).", nr);
        else post_item(NOTE_ROOM, cID, 0, 0, NULL);
        break;
    case 'B':
        db_borrow(cID, clan, serial, nr);
        break;
    case 'R':
        db_return(cID, nr, loan, quality, 1);
        break;
    case 'F': // no room for the copy that was just made
        db_return(cID, nr, loan, 0, 0);
        break;
    case 'C':
        db_recall(cID, clan, serial, nr);
        break;
    case 'D':
        db_destroy(cID, clan, serial, nr);
        break;
    case 'K':
        db_check(cID, clan, serial, opt2 ? opt2 : "");
        break;
    }
}

// ----- game thread -----

struct armory_char { // by character number
    unsigned int serial; // ch[].serial this belongs to
    int next_command, next_list, next_check; // ticker
    int window; // he asked in the client's window last, so the answers go there
    int since, looks; // realtime, and the descriptions asked for in that second
    unsigned int gift; // it[].serial of the item he was asked about
    int throw; // the number he was asked about
    int asked; // when, realtime
};
static struct armory_char known[TOTAL_MAXCHARS];

static struct armory_char *entry(int cn) {
    struct armory_char *e = known + cn;

    if (e->serial != ch[cn].serial) {
        memset(e, 0, sizeof(*e));
        e->serial = ch[cn].serial;
    }
    return e;
}

static void tell(int cn, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void tell(int cn, const char *format, ...) {
    char buf[1 + 200];
    va_list args;

    va_start(args, format);
    vsnprintf(buf + 1, sizeof(buf) - 1, format, args);
    va_end(args);
    if (entry(cn)->window) {
        buf[0] = ARMORY_SV_TEXT;
        ext_send(ch[cn].player, EXT_SV_ARMORY, buf, 1 + strlen(buf + 1));
    } else log_char(cn, LOG_SYSTEM, 0, "%s", buf + 1);
}

static int find_player(int cID) {
    int cn;

    for (cn = getfirst_char(); cn; cn = getnext_char(cn)) {
        if ((ch[cn].flags & CF_PLAYER) && ch[cn].ID == cID) return cn;
    }
    return 0;
}

static void queue(char what, int cn, int nr, unsigned int loan, int quality, char *list) {
    char buf[100];
    int clan = get_char_clan(cn);

    snprintf(buf, sizeof(buf), "%c%d %d %d %d %u %d", what, ch[cn].ID, clan, clan ? ch[cn].clan_serial : 0, nr, loan, quality);
    if (!db_armory(buf, list)) elog("armory: could not queue '%s'", buf);
}

static int slot_of(int cn, int n) { // all places, the cursor last
    return n == INVENTORYSIZE ? ch[cn].citem : ch[cn].item[n];
}

static void remove_copy(int cn, int in) {
    dlog(cn, in, "borrowed item #%u (loan %u) taken away", it[in].armory, it[in].loan);
    remove_item_char(in);
    destroy_item(in);
    ch[cn].flags |= CF_ITEMS;
    update_char(cn);
}

// The character is saved without the item and the item becomes the clan's,
// in one transaction
static void give(int cn, int in) {
    struct item tmp = it[in];
    char blob[sizeof(tmp) * 2 + 1], gift[sizeof(blob) + 50];

    dlog(cn, in, "gave it to the armory of clan %d", get_char_clan(cn));
    snprintf(gift, sizeof(gift), "%d %d %d %s", ch[cn].ID, get_char_clan(cn), ch[cn].clan_serial, hex(blob, &tmp));
    remove_item_char(in);
    destroy_item(in);
    ch[cn].flags |= CF_ITEMS;
    update_char(cn);

    if (!exchange_save_gift(cn, gift)) elog("armory: gift lost: %s", gift);
}

static void act_on(struct note *nt) {
    char text[20];
    int cn, n, in, slot, change = 0;

    if (nt->type == NOTE_ANNOUNCE) {
        snprintf(text, sizeof(text), "%d", nt->cID);
        server_chat(ARMORY_CHAT_CHANGED, text);
        return;
    }

    if (!(cn = find_player(nt->cID))) {
        if (nt->data) xfree(nt->data);
        return; // a copy he didn't get can be asked for again
    }

    switch (nt->type) {
    case NOTE_TEXT:
        tell(cn, "%s", nt->text);
        change = 1;
        break;

    case NOTE_ROOM:
        if (!entry(cn)->window) {
            log_char(cn, LOG_SYSTEM, 0, "If you give this item to your clan, it is the clan's for good: you can only borrow it like everybody else. /armory give confirm to do it.");
        } else if ((in = ch[cn].citem) && it[in].serial == entry(cn)->gift) {
            text[0] = ARMORY_SV_SURE;
            ext_send(ch[cn].player, EXT_SV_ARMORY, text, 1);
        }
        break;

    case NOTE_LIST:
        nt->data[2] = armory_rights(ch[cn].clan_rank);
        ext_send(ch[cn].player, EXT_SV_ARMORY, nt->data, nt->len);
        xfree(nt->data);
        break;

    case NOTE_LOOK:
        look_item(cn, &nt->item, LOOK_TEXT + nt->nr % 1000);
        break;

    case NOTE_LENT:
        for (slot = 30; slot < INVENTORYSIZE && ch[cn].item[slot]; slot++);
        if (slot == INVENTORYSIZE || (ch[cn].flags & CF_DEAD) || !(in = alloc_item())) {
            queue('F', cn, nt->nr, nt->loan, 0, NULL);
            tell(cn, "You have no room for it in your backpack.");
            change = 1;
            break;
        }
        for (n = 0; n <= INVENTORYSIZE; n++) { // the copy of an older loan
            if (slot_of(cn, n) && it[slot_of(cn, n)].armory == nt->nr) remove_copy(cn, slot_of(cn, n));
        }
        it[in] = nt->item;
        armory_lend(it + in, nt->nr, nt->loan, ch[cn].sID);
        it[in].serial = serin++;
        it[in].carried = cn;
        ch[cn].item[slot] = in;
        ch[cn].flags |= CF_ITEMS;
        dlog(cn, in, "borrowed #%u (loan %u) from clan %d", nt->nr, nt->loan, get_char_clan(cn));
        tel("borrow", "id=%d lvl=%d clan=%d nr=%u need=%d", ch[cn].ID, ch[cn].level, get_char_clan(cn), nt->nr, it[in].min_level);
        tell(cn, "You borrow the %s. It can only be worn and handed back.", it[in].name);
        change = 1;
        break;

    case NOTE_GONE:
        for (n = 0; n <= INVENTORYSIZE; n++) {
            if (!(in = slot_of(cn, n)) || it[in].armory != nt->nr || it[in].loan != nt->loan) continue;
            log_char(cn, LOG_SYSTEM, 0, "\260c3The %s went back to the clan's armory.", it[in].name);
            remove_copy(cn, in);
        }
        break;
    }
    if (change && entry(cn)->window) queue('W', cn, 0, 0, 0, NULL); // so the window is never behind
}

static void check(int cn) {
    char list[MAXHELD * 24 + 1] = "";
    int n, in, cnt = 0, len = 0;

    for (n = 0; n <= INVENTORYSIZE && cnt < MAXHELD; n++) {
        if (!(in = slot_of(cn, n)) || !it[in].armory) continue;
        len += snprintf(list + len, sizeof(list) - len, "%u:%u,", it[in].armory, it[in].loan);
        cnt++;
    }
    if (cnt) queue('K', cn, 0, 0, 0, list);
}

void armory_tick(void) {
    static struct note todo[MAXNOTE];
    struct armory_char *e;
    int n, cnt, cn;

    pthread_mutex_lock(&note_mutex);
    cnt = notes;
    memcpy(todo, note, sizeof(struct note) * cnt);
    notes = 0;
    pthread_mutex_unlock(&note_mutex);
    for (n = 0; n < cnt; n++) act_on(todo + n);

    if (ticker % 8) return;
    for (cn = getfirst_char(); cn; cn = getnext_char(cn)) {
        if (!(ch[cn].flags & CF_PLAYER)) continue;
        e = entry(cn);
        if (ticker < e->next_check) continue; // a new character has 0: looked at right after login
        e->next_check = ticker + CHECK_TICKS;
        check(cn);
    }
}

void armory_chat(char *text) {
    int cn = find_player(atoi(text));

    if (cn) entry(cn)->next_check = 0;
}

static void show_help(int cn) {
    log_char(cn, LOG_SYSTEM, 0, "/armory - what the clan has and who has it");
    log_char(cn, LOG_SYSTEM, 0, "/armory give - give the item on your cursor to the clan, for good (blue square)");
    log_char(cn, LOG_SYSTEM, 0, "/armory borrow <nr> - take one, up to %d at a time (blue square)", ARMORY_LOANS);
    log_char(cn, LOG_SYSTEM, 0, "/armory return <nr> - hand it back, also if you lost it");
    if (ch[cn].clan_rank >= ARMORY_RANK_RECALL) log_char(cn, LOG_SYSTEM, 0, "/armory recall <nr> - call it back from whoever has it");
    if (ch[cn].clan_rank >= ARMORY_RANK_DESTROY) log_char(cn, LOG_SYSTEM, 0, "/armory destroy <nr> - throw it away for good");
}

static int on_blue_square(int cn) {
    if (map[ch[cn].x + ch[cn].y * MAXMAP].flags & MF_RESTAREA) return 1;
    tell(cn, "You can only do that on a blue square.");
    return 0;
}

static void command_give(int cn, struct armory_char *e, int confirmed) {
    int in = ch[cn].citem, code;

    if (!on_blue_square(cn)) return;
    if (!in) {
        tell(cn, "Take the item on your cursor first.");
        return;
    }
    if ((code = armory_accepts(it + in, ch[cn].sID))) {
        tell(cn, "%s", armory_refusal(code));
        return;
    }
    if (confirmed && e->gift == it[in].serial && realtime - e->asked <= CONFIRM_TIME) {
        e->gift = 0;
        give(cn, in);
        return;
    }
    e->gift = it[in].serial;
    e->asked = realtime;
    queue('N', cn, 0, 0, 0, NULL); // the answer says how to go on
}

static void command_return(int cn, int nr) {
    int n, in, quality = 0;
    unsigned int loan = 0;

    for (n = 0; n <= INVENTORYSIZE; n++) {
        if (!(in = slot_of(cn, n)) || it[in].armory != (unsigned int)nr) continue;
        loan = it[in].loan;
        quality = it[in].quality;
        remove_copy(cn, in);
    }
    queue('R', cn, nr, loan, quality, NULL);
}

// One thing to do with item nr; what: the first letters of the chat commands' words
static void carry_out(int cn, struct armory_char *e, char what, int nr, int confirmed) {
    if (ticker < e->next_command) {
        tell(cn, "One moment, please.");
        return;
    }
    e->next_command = ticker + COMMAND_TICKS;

    if (what == 'r') { // also for somebody who left the clan
        command_return(cn, nr);
        return;
    }
    if (!get_char_clan(cn)) {
        tell(cn, "You are not in a clan.");
        return;
    }

    switch (what) {
    case 'l':
        queue('L', cn, 0, 0, 0, NULL);
        break;
    case 'g':
        command_give(cn, e, confirmed);
        break;
    case 'b':
        if (ch[cn].clan_rank < ARMORY_RANK_BORROW) tell(cn, "Your rank in the clan is too low for that.");
        else if (on_blue_square(cn)) queue('B', cn, nr, 0, 0, NULL);
        break;
    case 'c':
        if (ch[cn].clan_rank < ARMORY_RANK_RECALL) tell(cn, "Your rank in the clan is too low for that.");
        else queue('C', cn, nr, 0, 0, NULL);
        break;
    case 'd':
        if (ch[cn].clan_rank < ARMORY_RANK_DESTROY) tell(cn, "Your rank in the clan is too low for that.");
        else if (confirmed || (e->throw == nr && realtime - e->asked <= CONFIRM_TIME)) {
            e->throw = 0;
            queue('D', cn, nr, 0, 0, NULL);
        } else {
            e->throw = nr;
            e->asked = realtime;
            tell(cn, "\260c3This destroys #%d for good. Say it again to do it.", nr);
        }
        break;
    }
}

void armory_command(int cn, char *args) {
    struct armory_char *e;
    char word[20] = "", what[20] = "";
    int nr;

    if (!(ch[cn].flags & CF_PLAYER)) return;
    e = entry(cn);
    e->window = 0;
    sscanf(args, " %19s %19s", word, what);
    nr = atoi(what[0] == '#' ? what + 1 : what);

    if (!word[0]) carry_out(cn, e, 'l', 0, 0);
    else if (!strcasecmp(word, "give")) carry_out(cn, e, 'g', 0, !strcasecmp(what, "confirm"));
    else if (!strcasecmp(word, "borrow") && nr > 0) carry_out(cn, e, 'b', nr, 0);
    else if (!strcasecmp(word, "return") && nr > 0) carry_out(cn, e, 'r', nr, 0);
    else if (!strcasecmp(word, "recall") && nr > 0) carry_out(cn, e, 'c', nr, 0);
    else if (!strcasecmp(word, "destroy") && nr > 0) carry_out(cn, e, 'd', nr, 0);
    else show_help(cn);
}

void armory_receive(int cn, const unsigned char *data, int len) {
    static const unsigned char nobody[ARMORY_LIST_HEAD] = {ARMORY_SV_LIST, ARMORY_NO_CLAN};
    struct armory_char *e;
    int nr;

    if (len < 1 || !(ch[cn].flags & CF_PLAYER)) return;
    e = entry(cn);
    nr = len >= 5 ? (int)(data[1] | data[2] << 8 | data[3] << 16 | (unsigned int)data[4] << 24) : 0;

    if (data[0] == ARMORY_CL_LIST) {
        if (!get_char_clan(cn)) {
            ext_send(ch[cn].player, EXT_SV_ARMORY, nobody, sizeof(nobody));
        } else if (ticker >= e->next_list) {
            e->next_list = ticker + COMMAND_TICKS;
            queue('W', cn, 0, 0, 0, NULL);
        }
        return;
    }
    if (data[0] == ARMORY_CL_LOOK) {
        if (e->since != realtime) {
            e->since = realtime;
            e->looks = 0;
        }
        if (len >= 7 && nr > 0 && get_char_clan(cn) && ++e->looks <= LOOKS_PER_SECOND) queue('S', cn, nr, 0, data[5] + data[6] * 256, NULL);
        return;
    }

    e->window = 1;
    if (data[0] == ARMORY_CL_GIVE) carry_out(cn, e, 'g', 0, len >= 2 && data[1]);
    else if (nr < 1) return;
    else if (data[0] == ARMORY_CL_BORROW) carry_out(cn, e, 'b', nr, 0);
    else if (data[0] == ARMORY_CL_RETURN) carry_out(cn, e, 'r', nr, 0);
    else if (data[0] == ARMORY_CL_RECALL) carry_out(cn, e, 'c', nr, 0);
    else if (data[0] == ARMORY_CL_DESTROY) carry_out(cn, e, 'd', nr, 1); // the client asked him
}
