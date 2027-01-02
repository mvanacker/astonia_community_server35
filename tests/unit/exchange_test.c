/*
 * Exchanges and crashes (src/exchange.c, docs/saves.md), in the real server
 * with the real drivers and a database that keeps its rows: a small one that
 * understands the queries of a save, with transactions.
 *
 * Every exchange below is played again and again, each time in a process of
 * its own that is killed one point later: between any two steps of the
 * exchange and between any two queries. Then the area starts again and every
 * item and every coin is counted. The same with a connection that breaks and
 * with a deadlock at every query. Built by tests/unit/exchange_test.sh,
 * needs a finished `make`. ONLY=market plays only those with market in the name.
 */

#include <execinfo.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <zlib.h>
#include <mysql/mysql.h>
#include <mysql/errmsg.h>
#include <mysql/mysqld_error.h>

#include "server.h"
#include "client.h"
#include "act.h"
#include "armory.h"
#include "balance.h"
#include "clan.h"
#include "club.h"
#include "container.h"
#include "craft.h"
#include "craftrule.h"
#include "create.h"
#include "database.h"
#include "date.h"
#include "death.h"
#include "depot.h"
#include "direction.h"
#include "do.h"
#include "drdata.h"
#include "drvlib.h"
#include "earrings.h"
#include "effect.h"
#include "essence.h"
#include "exchange.h"
#include "ext.h"
#include "item_id.h"
#include "libload.h"
#include "log.h"
#include "los.h"
#include "map.h"
#include "market.h"
#include "marketrule.h"
#include "mem.h"
#include "misc_ppd.h"
#include "nolimit.h"
#include "notify.h"
#include "path.h"
#include "prof.h"
#define NEED_PLAYER_STRUCT
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#undef NEED_PLAYER_STRUCT
#include "save.h"
#include "savepace.h"
#include "sector.h"
#include "stash.h"
#include "stashrule.h"
#include "skill.h"
#include "store.h"
#include "talk.h"
#include "timer.h"
#include "tool.h"
#include "trade.h"

extern int maxchars, maxitem, maxeffect;
extern struct clan clan[];
extern int club_update_done;
int init_container(void);
int init_prof(void);
int init_store(void);
int die_char(int cn, int co, int ispk);
void tick_char(void);
void shutdown_save(void);
int uncompress_string(unsigned char *dst, unsigned char *src, int maxout);

#define CLAN 3
#define CLUB 5

static int failures, checks;

// ----- the database -----

#define ROWS 4
#define GRAVES 60
#define KEPT (ARMORY_SIZE + 2)
#define BLOB 12000
#define TAB_ROWS 12

struct blob {
    int len;
    unsigned char data[BLOB];
};
struct char_row {
    int ID, sID, area, mirror;
    struct blob chr, item, ppd;
};
struct depot_row {
    int ID, area, mirror, cID, gold, graves, bought, version;
    struct blob data; // 3.5's
};
struct tab_row {
    int ID, tab, color;
    char name[STASH_NAME + 1];
    struct blob items;
};
struct grave_row {
    int ID, cID, area, mirror, version;
    unsigned long long keep;
    struct item item;
};
struct kept_row {
    int ID, clan, serial, donor;
    struct item item;
};
struct craft_row {
    int ID;
    struct craft_record r;
};
struct offer_row {
    int ID, sID, pooled, price, amount;
    long long gross;
    char key[33];
    struct item item;
};
struct pickup_row {
    int ID, sID, source, ref, num, amount, claim;
    unsigned int mark;
    long long gold;
    struct item item;
};
#define OFFERS (MARKET_PLACES + 4)
struct db {
    struct craft_row crafts[ROWS];
    struct offer_row offer[OFFERS];
    struct pickup_row pickup[OFFERS];
    int next_offer, next_pickup;
    long long cut;
    struct char_row chars[ROWS];
    struct depot_row depot[ROWS];
    struct tab_row tab[TAB_ROWS];
    struct grave_row grave[GRAVES];
    struct kept_row kept[KEPT];
    struct blob clan;
    int club, next_grave, next_kept;
    unsigned long long last_save;
};

static struct shared {
    struct db disk; // what is left after a crash
    int points; // the process came this far
    int queries;
    int done;
} *shared;
static struct db work; // the same, and what the open transaction did
static int in_trx, my_errno, affected, no_rows, last_ID;
#define NOBODYS -1
#define RELEASES -2
static int full; // the disk of the database. 1: for everybody, NOBODYS: for what is saved without a character, RELEASES: for a stash that is let go after a refusal, else only for the save of this one
static int trx_of, skipped; // whom the transaction is for; seconds that passed

enum { KILL,
       LOST,
       LOST_AFTER,
       DEADLOCK,
       DEADLOCK_ROWS }; // while the rows of a locking select are sent
static int fault, fault_at, points, queries, armed;

static void stop(void) {
    fflush(stdout);
    _exit(3);
}

// may be the last thing that happens here
static void point(void) {
    if (!armed) return;
    shared->points = ++points;
    if (fault == KILL && points == fault_at) _exit(9);
}

struct answer {
    int rows, next;
    struct {
        char *data[16];
        unsigned long len[16];
    } row[GRAVES];
    char number[GRAVES * 3][24];
    int numbers;
};
static struct answer now;

static void col(int row, int n, const void *data, int len) {
    now.row[row].data[n] = (char *)data;
    now.row[row].len[n] = len;
}
static void num(int row, int n, int value) {
    char *p = now.number[now.numbers++];

    snprintf(p, sizeof(now.number[0]), "%d", value);
    col(row, n, p, strlen(p));
}
static void text(int row, int n, const char *s) { col(row, n, s, strlen(s)); }

static int number_after(const char *q, const char *what, int *value) {
    const char *p = strstr(q, what);

    if (p) *value = atoi(p + strlen(what));
    return p != NULL;
}

static unsigned long long keep_after(const char *q, const char *what) {
    const char *p = strstr(q, what);

    return p ? strtoull(p + strlen(what), NULL, 10) : 0;
}

// x'...' has hex digits, '...' what db_escape() made
static int unhex(const char *p, unsigned char *to, int size) {
    int n;

    if (p[-2] != 'x') {
        for (n = 0; *p != '\'' && n < size; n++, p++) to[n] = *p != '\\' ? *p : *++p == '0' ? 0
            : *p == 'n'                                                                     ? '\n'
            : *p == 'r'                                                                     ? '\r'
            : *p == 'Z'                                                                     ? 26
                                                                                            : *p;
    } else
        for (n = 0; p[0] != '\'' && n < size; n++, p += 2) {
            to[n] = (p[0] > '9' ? p[0] - 'a' + 10 : p[0] - '0') * 16 + (p[1] > '9' ? p[1] - 'a' + 10 : p[1] - '0');
        }
    if (*p != '\'') {
        printf("FAIL the test's database: a blob is too long\n");
        stop();
    }
    return n;
}
static void blob_after(const char *q, const char *what, struct blob *b) {
    const char *p = strstr(q, what);

    if (p) b->len = unhex(p + strlen(what), b->data, BLOB);
}

static struct char_row *char_row(int ID) {
    int n;

    for (n = 0; n < ROWS; n++)
        if (work.chars[n].ID == ID) return work.chars + n;
    return NULL;
}
static struct depot_row *depot_row(int ID) {
    int n;

    for (n = 0; n < ROWS; n++)
        if (work.depot[n].ID == ID) return work.depot + n;
    return NULL;
}

static struct craft_row *craft_row(int ID, int make) {
    int n;

    for (n = 0; n < ROWS && work.crafts[n].ID; n++)
        if (work.crafts[n].ID == ID) return work.crafts + n;
    if (!make || n == ROWS) return NULL;
    work.crafts[n].ID = ID;
    return work.crafts + n;
}

static void unknown(const char *q) {
    printf("FAIL the test's database doesn't know %.200s\n", q);
    stop();
}

// offers and what waits to be picked up (market.c)
static int number_or(const char *q, const char *what, int def) {
    int value = def;

    number_after(q, what, &value);
    return value;
}

static void item_of(const char *q, struct item *in) { // the longest blob
    const char *p, *found = NULL;

    for (p = q; (p = strstr(p, "x'")); p++)
        if (strcspn(p + 2, "'") == sizeof(*in) * 2) found = p + 2;
    if (!found) unknown(q);
    unhex(found, (unsigned char *)in, sizeof(*in));
}

static void offer_columns(const struct offer_row *r) {
    num(now.rows, 0, r->ID), num(now.rows, 1, r->sID), num(now.rows, 2, r->price), num(now.rows, 3, r->amount), num(now.rows, 4, r->gross);
    text(now.rows, 5, r->item.name), num(now.rows, 6, SAVE_VERSION), col(now.rows, 7, &r->item, sizeof(r->item));
    now.rows++;
}

static int by_price(const void *a, const void *b) {
    const struct offer_row *x = *(const struct offer_row *const *)a, *y = *(const struct offer_row *const *)b;

    return x->price != y->price ? x->price - y->price : x->ID - y->ID;
}

static int market_query(const char *q) {
    const char *where = strstr(q, " where "), *p;
    struct offer_row *o, *found[OFFERS];
    struct pickup_row *w;
    int n, cnt = 0, sID;

    if (!where) where = "";
    if (!strncmp(q, "insert into market_offer ", 25)) {
        for (o = work.offer; o->ID; o++)
            if (o == work.offer + OFFERS - 1) unknown("so many offers");
        memset(o, 0, sizeof(*o));
        if (!(p = strstr(q, "values (")) || sscanf(p, "values (%d,%*d,%*d,x'%32[0-9a-f]',%d,", &o->sID, o->key, &o->pooled) != 3) unknown(q);
        if (!(p = strstr(q, ",x'") + 3) || !(p = strstr(p, ",x'"))) unknown(q);
        for (n = 0; n < 4; p--) n += p[-1] == ','; // price, amount, units, save_version
        if (sscanf(p, ",%d,%d,", &o->price, &o->amount) != 2) unknown(q);
        item_of(q, &o->item);
        last_ID = o->ID = ++work.next_offer;
        affected = 1;
        return 1;
    }
    if (!strncmp(q, "insert into pickup ", 19)) {
        for (w = work.pickup; w->ID; w++)
            if (w == work.pickup + OFFERS - 1) unknown("so many things to pick up");
        memset(w, 0, sizeof(*w));
        p = strstr(q, "values (");
        if (strstr(q, "(sID,source,ref,created,text,gold,amount,save_version,item,claim)")) {
            if (sscanf(p, "values (%d,%d,%d,%*d,'%*[^']',%lld,%d,", &w->sID, &w->source, &w->ref, &w->gold, &w->amount) != 5) unknown(q);
            item_of(q, &w->item);
            w->claim = atoi(strrchr(q, ',') + 1);
        } else if (strstr(q, "(sID,source,created,text,gold,claim)")) {
            if (sscanf(p, "values (%d,%d,%*d,'%*[^']',%lld,%d)", &w->sID, &w->source, &w->gold, &w->claim) != 4) unknown(q);
        } else if (strstr(q, "(sID,source,ref,created,text,num,gold)")) {
            if (sscanf(p, "values (%d,%d,%d,%*d,'%*[^']',%d,%lld)", &w->sID, &w->source, &w->ref, &w->num, &w->gold) != 5) unknown(q);
        } else unknown(q);
        last_ID = w->ID = ++work.next_pickup;
        affected = 1;
        return 1;
    }
    if (!strncmp(q, "insert into market_sale ", 24)) {
        long long cut;

        if (sscanf(strstr(q, "values ("), "values (%*d,x'%*[0-9a-f]','%*[^']',%*d,%*d,%lld,", &cut) != 1) unknown(q);
        work.cut += cut;
        return 1;
    }
    if (strstr(q, " from market_offer where ") || !strncmp(q, "update market_offer ", 20)) {
        for (o = work.offer; o < work.offer + OFFERS; o++) {
            if (!o->ID || (strstr(where, " ID=") && number_or(where, " ID=", 0) != o->ID)) continue;
            if ((p = strstr(where, "mkey=x'")) && strncmp(p + 7, o->key, 32)) continue;
            if (strstr(where, "pooled=") && number_or(where, "pooled=", 0) != o->pooled) continue;
            if (strstr(where, "sID=") && number_or(where, "sID=", 0) != o->sID) continue;
            if (strstr(where, "sID<>") && number_or(where, "sID<>", 0) == o->sID) continue;
            found[cnt++] = o;
        }
        qsort(found, cnt, sizeof(*found), by_price);
        affected = cnt;
        for (n = 0; n < cnt; n++) {
            o = found[n];
            if (*q == 'd') o->ID = 0;
            else if (*q == 'u') {
                o->amount -= number_or(q, "amount=amount-", 0);
                o->gross += number_or(q, "gross=gross+", 0);
            } else if (!strncmp(q, "select ID from", 14)) num(now.rows++, 0, o->ID);
            else if (!strncmp(q, "select ID,sID,price,amount,gross,name,save_version,item from", 60)) offer_columns(o);
            else if (!strncmp(q, "select ID,amount,save_version,item,sID from", 43)) {
                num(now.rows, 0, o->ID), num(now.rows, 1, o->amount), num(now.rows, 2, SAVE_VERSION), col(now.rows, 3, &o->item, sizeof(o->item)), num(now.rows, 4, o->sID);
                now.rows++;
            } else unknown(q);
        }
        return 1;
    }
    if (strstr(q, " from pickup where ") || !strncmp(q, "update pickup ", 14)) {
        if (!strncmp(q, "select count(*),", 16)) return 1; // what waits for him, only told
        sID = number_or(where, "sID=", 0);
        for (w = work.pickup; w < work.pickup + OFFERS; w++) {
            if (!w->ID || (sID && w->sID != sID)) continue;
            if (!strncmp(q, "select ID from", 14)) {
                if (w->amount) num(now.rows++, 0, w->ID);
            } else if (!strncmp(q, "select ID,save_version,item,amount,gold from", 44)) {
                if (w->claim != number_or(where, "claim=", 0) || w->mark != strtoul(strstr(where, "mark=") + 5, NULL, 10)) continue;
                num(now.rows, 0, w->ID), num(now.rows, 1, SAVE_VERSION), col(now.rows, 2, &w->item, sizeof(w->item)), num(now.rows, 3, w->amount), num(now.rows, 4, w->gold);
                now.rows++;
            } else if (!strncmp(q, "select amount from pickup where ref=", 36)) {
                if (w->ref == number_or(where, "ref=", 0) && w->source == number_or(where, "source=", 0)) num(now.rows++, 0, w->amount);
            } else if (!strncmp(q, "update pickup set claim=0 where claim=", 38) && strstr(where, "mark=")) {
                if (w->claim == number_or(where, "claim=", 0) && w->mark == strtoul(strstr(where, "mark=") + 5, NULL, 10)) w->claim = 0, affected++;
            } else if (!strncmp(q, "delete from", 11)) {
                if (w->ID == number_or(where, "ID=", 0) && !w->amount && !w->gold) w->ID = 0;
            } else if (strstr(q, "set num=num+")) {
                if (w->ref != number_or(where, "ref=", 0) || w->source != number_or(where, "source=", 0) || w->claim) continue;
                if (affected && strstr(where, " limit 1")) continue;
                w->num += number_or(q, "num=num+", 0), w->gold += number_or(q, "gold=gold+", 0);
                affected++;
            } else if (strstr(q, "set amount=amount-")) {
                int amount = number_or(q, "amount=amount-", 0), gold = number_or(q, "gold=gold-", 0);

                if (w->ID != number_or(where, " ID=", 0) || w->claim != number_or(where, "claim=", 0) || w->amount < amount || w->gold < gold) continue;
                w->amount -= amount, w->gold -= gold, w->claim = 0;
                affected++;
            } else if (strstr(q, ",mark=") && *q == 'u') {
                int only = number_or(where, "or ID=", 0);
                struct char_row *r = char_row(w->claim);

                if ((only && w->ID != only) || (w->claim && r && r->area)) continue;
                w->claim = number_or(q, "claim=", 0), w->mark = strtoul(strstr(q, "mark=") + 5, NULL, 10);
                affected++;
            } else if (!strncmp(q, "update pickup set claim=0 where claim=", 38)) {
                if (w->claim == number_or(where, "claim=", 0)) w->claim = 0, affected++;
            } else if (!strncmp(q, "update pickup set claim=0 where ID=", 35)) {
                if (w->ID == number_or(where, "ID=", 0) && w->claim == number_or(where, "claim=", 0)) w->claim = 0, affected++;
            } else unknown(q);
        }
        return 1;
    }
    if (strstr(q, "market_") || strstr(q, "pickup")) {
        if (strncmp(q, "create", 6) && strncmp(q, "select buyer", 12) && strncmp(q, "select (select", 14) && strncmp(q, "delete from market_sale", 23)) unknown(q);
        return 1;
    }
    return 0;
}

static void execute(const char *q) {
    int n, ID = 0, area = 0, mirror = 0, cID = 0, value;
    unsigned long long keep;
    const char *p, *where = NULL;

    affected = 0;
    for (p = strstr(q, " where "); p; p = strstr(p + 1, " where ")) where = p; // the last: blobs may say so as well
    if (!where) where = "";
    if (market_query(q)) return;

    if (!strncmp(q, "update chars set chr='", 22)) {
        struct char_row *r;

        number_after(where, "ID=", &ID), number_after(where, "current_area=", &area), number_after(where, "current_mirror=", &mirror);
        if (!(r = char_row(ID)) || r->area != area || r->mirror != mirror) return;
        affected = 1;
        blob_after(q, "chr='", &r->chr), blob_after(q, ",item='", &r->item), blob_after(q, ",ppd='", &r->ppd);
        if (strstr(q, "',save_version=") && strstr(q, ",current_area=0,current_mirror=0,")) r->area = r->mirror = 0;
    } else if (!strncmp(q, "update chars set current_area=", 30)) {
        struct char_row *r;

        number_after(where, "ID=", &ID);
        if (!(r = char_row(ID))) return;
        if (number_after(where, "current_area=", &area) && r->area != area) return;
        r->area = atoi(q + 30);
        number_after(q, "current_mirror=", &r->mirror);
    } else if (!strncmp(q, "update depot set ", 17)) {
        struct depot_row *r;

        number_after(where, "ID=", &ID);
        if (!(r = depot_row(ID))) return;
        if (number_after(where, "area=", &area) && r->area != area) return;
        affected = 1;
        if (strstr(q, "data=NULL")) r->data.len = 0;
        if (strstr(q, "set gold=")) {
            number_after(q, "gold=", &r->gold), number_after(q, "graves=", &r->graves);
            number_after(q, "version=", &r->version);
        }
        if ((p = strstr(q, "area=")) && p < where) {
            r->area = atoi(p + 5);
            number_after(p, "mirror=", &r->mirror);
            number_after(p, "cID=", &r->cID);
        }
    } else if (!strncmp(q, "replace into stash_tab ", 23)) {
        struct tab_row *r;
        int tab, color, version;

        if (sscanf(strstr(q, "values ("), "values (%d,%d,%d,%d,'", &ID, &tab, &color, &version) != 4) unknown(q);
        for (r = work.tab; r->ID && (r->ID != ID || r->tab != tab); r++)
            if (r == work.tab + TAB_ROWS - 1) unknown("so many tabs");
        r->ID = ID, r->tab = tab, r->color = color;
        memset(r->name, 0, sizeof(r->name));
        p = strchr(q, '\'') + 1;
        unhex(p, (unsigned char *)r->name, STASH_NAME);
        blob_after(p, "','", &r->items);
    } else if (!strncmp(q, "insert into depot (ID,", 22)) {
        for (n = 0; n < ROWS && work.depot[n].ID; n++);
        if (n == ROWS || sscanf(strstr(q, "values ("), "values (%d,%d,%d,%d,%d", &work.depot[n].ID, &work.depot[n].area, &work.depot[n].mirror, &work.depot[n].cID, &work.depot[n].version) != 5) unknown(q);
    } else if (!strncmp(q, "insert into depot_old ", 22)) { // nobody reads it
    } else if (!strncmp(q, "select count(*) from graves where cID=", 38)) {
        int cnt = 0;

        for (n = 0; n < GRAVES; n++) cnt += work.grave[n].ID && work.grave[n].cID == atoi(q + 38) && !work.grave[n].area;
        num(now.rows++, 0, cnt);
    } else if (!strncmp(q, "insert into graves ", 19)) {
        struct grave_row *r;

        for (r = work.grave; r->ID; r++)
            if (r == work.grave + GRAVES - 1) unknown("so many graves");
        r->ID = ++work.next_grave;
        p = strstr(q, "values (");
        if (sscanf(p, "values (%d,%d,%d,%d,%d,%llu,'", &r->cID, &value, &r->version, &r->area, &r->mirror, &r->keep) != 6) unknown(q);
        unhex(strchr(p, '\'') + 1, (unsigned char *)&r->item, sizeof(r->item));
    } else if (!strncmp(q, "insert into clan_armory ", 24)) {
        struct kept_row *r;

        for (r = work.kept; r->ID; r++)
            if (r == work.kept + KEPT - 1) unknown("so many items in the armory");
        r->ID = ++work.next_kept;
        if (sscanf(strstr(q, "values ("), "values (%d,%d,%d,", &r->clan, &r->serial, &r->donor) != 3) unknown(q);
        unhex(strchr(q, '\'') + 1, (unsigned char *)&r->item, sizeof(r->item));
        last_ID = r->ID;
    } else if (!strncmp(q, "select count(*) from clan_armory where borrower=", 48)) {
        num(now.rows++, 0, 0);
    } else if (!strncmp(q, "select ID from clan_armory ", 27) || !strncmp(q, "select count(*) from clan_armory ", 33)) {
        int serial = 0, cnt = 0;

        number_after(where, "clan=", &ID), number_after(where, "clan_serial=", &serial);
        for (n = 0; n < KEPT; n++) {
            struct kept_row *r = work.kept + n;

            if (!r->ID || r->clan != ID || r->serial != serial) continue;
            cnt++;
            if (q[7] == 'I') num(now.rows++, 0, r->ID);
        }
        if (q[7] == 'c') num(now.rows++, 0, cnt);
    } else if (!strncmp(q, "delete from graves where ID=", 28)) {
        for (n = 0; n < GRAVES; n++)
            if (work.grave[n].ID == atoi(q + 28)) work.grave[n].ID = 0;
    } else if (!strncmp(q, "delete from graves", 18) || !strncmp(q, "update graves set area=0,mirror=0,keep=0", 40)) {
        number_after(where, "area=", &area), number_after(where, "mirror=", &mirror), keep = keep_after(where, "keep=");
        for (n = 0; n < GRAVES; n++) {
            struct grave_row *r = work.grave + n;

            if (!r->ID || r->area != area || r->mirror != mirror || r->keep != keep) continue;
            if (*q == 'd') r->ID = 0;
            else r->area = r->mirror = r->keep = 0;
        }
    } else if (!strncmp(q, "update clans set data='", 23)) blob_after(q, "data='", &work.clan);
    else if (!strncmp(q, "update clubs set ", 17)) number_after(q, "money=", &work.club);
    else if (!strncmp(q, "replace into last_save ", 23)) work.last_save = strtoull(strrchr(q, ',') + 1, NULL, 10);
    else if (!strncmp(q, "select nr from last_save", 24)) {
        now.rows = work.last_save == strtoull(strstr(q, "nr=") + 3, NULL, 10);
    } else if (!strncmp(q, "select ID from chars", 20)) {
        number_after(where, "current_area=", &area);
        for (p = strstr(q, " in (") + 5; *p != ')'; p += strcspn(p, ",)"), p += *p == ',') {
            struct char_row *r = char_row(atoi(p));

            if (r && r->area == area) num(now.rows++, 0, r->ID);
        }
    } else if (!strncmp(q, "select ID from depot", 20)) {
        number_after(where, "area=", &area);
        for (p = strstr(q, " in (") + 5; *p != ')'; p += strcspn(p, ",)"), p += *p == ',') {
            struct depot_row *r = depot_row(atoi(p));

            if (r && r->area == area) num(now.rows++, 0, r->ID);
        }
    } else if (!strncmp(q, "select ID,item,save_version from graves", 39)) {
        number_after(where, "cID=", &cID);
        for (n = 0; n < GRAVES; n++) {
            struct grave_row *r = work.grave + n;

            if (!r->ID || r->cID != cID || r->area) continue;
            num(now.rows, 0, r->ID);
            col(now.rows, 1, &r->item, sizeof(r->item));
            num(now.rows++, 2, r->version);
        }
    } else if (!strncmp(q, "update clan_armory set borrower=", 32)) affected = 1;
    else if (!strncmp(q, "select ID,save_version,item,loan from clan_armory ", 50)) {
        number_after(where, "ID=", &ID);
        for (n = 0; n < KEPT; n++) {
            if (work.kept[n].ID != ID) continue;
            num(0, 0, ID), text(0, 1, "4"), col(0, 2, &work.kept[n].item, sizeof(struct item)), text(0, 3, "1");
            now.rows = 1;
        }
    } else if (!strncmp(q, "select tab,color,save_version,name,items from stash_tab ", 56)) {
        number_after(where, "ID=", &ID);
        for (n = 0; n < TAB_ROWS; n++) {
            struct tab_row *r = work.tab + n;

            if (r->ID != ID) continue;
            num(now.rows, 0, r->tab), num(now.rows, 1, r->color), num(now.rows, 2, SAVE_VERSION);
            text(now.rows, 3, r->name), col(now.rows++, 4, r->items.data, r->items.len);
        }
    } else if (!strncmp(q, "select data,area,mirror,cID,version,gold,graves,bought from depot", 65)) {
        struct depot_row *r;

        number_after(where, "ID=", &ID);
        if (!(r = depot_row(ID))) return;
        col(0, 0, r->data.len ? r->data.data : NULL, r->data.len);
        num(0, 1, r->area), num(0, 2, r->mirror), num(0, 3, r->cID), num(0, 4, r->version), num(0, 5, r->gold);
        num(0, 6, r->graves), num(0, 7, r->bought);
        now.rows = 1;
    } else if (!strncmp(q, "insert into craft_account (ID,", 30)) {
        struct craft_row *c;
        int a = 0, b = 0;

        if (sscanf(strstr(q, "values ("), "values (%d,%d,%d", &ID, &a, &b) < 2 || !(c = craft_row(ID, 1))) unknown(q);
        else if (!strncmp(q + 30, "mastery,changes)", 16)) {
            if (!c->r.mastery || c->r.changes < b) c->r.mastery = a;
            c->r.changes = max(c->r.changes, b);
        } else if (!strncmp(q + 30, "miner,dug)", 10)) {
            if (!c->r.miner) c->r.dug = max(c->r.dug, b);
            c->r.miner = 1;
        } else if (!strncmp(q + 30, "dug)", 4)) c->r.dug += a;
        else unknown(q);
    } else if (!strncmp(q, "insert into craft_recipe (ID,recipe,tier) values ", 49)) {
        struct craft_row *c;
        int recipe;

        for (p = q + 48; p && sscanf(p + 1, "(%d,%d,%d)", &ID, &recipe, &value) == 3; p = strstr(p + 1, "),"), p = p ? p + 1 : NULL) {
            if (!(c = craft_row(ID, 1)) || recipe < 0 || recipe >= CRAFT_RECIPES) unknown(q);
            c->r.tier[recipe] = max(c->r.tier[recipe], value);
        }
    } else if (!strncmp(q, "select mastery,changes,miner,dug from craft_account", 51)) {
        struct craft_row *c;

        number_after(where, "ID=", &ID);
        if (!(c = craft_row(ID, 0))) return;
        num(0, 0, c->r.mastery), num(0, 1, c->r.changes), num(0, 2, c->r.miner), num(0, 3, c->r.dug);
        now.rows = 1;
    } else if (!strncmp(q, "select recipe,tier from craft_recipe", 36)) {
        struct craft_row *c;

        number_after(where, "ID=", &ID);
        if (!(c = craft_row(ID, 0))) return;
        for (n = 0; n < CRAFT_RECIPES; n++)
            if (c->r.tier[n]) num(now.rows, 0, n), num(now.rows, 1, c->r.tier[n]), now.rows++;
    } else if (!strncmp(q, "select sID,chr", 14)) { // who logs in is always the first one
        struct char_row *r = work.chars;

        num(0, 0, r->sID), col(0, 1, r->chr.data, r->chr.len), col(0, 2, r->item.data, r->item.len), text(0, 3, "Testman");
        num(0, 4, r->area), num(0, 5, areaID), num(0, 6, r->ID), col(0, 7, r->ppd.data, r->ppd.len);
        text(0, 8, "1"), num(0, 9, r->mirror), text(0, 10, "0"), text(0, 11, "0"), num(0, 12, SAVE_VERSION);
        now.rows = 1;
    } else if (!strncmp(q, "select password", 15)) {
        text(0, 0, "x"), text(0, 1, "N"), text(0, 2, "0"), text(0, 3, "0"), text(0, 4, "Logged"), text(0, 5, "0");
        now.rows = 1;
    } else if (!strncmp(q, "select count(*)", 15)) {
        text(0, 0, "0");
        now.rows = 1;
    } else if (!strncmp(q, "select ID,server,port", 21)) {
        num(0, 0, areaID), text(0, 1, "1"), text(0, 2, "1"), num(0, 3, time_now), text(0, 4, "1"), text(0, 5, "0");
        now.rows = 1;
    } else if (strstr(q, " graves") || strstr(q, " depot") || strstr(q, " stash_tab") || strstr(q, " clans set") || strstr(q, " clubs set") || strstr(q, " clan_armory") || strstr(q, " craft_")) unknown(q);
}

static void to_disk(void) {
    shared->disk = work;
}

// ----- how much saving costs (exchange_test.sh bench <players> <file>) -----

static int bench;
static FILE *bench_file; // the queries of the first round, for a real database
static long long bench_bytes;

static int bench_query(const char *q) {
    const char *p;

    memset(&now, 0, sizeof(now));
    bench_bytes += strlen(q);
    if (bench_file) fprintf(bench_file, "%s;\n", q);
    if (!strncmp(q, "select ID from chars", 20) || !strncmp(q, "select ID from depot", 20))
        for (p = strstr(q, " in ("); p; p = strchr(p + 1, ',')) now.rows++;
    return 0;
}

int __wrap_mysql_query(MYSQL *my, const char *q) {
    // a single change can fail, too: market.c claims what waits in one
    int alone = !in_trx && !strncmp(q, "update pickup ", 14), saves = !strncmp(q, "start", 5) || in_trx || alone;

    if (bench) return bench_query(q);
    point();
    memset(&now, 0, sizeof(now));
    my_errno = 0;

    if (armed && saves) {
        shared->queries = ++queries;
        if (fault == DEADLOCK_ROWS) no_rows = queries == fault_at && strstr(q, " for update");
        else if (fault != KILL && queries == fault_at) {
            if (fault == LOST_AFTER && alone) {
                execute(q);
                to_disk();
            } else if (fault == LOST_AFTER && !strcmp(q, "commit")) to_disk();
            else work = shared->disk;
            in_trx = 0;
            my_errno = fault == DEADLOCK ? ER_LOCK_DEADLOCK : CR_SERVER_LOST;
            return 1;
        }
    }

    if (!strncmp(q, "select ID from chars", 20)) trx_of = atoi(strstr(q, " in (") + 5);
    if (full && (full == 1 || (full == NOBODYS ? in_trx && !trx_of : full == RELEASES ? strstr(q, "set area=-1,mirror=-1,cID=-1 where") != NULL
                                                                                      : in_trx && full == trx_of)) &&
        strncmp(q, "select", 6) && strncmp(q, "start", 5) && strcmp(q, "commit") && strcmp(q, "rollback")) {
        my_errno = ER_RECORD_FILE_FULL;
        return 1;
    }

    if (!strcmp(q, "start transaction")) in_trx = 1, trx_of = 0;
    else if (!strcmp(q, "rollback")) {
        work = shared->disk;
        in_trx = 0;
    } else if (!strcmp(q, "commit")) {
        to_disk();
        in_trx = 0;
        point();
    } else {
        execute(q);
        if (!in_trx) to_disk();
    }
    return 0;
}
MYSQL_RES *__wrap_mysql_store_result(MYSQL *my) {
    static struct answer answers[16]; // more than are read at the same time
    static int next;
    struct answer *a = answers + next++ % 16;
    int n, m;

    if (no_rows) {
        no_rows = 0;
        work = shared->disk;
        in_trx = 0;
        my_errno = ER_LOCK_DEADLOCK;
        return NULL;
    }
    *a = now;
    for (n = 0; n < a->rows; n++)
        for (m = 0; m < 16; m++) // the numbers live in the answer itself
            if (a->row[n].data[m] >= now.number[0] && a->row[n].data[m] < now.number[0] + sizeof(now.number)) a->row[n].data[m] += (char *)a - (char *)&now;
    return (MYSQL_RES *)a;
}
void __wrap_mysql_free_result(MYSQL_RES *res) {}
MYSQL_ROW __wrap_mysql_fetch_row(MYSQL_RES *res) {
    struct answer *a = (struct answer *)res;

    return a->next < a->rows ? a->row[a->next++].data : NULL;
}
unsigned long *__wrap_mysql_fetch_lengths(MYSQL_RES *res) {
    struct answer *a = (struct answer *)res;

    return a->row[a->next - 1].len;
}
my_ulonglong __wrap_mysql_num_rows(MYSQL_RES *res) { return ((struct answer *)res)->rows; }
my_ulonglong __wrap_mysql_insert_id(MYSQL *my) { return last_ID; }
my_ulonglong __wrap_mysql_affected_rows(MYSQL *my) { return affected; }
unsigned int __wrap_mysql_errno(MYSQL *my) { return my_errno; }
const char *__wrap_mysql_error(MYSQL *my) { return ""; }
void __wrap_mysql_close(MYSQL *my) {}
MYSQL *__wrap_mysql_real_connect(MYSQL *my, const char *host, const char *user, const char *pass, const char *db, unsigned int port, const char *sock, unsigned long flags) { return my; }
time_t __real_time(time_t *t);
time_t __wrap_time(time_t *t) { return __real_time(t) + skipped; }
unsigned int __wrap_sleep(unsigned int seconds) { return 0; }
unsigned long __wrap_mysql_real_escape_string(MYSQL *my, char *to, const char *from, unsigned long len) {
    printf("FAIL the connection is used outside the database thread, which may just be closing it\n");
    stop();
    return 0;
}
// what the market said last
static int said;
int __real_ext_send(int nr, int sub, const void *data, int len);
int __wrap_ext_send(int nr, int sub, const void *data, int len) {
    if (sub == EXT_SV_MARKET && *(const unsigned char *)data == MARKET_SV_RESULT) said = ((const unsigned char *)data)[1];
    return __real_ext_send(nr, sub, data, len);
}
int __wrap_argon2id_verify_password(const char *stored, const char *pass, const char *pepper) { return 1; }

// ----- counting -----

#define TAGS 8
struct total {
    int item[TAGS];
    int silver; // units of the metal, and of what was made of it
    int essences; // and what they paid for
    long long gold;
};

static void count_item(struct total *t, const struct item *in) {
    if (!in->flags) return;
    if (in->flags & IF_MONEY) t->gold += in->value;
    else if (in->driver == IDR_ENHANCE) t->silver += market_units(in);
    else if (in->flags & IF_MASTERWORK) t->silver += craft_gear[0].silver;
    else if (in->driver == IDR_ESSENCE) t->essences += *(int *)in->drdata;
    else if (!strncmp(in->description, "tag ", 4)) t->item[atoi(in->description + 4)]++;
}

static void count(struct total *t, const struct db *db) {
    static unsigned char buf[sizeof(struct depot_ppd) + sizeof(struct item) * (INVENTORYSIZE + 2)];
    const struct depot_ppd *depot = (void *)buf;
    int n, m, len;

    memset(t, 0, sizeof(*t));
    for (n = 0; n < ROWS; n++) {
        const struct char_row *c = db->chars + n;
        const struct depot_row *d = db->depot + n;

        if (c->ID) {
            t->gold += ((const struct character *)c->chr.data)->gold;
            len = uncompress_string(buf, (unsigned char *)c->item.data, sizeof(buf));
            for (m = 0; m < len / (int)sizeof(struct item); m++) count_item(t, (struct item *)buf + m);
        }
        if (d->ID) t->gold += d->gold;
        t->essences += db->crafts[n].r.changes * CRAFT_CHANGE_ESSENCE;
        if (craft_knows(&db->crafts[n].r, CRAFT_GEAR)) t->gold += CRAFT_LESSON_GEAR * 100; // what the lesson cost
        if (d->ID && d->data.len) {
            memset(buf, 0, sizeof(buf));
            uncompress_string(buf, (unsigned char *)d->data.data, sizeof(buf));
            t->gold += depot->gold;
            for (m = 0; m < MAXDEPOT; m++) count_item(t, depot->itm + m);
        }
    }
    for (n = 0; n < TAB_ROWS; n++) {
        if (!db->tab[n].ID) continue;
        len = uncompress_string(buf, (unsigned char *)db->tab[n].items.data, sizeof(buf));
        for (m = 0; m < len / (int)sizeof(struct item); m++) count_item(t, (struct item *)buf + m);
    }
    for (n = 0; n < GRAVES; n++)
        if (db->grave[n].ID) count_item(t, &db->grave[n].item);
    for (n = 0; n < KEPT; n++)
        if (db->kept[n].ID) count_item(t, &db->kept[n].item);
    for (n = 0; n < OFFERS; n++) {
        for (m = 0; db->offer[n].ID && m < db->offer[n].amount; m++) count_item(t, &db->offer[n].item);
        for (m = 0; db->pickup[n].ID && m < db->pickup[n].amount; m++) count_item(t, &db->pickup[n].item);
        if (db->pickup[n].ID) t->gold += db->pickup[n].gold;
    }
    t->gold += db->cut; // gone from the game, but not lost
    if (db->clan.len) t->gold += ((const struct clan *)db->clan.data)->depot.money * 100;
    t->gold += db->club;
}

// ----- the world -----

static int A, B, C, npc; // three players and somebody to talk to

static int player_at(int x, int y, const char *name) {
    static int ID = 5000;
    int cn = create_char("new_warrior_m", 0), n;

    ch[cn].flags |= CF_USED | CF_ALIVE | CF_PLAYER;
    ch[cn].ID = ch[cn].sID = ID++;
    strcpy(ch[cn].name, name);
    ch[cn].level = 20;
    ch[cn].exp = ch[cn].exp_used = 200000;
    ch[cn].tmpa = ch[cn].resta = areaID + 1;
    ch[cn].tmpx = ch[cn].tmpy = ch[cn].restx = ch[cn].resty = 10;
    ch[cn].mirror = 1;
    ch[cn].gold = 100000;
    set_data(cn, DRD_MISC_PPD, sizeof(struct misc_ppd));
    update_char(cn);
    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
    ch[cn].duration = 1000;
    if (!drop_char(cn, x, y, 0)) {
        printf("FAIL no room for %s\n", name);
        stop();
    }

    for (n = 0; work.chars[n].ID; n++);
    work.chars[n].ID = work.chars[n].sID = ch[cn].ID;
    work.depot[n].ID = ch[cn].ID;
    work.depot[n].gold = 5000;
    work.depot[n].version = STASH_VERSION;
    work.depot[n].area = work.depot[n].mirror = work.depot[n].cID = -1; // nobody has it
    work.chars[n].area = areaID;
    work.chars[n].mirror = areaM;
    return cn;
}

static int npc_at(int x, int y, int driver) {
    int cn = create_char("new_warrior_m", 0);

    ch[cn].flags |= CF_USED | CF_ALIVE;
    ch[cn].driver = driver;
    ch[cn].duration = 1000;
    update_char(cn);
    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
    drop_char(cn, x, y, 0);
    return cn;
}

static int next_tag;
static int give(int cn) {
    int in = create_item("torch");

    snprintf(it[in].description, sizeof(it[in].description), "tag %d", next_tag++);
    if (!give_char_item(cn, in)) stop();
    return in;
}

static int steps, save_step, late;
static int *save_who;

// between two steps of an exchange
static void step(void) {
    point();
    if (!late) tick_login();
    stash_tick();
    if (++steps == save_step && *save_who && ch[*save_who].flags && ch[*save_who].ID) save_char(*save_who, 0);
    ticker++;
    point();
}

static void leaves(int *cn) {
    kick_char(*cn);
    *cn = 0;
}

static void acts(int cn, int action, int act1, int dir) {
    ch[cn].action = action;
    ch[cn].act1 = act1;
    ch[cn].dir = dir;
    ch[cn].step = ch[cn].duration = 1;
    tick_char();
    if (ch[cn].flags) ch[cn].duration = 1000;
}

static void hears(int cn, int co, const char *what) {
    char buf[200];

    snprintf(buf, sizeof(buf), "%s says: \"%s\"", ch[co].name, what);
    notify_char(cn, NT_TEXT, LOG_TALK, (int)xstrdup(buf, IM_TALK), co);
    char_driver(ch[cn].driver, CDT_DRIVER, cn, 0, 0);
}

static void needs(int ok, const char *what) {
    if (ok) return;
    printf("FAIL the exchange itself: %s\n", what);
    stop();
}

// ----- the exchanges -----

static int in1, in2, in3;

static void two_players(void) {
    A = player_at(30, 30, "Anna");
    B = player_at(31, 30, "Bert");
    in1 = give(A);
    in2 = give(B);
    if (ch[B].citem) store_citem(B);
}

static void three_players(void) {
    two_players();
    C = player_at(32, 30, "Carl");
}

static void give_play(void) {
    acts(A, AC_GIVE, B, DX_RIGHT);
    needs(it[in1].carried == B, "Bert has it");
    step();
    leaves(&A);
    step();
}

static void chain_play(void) {
    acts(A, AC_GIVE, B, DX_RIGHT);
    step();
    needs(ch[B].citem == in1, "Bert holds it");
    acts(B, AC_GIVE, C, DX_RIGHT);
    needs(it[in1].carried == C, "Carl has it");
    step();
    leaves(&C);
    step();
    leaves(&A);
    step();
}

static void ground_play(void) {
    acts(A, AC_DROP, in1, DX_DOWN);
    needs(it[in1].x, "it lies there");
    step();
    remove_char(A);
    remove_char(B);
    drop_char(B, 30, 30, 0);
    acts(B, AC_TAKE, in1, DX_DOWN);
    needs(it[in1].carried == B, "Bert picked it up");
    step();
    leaves(&B);
    step();
}

static void clan_start(void) {
    two_players();
    ch[A].clan = ch[B].clan = CLAN;
    clan[CLAN].depot.money = 1000;
    memcpy(work.clan.data, clan + CLAN, work.clan.len = sizeof(struct clan));
}
static void clan_play(void) { // as the clanmaster does
    clan_money_change(CLAN, 300, A);
    ch[A].gold -= 30000;
    step();
    clan_money_change(CLAN, -700, B);
    ch[B].gold += 70000;
    step();
    leaves(&B);
    step();
    db_update_clan(CLAN);
    step();
}

static void club_start(void) {
    two_players();
    npc = npc_at(30, 31, CDR_CLUBMASTER);
    strcpy(club[CLUB].name, "Testers");
    club_update_done = 1;
    club[CLUB].serial = 1;
    club[CLUB].paid = realtime + 100000;
    work.club = club[CLUB].money = 100000;
    ch[A].clan = CLUB + CLUBOFFSET;
    ch[A].clan_serial = 1;
    ch[A].clan_rank = 2;
}
static void club_play(void) {
    hears(npc, A, "deposit:300");
    needs(club[CLUB].money == 130000 && ch[A].gold == 70000, "the club has it");
    step();
    hears(npc, A, "withdraw:700");
    needs(club[CLUB].money == 60000 && ch[A].gold == 140000, "she has it");
    step();
}

// waits until it is here
static struct stash *stash_of(int cn) {
    struct stash *st;
    int n;

    for (n = 0; n < TICKS * 20; n++, ticker++) {
        if ((st = stash_get(cn))) return st;
        if (!stash_coming(cn)) break;
        tick_login();
        point();
        stash_tick();
    }
    return NULL;
}

static void depot_play(void) {
    struct stash *st;

    needs((st = stash_of(A)) != NULL, "her depot is here");
    stash_container(A, 0, 1, 1);
    needs(!ch[A].citem && st->tab[0]->itm[0].flags, "it lies in the depot");
    needs(stash_gold(A, st, 4000) && st->gold == 9000 && ch[A].gold == 96000, "and gold in the bank");
    step();
    needs((st = stash_of(A)) != NULL, "her depot is still here");
    stash_container(A, 0, 1, 0);
    needs(ch[A].citem, "she has it again");
    needs(!stash_gold(A, st, -9001) && stash_gold(A, st, -9000), "and all the gold");
    step();
    leaves(&A);
    step();
}

static void wanted_elsewhere(int cn) {
    char buf[40];

    snprintf(buf, sizeof(buf), "%10d:%4d:%4d", ch[cn].sID, areaID + 1, 1);
    stash_chat(buf);
}

// the stash goes to another area, and comes back with what lies in it
static void release_play(void) {
    struct stash *st;

    needs(stash_of(A) != NULL, "her depot is here");
    stash_container(A, 0, 1, 0);
    step();
    wanted_elsewhere(A);
    needs(!stash_peek(A), "she has it no more");
    step();
    tick_login();
    needs(work.depot[0].area == -1, "and it is free");
    needs((st = stash_of(A)) != NULL && st->tab[0]->itm[0].flags, "the item is in it");
    stash_container(A, 0, 1, 0);
    needs(ch[A].citem, "she has it again");
    wanted_elsewhere(A);
    step();
    leaves(&A);
    step();
}

// Two characters of one account, both at the depot
static void alts_start(void) {
    two_players();
    ch[B].sID = ch[A].sID;
}
static void alts_play(void) {
    struct stash *st;
    int n;

    needs((st = stash_of(A)) != NULL && st == stash_of(B), "both use the same");
    stash_container(A, 0, 1, 0);
    step();
    needs((st = stash_of(A)) != NULL, "still here");
    // both click the place in the same tick
    stash_container(B, 0, 1, 0);
    stash_container(A, 0, 1, 0);
    needs(ch[B].citem && !ch[A].citem, "only the first one gets it");
    step();
    needs((st = stash_of(A)) != NULL && stash_gold(A, st, 3000), "her gold");
    if (!stash_gold(B, st, -8000)) needs(0, "is his");
    leaves(&B);
    n = stash_peek(A) != NULL;
    needs(n, "she keeps the depot when he goes");
    step();
    leaves(&A);
    step();
    tick_login();
    needs(work.depot[0].area == -1, "the last one leaves it free");
}

// Everything in one blob, as 3.5 kept it
static void old_start(void) {
    static struct depot_ppd old;
    static char text[sizeof(old) * 4 + 256];
    int compress_escape_string(unsigned char *dst, unsigned char *src, int ilen, int *xlen);

    two_players();
    store_citem(A);
    old.itm[5] = old.itm[119] = it[in1];
    snprintf(old.itm[5].description, sizeof(old.itm[5].description), "tag %d", next_tag++);
    snprintf(old.itm[119].description, sizeof(old.itm[119].description), "tag %d", next_tag++);
    old.gold = 2500;
    text[2 + compress_escape_string((unsigned char *)text + 2, (unsigned char *)&old, sizeof(old), NULL)] = '\'';
    work.depot[0].data.len = unhex(text + 2, work.depot[0].data.data, BLOB);
    work.depot[0].version = 1;
    work.depot[0].gold = 0;
}
// 3.5 read one of any length
static void short_start(void) {
    static struct depot_ppd old;
    static char text[sizeof(old) * 4 + 256];
    int compress_escape_string(unsigned char *dst, unsigned char *src, int ilen, int *xlen);

    two_players();
    store_citem(A);
    old.itm[5] = it[in1];
    snprintf(old.itm[5].description, sizeof(old.itm[5].description), "tag %d", next_tag++);
    old.gold = 2500;
    text[2 + compress_escape_string((unsigned char *)text + 2, (unsigned char *)&old, sizeof(old) - 60 * sizeof(struct item), NULL)] = '\'';
    work.depot[0].data.len = unhex(text + 2, work.depot[0].data.data, BLOB);
    work.depot[0].version = 1;
    work.depot[0].gold = 0;
}
static void short_play(void) {
    struct stash *st = stash_of(A);

    needs(st && st->gold == 2500 && st->tab[0]->itm[5].flags, "what there is of it is read");
    step();
}
static void old_play(void) {
    struct stash *st;

    needs((st = stash_of(A)) != NULL, "the old depot is read");
    needs(st->gold == 2500 && st->tab[0]->itm[5].flags && st->tab[1]->itm[59].flags, "with everything in its place");
    needs(!work.depot[0].data.len && work.depot[0].version == STASH_VERSION, "and is a new one from now on");
    step();
    needs(stash_of(A) != NULL, "still here");
    stash_container(A, 119, 1, 0);
    needs(ch[A].citem, "she takes the last one out");
    step();
    leaves(&A);
    step();
}

// Stones from before the strength-only ones (docs/skill-limit.md) lie in the
// first and the last free tab and become new ones on the way out, once
static int old_stone(int place) {
    int in = create_item("alc_stone1");

    it[in].quality = 40;
    it[in].complexity = 60;
    snprintf(it[in].description, sizeof(it[in].description), "tag %d", next_tag++);
    it[in].carried = A;
    return ch[A].item[place] = in;
}
static int old_depot;
static void depot_here(void) {
    old_depot = create_item("torch");
    it[old_depot].flags |= IF_DEPOT;
    needs(set_item_map(old_depot, 30, 31), "a depot stands there");
}
static void stones_start(void) {
    nolimit_on = 0;
    two_players();
    store_citem(A);
    old_stone(40);
    old_stone(41);
    depot_here();
}
static void asks(int cn, int what, int a, int b, int c) {
    unsigned char data[7] = {what, a, b, c};
    struct stash *st = stash_peek(cn);

    ch[cn].action = AC_IDLE;
    ch[cn].dir = DX_DOWN; // looks at it
    ch[cn].con_in = old_depot;
    if (what != STASH_CL_PUT && st && st->tab[a]) memcpy(data + 3, &st->tab[a]->nr[b], 4);
    stash_receive(cn, data, what == STASH_CL_PUT ? 4 : 7);
}
static int strength(int in) {
    return it[in].quality == it[in].complexity ? it[in].quality : -1;
}
static void stones_play(void) {
    struct stash *st;
    int n;

    asks(A, STASH_CL_KNOWS, 0, 0, 0);
    needs(stash_of(A) != NULL, "her depot is here");
    asks(A, STASH_CL_PUT, 40, 0, 7);
    asks(A, STASH_CL_PUT, 41, STASH_FREE - 1, 9);
    needs(!ch[A].item[40] && !ch[A].item[41], "the old stones lie in two tabs");
    step();
    nolimit_on = 1;
    needs((st = stash_of(A)) != NULL && st->tab[0]->itm[7].quality == 40 && st->tab[STASH_FREE - 1]->itm[9].quality == 40, "and lie there as they were");
    asks(A, STASH_CL_TAKE, STASH_FREE - 1, 9, 0);
    for (n = 30; n < INVENTORYSIZE && it[ch[A].item[n]].ID != IID_ALCHEMY_INGREDIENT; n++);
    needs(n < INVENTORYSIZE && strength(ch[A].item[n]) == 100, "a new one comes into the backpack");
    stash_container(A, 7, 1, 0);
    needs(ch[A].citem && strength(ch[A].citem) == 100, "and by the old window onto the cursor");
    step();
    needs(stash_of(A) != NULL, "her depot is still here");
    it[ch[A].citem].quality = it[ch[A].citem].complexity = 130; // as from a stronger demon
    asks(A, STASH_CL_CURSOR, 2, 3, 0);
    needs(!ch[A].citem, "a new stone goes in");
    asks(A, STASH_CL_CURSOR, 2, 3, 0);
    needs(ch[A].citem && strength(ch[A].citem) == 130, "and comes out unchanged");
    step();
    nolimit_on = 0;
    leaves(&A);
    step();
}

// Somebody else's row is wrong, or hers: the save is refused, and everything
// of the account goes back to the last one that worked
static void stash_refused_play(void) {
    needs(stash_of(A) != NULL, "her depot is here");
    stash_container(A, 0, 1, 0);
    exchange(A, B);
    work.chars[1].area = areaID + 7;
    to_disk();
    save_char(A, 0);
    tick_login();
    stash_tick();
    needs(!ch[A].flags || !ch[A].ID, "she is sent out");
    A = 0;
    step();
    tick_login();
    needs(!work.chars[0].area && work.depot[0].area == -1, "and may come back");
}

static void deliver_start(void) {
    struct item in;
    int n;

    two_players();
    for (n = 0; n < 2; n++) {
        in = it[in1];
        snprintf(in.description, sizeof(in.description), "tag %d", next_tag++);
        in.carried = 0;
        work.grave[n].item = in;
        work.grave[n].ID = ++work.next_grave;
        work.grave[n].cID = ch[A].ID;
        work.grave[n].version = SAVE_VERSION;
    }
    in.flags |= IF_MONEY;
    in.value = 777;
    work.grave[2] = work.grave[1];
    work.grave[2].ID = ++work.next_grave;
    work.grave[2].item = in;
}
static void comes_back(void) {
    int area, cn, mirror, ID, n;

    for (n = 0; n < 4; n++) {
        if (find_login("Testman", "secret", &area, &cn, &mirror, &ID, 1, NULL) == 1) break;
        tick_login();
        point();
    }
    needs(n < 4, "she is back");
    A = cn;
    ch[A].duration = 1000;
    {
        const int *list;

        for (n = exchange_players(&list) - 1; n >= 0 && list[n] != A; n--);
        needs(n >= 0, "and has her turn to be saved");
    }
}
static void deliver_play(void) {
    struct stash *st;

    leaves(&A);
    tick_login();
    point();
    comes_back();
    stash_login(A);
    needs((st = stash_of(A)) != NULL, "her depot is here");
    needs(st->gold == 5777 && st->tab[0] && stash_used(st->tab[0]) == 2 && (st->grave_tabs == 1 || fault == LOST_AFTER), "with what the grave keeper had, in the first tab");
    step();
    leaves(&A);
    step();
}

static int body, ct, n_slot;
static void death_play(void) {
    int n, cA = A;

    ch[A].gold = 0; // gold in a body goes to whoever takes it, below
    ch[A].citem = 0;
    it[in1].carried = 0;
    ch[A].item[35] = in1;
    it[in1].carried = A;
    die_char(A, B, 0);
    if (!ch[cA].flags || ch[cA].ID != 5000) A = 0;
    ct = it[in1].contained;
    needs(ct && (body = con[ct].in), "her things lie in a body");
    step();
    con[ct].killer = charID(B);
    ch[B].dir = DX_LEFT;
    ch[B].con_in = body;
    for (n = 0; con[ct].item[n] != in1; n++);
    needs(container(B, n, 1, 0) && ch[B].citem == in1, "Bert takes it");
    step();
    store_citem(B);
    ch[B].citem = 0;
    step();
}
static void death_start(void) {
    two_players();
    ch[A].gold = 0;
}
static void loot_play(void) {
    death_play();
    leaves(&B);
    step();
    remove_item(body);
    destroy_item_container(body);
    free_item(body);
    step();
}
static void decay_start(void) {
    int in;

    two_players();
    ch[A].gold = 0;
    store_citem(A);
    in = give(A);
    ch[A].citem = 0;
    ch[A].item[60] = in;
}
static void decay_play(void) {
    die_char(A, 0, 0);
    A = 0;
    body = con[it[in1].contained].in;
    step();
    remove_item(body);
    destroy_item_container(body);
    free_item(body);
    step();
}

// ----- the market -----

static unsigned char sent[40];
static int sent_len;
static void put4(unsigned int v) {
    memcpy(sent + sent_len, &v, 4);
    sent_len += 4;
}

// the database and the game take turns until all is done
static void settle(void) {
    int n;

    for (n = 0; n < 5; n++) {
        step();
        tick_login();
        point();
        market_tick();
    }
    ticker += TICKS;
}

static void begin(int what) {
    sent[0] = what;
    sent_len = 1;
}

static int units(int cn) {
    int n, in, sum = 0;

    for (n = 30; n < INVENTORYSIZE; n++)
        if ((in = ch[cn].item[n]) && it[in].driver == IDR_ENHANCE) sum += market_units(it + in);
    return sum;
}

static int place_of(int cn, int in) {
    int n;

    for (n = 30; n < INVENTORYSIZE; n++)
        if (ch[cn].item[n] == in) return n;
    printf("FAIL he doesn't have it\n");
    stop();
    return 0;
}

static void offers(int cn, int in, int amount, int price) {
    begin(MARKET_CL_OFFER);
    sent[sent_len++] = place_of(cn, in);
    put4(it[in].serial), put4(amount), put4(price);
    market_receive(cn, sent, sent_len);
}
static void buys(int cn, int piece, const struct item *what, int amount, int total) {
    begin(MARKET_CL_BUY);
    put4(piece);
    market_key(sent + sent_len, what);
    sent_len += MARKET_KEY;
    put4(amount), put4(total);
    market_receive(cn, sent, sent_len);
}
static void wants(int cn, int what, int ID) {
    begin(what);
    put4(ID);
    market_receive(cn, sent, sent_len);
}

static int silver(int cn, int n) {
    int in = create_item("silver");
    struct item unit;

    market_unit(&unit, it + in);
    destroy_item(in);
    in = alloc_item();
    market_stack(it + in, &unit, n);
    it[in].flags |= IF_USED;
    it[in].serial = serin++;
    if (!give_char_item(cn, in)) stop();
    if (ch[cn].citem) store_citem(cn);
    return in;
}

static int metal;
static struct item metal_unit;
static void market_start(void) {
    int cn[3], n;
    static const unsigned char hello[2] = {MARKET_CL_HELLO, 1};

    three_players();
    npc = npc_at(31, 31, CDR_MARKET);
    metal = silver(B, 300);
    market_unit(&metal_unit, it + metal);
    cn[0] = A, cn[1] = B, cn[2] = C;
    for (n = 0; n < 3; n++) {
        if (ch[cn[n]].citem) store_citem(cn[n]);
        exchange_enter(cn[n]); // as a login does
        market_receive(cn[n], hello, sizeof(hello));
        market_open(cn[n], npc);
    }
}

static void market_offer_play(void) {
    offers(B, metal, 100, 50);
    needs(units(B) == 200, "a hundred are on offer");
    settle();
    offers(B, in2, 1, 5000);
    settle();
    needs(work.offer[0].amount == 100 && work.offer[1].amount == 1, "both offers are there");
    leaves(&B);
    step();
}

// Bert has two offers, Anna buys from both. Then he takes his gold
static void market_buy_play(void) {
    int gold = ch[A].gold, his = ch[B].gold;

    offers(B, metal, 100, 60);
    settle();
    offers(B, metal, 100, 50);
    settle();
    buys(A, 0, &metal_unit, 150, 8000); // and she would have paid more
    settle();
    needs(units(A) == 150 && ch[A].gold == gold - 8000, "she has them");
    buys(A, 0, &metal_unit, 20, 1199);
    settle();
    needs(units(A) == 150 && ch[A].gold == gold - 8000, "not at that price");
    buys(B, 0, &metal_unit, 20, 2000);
    settle();
    needs(units(B) == 100, "nobody buys his own");
    wants(B, MARKET_CL_TAKE, 0);
    settle();
    needs(ch[B].gold == his + 8000 - 400, "he has his gold");
    leaves(&A);
    step();
    leaves(&B);
    step();
}

// The last of something, and two who want it in the same moment
static void market_last_play(void) {
    int a = ch[A].gold, c = ch[C].gold, buyers;

    offers(B, in2, 1, 5000);
    settle();
    buys(A, 1, &metal_unit, 1, 5000);
    buys(C, 1, &metal_unit, 1, 5000);
    settle();
    settle();
    buyers = (ch[A].gold == a - 5000) + (ch[C].gold == c - 5000);
    needs(buyers == 1 && ch[A].gold + ch[C].gold == a + c - 5000, "one of them paid");
    leaves(&C);
    step();
    leaves(&A);
    step();
}

static void market_back_play(void) {
    offers(B, metal, 300, 50);
    settle();
    wants(B, MARKET_CL_BACK, 1);
    settle();
    needs(!work.offer[0].ID && work.pickup[0].amount == 300 && !units(B), "it waits for him");
    needs(said == MARKET_DONE_BACK, "and he is told so");
    wants(B, MARKET_CL_TAKE, 1);
    settle();
    needs(units(B) == 300 && !work.pickup[0].ID, "and he has it again");
    needs(said == MARKET_DONE_TAKEN, "and is told that, too");
    leaves(&B);
    step();
}

static void market_full_play(void) { // no place for another offer: he gets it back
    int n;

    for (n = 0; n < MARKET_PLACES; n++) {
        work.offer[n].ID = ++work.next_offer;
        work.offer[n].sID = ch[B].sID;
        work.offer[n].price = 1;
    }
    to_disk();
    offers(B, metal, 100, 50);
    settle();
    needs(units(B) == 300 && !work.pickup[0].ID, "he has all of it");
}

static void stolen(int *area) { // somebody else has the row by now
    *area = areaID + 7;
    to_disk();
}
static void settled(void) {
    int *who[] = {&A, &B, &C}, n;

    for (n = 0; n < 4; n++) skipped += 60, tick_login(), stash_tick();
    for (n = 0; n < 3; n++)
        if (*who[n] && !ch[*who[n]].flags) *who[n] = 0;
}

// The save with the purchase is refused, as her row isn't ours. The next one pays for it.
static void market_refused_play(void) {
    offers(B, metal, 100, 50);
    settle();
    stolen(&work.chars[0].area);
    buys(A, 0, &metal_unit, 40, 2000);
    settle();
    settled();
    settle();
    needs(!A && work.offer[0].amount == 100 && !work.pickup[0].ID, "she goes back, and never paid");
    step();
}

// Her saves wait for the database. What she paid is settled when they are through, with what is on offer then
static void market_late_play(void) {
    int gold = ch[A].gold;

    offers(B, metal, 100, 50);
    settle();
    full = 5000;
    buys(A, 0, &metal_unit, 40, 2000);
    settle();
    needs(!units(A) && ch[A].gold == gold - 2000 && work.offer[0].amount == 100, "she paid, and it waits");
    full = 0;
    settled();
    settle();
    needs(units(A) == 40 && ch[A].gold == gold - 2000 && work.offer[0].amount == 60, "now she has it");

    full = 5000;
    buys(A, 0, &metal_unit, 30, 1500);
    settle();
    needs(ch[A].gold == gold - 3500, "she paid again");
    wants(B, MARKET_CL_BACK, work.offer[0].ID);
    settle();
    full = 0;
    settled();
    settle();
    needs(units(A) == 40 && ch[A].gold == gold - 2000, "but he took the rest back meanwhile, and she has her gold again");
    leaves(&A);
    step();
}

// What was on its way to her is there again when she comes back as she was
static void market_again_play(void) {
    int gold = ch[A].gold;

    offers(B, metal, 100, 50);
    settle();
    buys(A, 0, &metal_unit, 40, 2000);
    tick_login(); // it would work
    market_tick(); // she pays
    tick_login(); // and is saved without the gold
    stolen(&work.chars[0].area); // the next one will be refused
    market_tick();
    needs(units(A) == 40, "she has it in the game");
    step();
    settled();
    needs(!A, "she is sent out");
    step();
    tick_login();
    needs(work.pickup[1].amount == 40 || work.pickup[0].amount == 40, "but not in the database");
    work.chars[0].area = work.chars[0].mirror = 0;
    work.depot[0].area = work.depot[0].mirror = work.depot[0].cID = -1;
    to_disk();
    comes_back();
    needs(!units(A) && ch[A].gold == gold - 2000, "she paid");
    needs(!work.pickup[0].claim && !work.pickup[1].claim, "and it waits for her");
    step();
    leaves(&A);
    step();
}

// Gold of one offer in two rows: some of it was on its way to her while more was sold. From then on every sale
// may go to one of them only. how: why the first row comes back
enum { SHE_LEFT,
       PURSE_FULL,
       SHE_IS_DEAD };
static int hers;
static void two_rows_start(void) {
    market_start();
    hers = silver(A, 300);
}
static void purse_start(void) {
    two_rows_start();
    ch[A].gold = MARKET_MAX_PURSE - 1000; // so only a part of it fits
}
static void two_rows(int how) {
    int sum, n;

    offers(A, hers, 200, 100);
    settle();
    buys(B, 0, &metal_unit, 40, 4000);
    settle();
    needs(work.pickup[0].gold == 3800, "her gold waits");
    buys(B, 0, &metal_unit, 10, 1000); // he may pay, and she picks up
    tick_login();
    wants(A, MARKET_CL_TAKE, 0);
    market_tick();
    tick_login(); // first hers, then his
    needs(work.pickup[0].claim && work.pickup[1].gold == 950, "and more, while that was on its way to her");

    if (how == SHE_LEFT) {
        leaves(&A);
        market_tick();
        step();
        tick_login();
        comes_back();
        step();
        market_open(A, npc);
    } else {
        if (how == SHE_IS_DEAD) ch[A].flags |= CF_DEAD;
        market_tick();
        ch[A].flags &= ~CF_DEAD;
        step();
    }
    settle();
    for (n = sum = 0; n < OFFERS; n++)
        if (work.pickup[n].ID && work.pickup[n].source == 1) sum += work.pickup[n].gold;
    needs(sum == (how == PURSE_FULL ? 3750 : 4750), "two rows wait");
    buys(B, 0, &metal_unit, 50, 5000);
    settle();
    for (n = 0; n < OFFERS; n++)
        if (work.pickup[n].ID && work.pickup[n].source == 1) sum -= work.pickup[n].gold;
    needs(sum == -4750, "the third sale is paid once");
    leaves(&A);
    step();
}
static void market_left_play(void) { two_rows(SHE_LEFT); }
static void market_purse_play(void) { two_rows(PURSE_FULL); }
static void market_dead_play(void) { two_rows(SHE_IS_DEAD); }
static void shop_start(void) {
    three_players();
    npc = npc_at(30, 31, 0);
    create_store(npc, 0);
    memset(store[ch[npc].store], 0, sizeof(struct store));
}
// ----- a save is refused, and who is involved goes back to the last one -----

// Out of her depot, and given to somebody of another account
static void refused_gift_play(void) {
    needs(stash_of(A) != NULL, "her depot is here");
    stash_container(A, 0, 1, 1);
    save_char(A, 0); // it lies there in the database as well
    tick_login();
    step();
    needs(stash_of(A) != NULL, "her depot is still here");
    stash_container(A, 0, 1, 0);
    acts(A, AC_GIVE, B, DX_RIGHT);
    needs(it[in1].flags && ch[B].citem, "Bert has it");
    stolen(&work.depot[0].area);
    save_char(A, 0);
    settled();
    needs(!A && !B, "both are sent out");
    step();
}
// She takes it out, another area wants the depot, she leaves: two saves
static void refused_leaving_play(void) {
    needs(stash_of(A) != NULL, "her depot is here");
    stash_container(A, 0, 1, 1);
    save_char(A, 0); // it lies there in the database as well
    tick_login();
    step();
    needs(stash_of(A) != NULL, "her depot is still here");
    stash_container(A, 0, 1, 0);
    stolen(&work.depot[0].area);
    wanted_elsewhere(A);
    stash_tick(); // the save with both of them waits for the database now, and hers is the next
    leaves(&A);
    step();
    settled();
    needs(!work.chars[0].area, "she can come back");
}
// Picked up after her save without it, and before the database refused that
static void refused_ground_play(void) {
    acts(A, AC_DROP, in1, DX_DOWN);
    needs(it[in1].x, "it lies there");
    save_char(A, 0);
    remove_char(A);
    remove_char(B);
    drop_char(B, 30, 30, 0);
    acts(B, AC_TAKE, in1, DX_DOWN);
    needs(it[in1].carried == B, "Bert picked it up");
    stolen(&work.chars[0].area);
    save_char(B, 0);
    settled();
    needs(!A && !B, "both are sent out");
}
static void refused_lying_play(void) {
    acts(A, AC_DROP, in1, DX_DOWN);
    stolen(&work.chars[0].area);
    save_char(A, 0);
    settled();
    needs(!A && !it[in1].flags, "it lies there no more");
}
static void refused_sale_start(void) {
    shop_start();
    ch[A].citem = 0;
    ch[A].item[40] = in1;
    store_citem(C);
}
static void refused_sale_play(void) {
    int n, s = ch[npc].store;

    ch[A].citem = in1;
    ch[A].item[40] = 0;
    buy(npc, A);
    save_char(A, 0);
    stolen(&work.chars[0].area);
    settled();
    for (n = 0; n < STORESIZE && !store[s]->ware[n].cnt; n++);
    needs(!A && n == STORESIZE, "the merchant hasn't got it");
}
static void refused_clan_play(void) {
    clan_money_change(CLAN, 300, A);
    ch[A].gold -= 30000;
    add_jewel(CLAN, A, 5);
    save_char(A, 0);
    clan_money_change(CLAN, -100, A);
    ch[A].gold += 10000;
    stolen(&work.chars[0].area);
    settled();
    needs(!A && clan[CLAN].depot.money == 1000 && !clan[CLAN].treasure.jewels, "the clan has what it had");
    clan_money_change(CLAN, 200, B);
    ch[B].gold -= 20000;
    db_update_clan(CLAN);
    settled();
    needs(B != 0, "and goes on");
}
static void refused_club_play(void) {
    hears(npc, A, "deposit:300");
    hears(npc, A, "withdraw:100");
    stolen(&work.chars[0].area);
    settled();
    needs(!A && club[CLUB].money == 100000, "the club has what it had");
    step();
}
static void refused_body_play(void) {
    int cA = A;

    ch[A].citem = 0;
    ch[A].item[35] = in1;
    die_char(A, B, 0);
    if (!ch[cA].flags || ch[cA].ID != 5000) A = 0;
    ct = it[in1].contained;
    needs(ct && (body = con[ct].in), "her things lie in a body");
    step();
    if (!con[ct].in) return; // an earlier save was refused
    stolen(&work.chars[1].area);
    con[ct].killer = charID(B);
    ch[B].dir = DX_LEFT;
    ch[B].con_in = body;
    for (n_slot = 0; con[ct].item[n_slot] != in1; n_slot++);
    needs(container(B, n_slot, 1, 0) && ch[B].citem == in1, "Bert takes it");
    save_char(B, 0);
    settled();
    needs(!B && !it[body].flags, "he and the body are gone");
}
// A monster's body, or a chest: not saved, so what she put in there has to go
static void refused_box_play(void) {
    int box = create_item("plain_gold_ring");

    create_item_container(box);
    it[box].flags |= IF_USE;
    set_item_map(box, 30, 31);
    con[it[box].content].item[3] = in1;
    it[in1].contained = it[box].content;
    it[in1].carried = ch[A].citem = 0;
    exchange_left(A, in1);
    stolen(&work.chars[0].area);
    save_char(A, 0);
    settled();
    needs(!A && !con[it[box].content].item[3] && !it[in1].flags, "the box is empty");
    save_char(B, 0);
}
static void hand_start(void) {
    two_players();
    ch[A].citem = 0;
    ch[A].item[40] = in1;
    npc = npc_at(30, 31, 0);
}
static void refused_hand_play(void) {
    ch[A].item[40] = 0;
    ch[npc].citem = in1;
    it[in1].carried = npc;
    exchange_left(A, in1);
    stolen(&work.chars[0].area);
    save_char(A, 0);
    settled();
    needs(!A && !ch[npc].citem && !it[in1].flags, "his hand is empty");
}

// ----- the database can't write -----

static int in_game(int ID) {
    int cn;

    for (cn = getfirst_char(); cn && ch[cn].ID != ID; cn = getnext_char(cn));
    return cn != 0;
}
// Everybody plays on, and all of it is written later
static void full_play(void) {
    acts(A, AC_GIVE, B, DX_RIGHT);
    full = 1;
    step();
    save_char(A, 0);
    settled();
    save_char(B, 0);
    save_char(C, 0);
    settled();
    leaves(&C);
    settled();
    needs(in_game(5000) && in_game(5001) && work.chars[2].area, "they stay, and he can't come back before he is saved");
    ch[A].gold -= 500;
    ch[B].gold += 500;
    exchange(A, B);
    save_char(B, 0);
    full = 0;
    settled();
    needs(in_game(5000) && in_game(5001) && !work.chars[2].area, "all of it is written");
    needs(((struct character *)work.chars[1].chr.data)->gold == 100500, "the last one too");
    step();
}
// Only Bert's can't be written: nobody else notices, except who got something from him
static void full_one_play(void) {
    full = 5001;
    save_char(B, 0);
    ch[A].gold -= 300;
    ch[C].gold += 300;
    exchange(A, C);
    save_char(A, 0);
    settled();
    needs(((struct character *)work.chars[2].chr.data)->gold == 100300, "the others are saved");
    needs(!ch[B].flags || in_game(5001), "he plays on");
    leaves(&B);
    settled();
    needs(work.chars[1].area, "he is not saved yet");
    full = 0;
    settled();
    needs(!work.chars[1].area, "now he is");
    step();
}
// His older save waits while one of them both is refused: his row isn't free before it is through
static void full_refused_play(void) {
    full = 5001;
    save_char(B, 0);
    settled();
    acts(A, AC_GIVE, B, DX_RIGHT);
    stolen(&work.chars[0].area);
    save_char(A, 0);
    settled();
    needs(work.chars[1].area, "not free yet");
    full = 0;
    settled();
    needs(!A && !B && !work.chars[1].area, "both are sent out");
    step();
}
static int in_graves(int ID) {
    int n, cnt = 0;

    for (n = 0; n < GRAVES; n++) cnt += work.grave[n].ID && work.grave[n].cID == ID && !work.grave[n].area;
    return cnt;
}
// Her body is gone and its save waits; his lies in the same container then
static void decays(int ct) {
    int in = con[ct].in;

    remove_item(in);
    destroy_item_container(in);
    free_item(in);
}
static void late_body_start(void) {
    two_players();
    ch[A].gold = ch[B].gold = 0;
    store_citem(A);
}
static void late_body_play(void) {
    int ct1, ct2;

    die_char(A, 0, 0);
    A = 0;
    ct1 = it[in1].contained;
    full = 5000;
    step();
    settled();
    full = NOBODYS;
    decays(ct1);
    settled();
    die_char(B, 0, 0);
    B = 0;
    ct2 = it[in2].contained;
    needs(ct1 == ct2, "the same number");
    settled();
    full = 0;
    settled();
    needs(!in_graves(5001), "his lies in his body");
    decays(ct2);
    settled();
    needs(in_graves(5000) && in_graves(5001), "the grave keeper has both");
}
// The same after a refusal: what has to be done instead of it waits
static void late_release_start(void) {
    three_players();
    ch[A].gold = ch[C].gold = 0;
    store_citem(A);
    in3 = give(C);
    store_citem(C);
}
static void late_release_play(void) {
    int cA = A, ct2;

    die_char(A, B, 0);
    if (!ch[cA].flags || ch[cA].ID != 5000) A = 0;
    ct = it[in1].contained;
    needs(ct && (body = con[ct].in), "her things lie in a body");
    step();
    settled();
    stolen(&work.chars[1].area);
    con[ct].killer = charID(B);
    ch[B].dir = DX_LEFT;
    ch[B].con_in = body;
    for (n_slot = 0; con[ct].item[n_slot] != in1; n_slot++);
    needs(container(B, n_slot, 1, 0) && ch[B].citem == in1, "Bert takes it");
    full = NOBODYS;
    save_char(B, 0);
    settled();
    needs(!B && !it[body].flags, "he and the body are gone");
    die_char(C, 0, 0);
    C = 0;
    ct2 = it[in3].contained;
    needs(ct == ct2, "the same number");
    settled();
    full = 0;
    settled();
    needs(in_graves(5000) && !in_graves(5002), "hers is with the grave keeper, his lies in his body");
    decays(ct2);
    settled();
    needs(in_graves(5002) > 0, "now his is there too");
}
// Anna's deposit waits. Bert is sent out, so the club is corrected: that mustn't be written before hers
static void late_club_play(void) {
    full = 5000;
    hears(npc, A, "deposit:300");
    save_char(A, 0);
    settled();
    stolen(&work.chars[1].area);
    save_char(B, 0);
    ch[B].gold -= 20000;
    club[CLUB].money += 20000;
    exchange_club(B, CLUB, 20000);
    settled();
    needs(!B && club[CLUB].money == 130000, "only his is taken back");
    needs(work.club == 100000, "hers isn't written, so the club has nothing either");
    full = 0;
    settled();
    needs(work.club == 130000 && ((struct character *)work.chars[0].chr.data)->gold == 70000, "now both are");
    step();
}
// The same with so many more after hers that nobody can count them on his fingers: all of them are taken back
static void late_many_start(void) {
    club_start();
    C = player_at(32, 30, "Carl");
}
static void late_many_play(void) {
    int n;

    full = 5000;
    hears(npc, A, "deposit:300");
    save_char(A, 0);
    settled();
    for (n = 0; n < 700; n++) {
        ch[C].gold -= 100;
        club[CLUB].money += 100;
        exchange_club(C, CLUB, 100);
    }
    save_char(C, 0);
    settled();
    needs(club[CLUB].money == 200000, "a lot of gold came in");
    for (n = 1; n < 9; n++) late_command(npc, n), tick_login();
    settled();
    needs(!A && !C && club[CLUB].money == 100000, "all of it is taken back");
    full = 0;
    settled();
    needs(work.club == 100000, "the database never had any of it");
    step();
}
// Her stash is thrown away after a refusal, and it isn't let go yet: another one of the account must wait for it
static void late_stash_play(void) {
    needs(stash_of(A) != NULL, "her depot is here");
    stash_container(A, 0, 1, 1);
    stolen(&work.chars[0].area);
    full = RELEASES;
    save_char(A, 0);
    settled();
    needs(!A && B, "she is sent out, he isn't");
    stash_get(B);
    settled();
    needs(!stash_get(B), "he can't have it yet");
    full = 0;
    ticker += TICKS * 60;
    settled();
    needs(stash_of(B) != NULL && stash_gold(B, stash_of(B), 700), "now he can");
    save_char(B, 0);
    settled();
    needs(B && ch[B].gold == 99300 && work.depot[0].gold == 5700, "and is saved with it");
}
// The database thread hangs: the game sees it, by the age of the oldest save
static void no_answer_play(void) {
    int n;

    needs(!late_alarm(), "all is well");
    save_char(A, 0);
    skipped += 100;
    needs(!late_alarm(), "not yet");
    skipped += 100;
    needs(late_alarm(), "staff is told");
    needs(!late_alarm(), "once");
    for (n = 0; n < 3; n++) late_command(B, 0);
    skipped += 200;
    needs(late_alarm(), "and again after a while");
    tick_login();
    skipped += 200;
    needs(!late_alarm(), "it is over");
    area_alive(0); // no save at all: as long as this isn't through, nobody is saved
    skipped += 200;
    needs(late_alarm(), "the same when it hangs in something else");
    settled();
    full = 5000;
    save_char(A, 0);
    settled();
    needs(late_alarm(), "the same when it is tried again and again");
    full = 0;
    settled();
    step();
}
// Staff gives up Bert's, which never gets through: that is like a refusal
static void give_up_play(void) {
    full = 5001;
    acts(A, AC_GIVE, B, DX_RIGHT);
    save_char(C, 0);
    exchange_save(B, 0);
    settled();
    exchange(B, A);
    save_char(B, 0);
    settled();
    needs(in_game(5000) && in_game(5001), "both wait");
    late_command(C, 0);
    late_command(C, 77);
    settled();
    needs(in_game(5000) && in_game(5001), "looking changes nothing");
    late_command(C, 2);
    settled();
    needs(in_game(5001), "the second one waits behind the first");
    late_command(C, 1);
    settled();
    needs(!A && !B && C, "they go back, and nobody else");
    full = 0;
    settled();
    needs(!work.chars[0].area && !work.chars[1].area, "and can log in");
    step();
}
// The market's steps wait with the save they are in, and are given up with it
static void gives_up_all(void) {
    int n;

    for (n = 1; n < 30; n++) late_command(npc, n), tick_login();
    settled();
    settle();
}
static void market_up_offer_play(void) {
    full = 5001;
    offers(B, metal, 100, 50);
    settle();
    needs(!work.offer[0].ID && units(B) == 200, "it waits");
    gives_up_all();
    full = 0;
    settled();
    settle();
    needs(!B && !work.offer[0].ID && !work.pickup[0].ID && !work.chars[1].area, "he has them all again, and nothing is on offer");
}
static void market_up_buy_play(void) {
    offers(B, metal, 100, 50);
    settle();
    full = 5000;
    buys(A, 0, &metal_unit, 40, 2000);
    settle();
    needs(ch[A].gold == 98000 && work.offer[0].amount == 100, "she paid, and it waits");
    gives_up_all();
    full = 0;
    settled();
    settle();
    needs(!A && work.offer[0].amount == 100 && !work.pickup[0].ID && !work.chars[0].area, "she never paid");
}
// She takes her gold, which waits, and more is sold meanwhile. Given up, or through at last
static void market_up_start(void) {
    market_start();
    metal = silver(A, 100);
}
static void takes_late(void) {
    int n;

    offers(A, metal, 100, 50);
    settle();
    buys(B, 0, &metal_unit, 40, 2000);
    settle();
    needs(units(B) == 340, "he has forty");
    full = 5000;
    wants(A, MARKET_CL_TAKE, 0);
    settle();
    needs(ch[A].gold == 101900, "she has her gold");
    buys(C, 0, &metal_unit, 30, 1500);
    for (n = 0; n < 5 && work.offer[0].amount != 30; n++) settle(); // the clock decides when hers is tried again in between
    needs(work.offer[0].amount == 30, "and he thirty");
    settle();
    wants(A, MARKET_CL_TAKE, 0);
    settle();
    needs(ch[A].gold == 103325, "and the rest");
}
static void market_up_take_play(void) {
    static const unsigned char hello[2] = {MARKET_CL_HELLO, 1};

    takes_late();
    gives_up_all();
    full = 0;
    settled();
    settle();
    needs(!A && !work.chars[0].area && ((struct character *)work.chars[0].chr.data)->gold == 100000, "she goes back");
    comes_back();
    ch[A].x = 30, ch[A].y = 30;
    exchange_enter(A);
    market_receive(A, hello, sizeof(hello)); // as her client does
    market_open(A, npc);
    settle();
    wants(A, MARKET_CL_TAKE, 0);
    settle();
    needs(ch[A].gold == 103325, "and can take all of it again");
    leaves(&A);
    step();
}
static void market_late_take_play(void) {
    takes_late();
    leaves(&A);
    settle();
    needs(work.chars[0].area, "she can't come back yet");
    full = 0;
    settled();
    settle();
    needs(!work.chars[0].area && !work.pickup[0].gold && !work.pickup[1].gold && ((struct character *)work.chars[0].chr.data)->gold == 103325, "all of it is written, once");
}
// It leaves with a save that waits, and comes back only after it
static void full_depot_play(void) {
    needs(stash_of(A) != NULL, "her depot is here");
    stash_container(A, 0, 1, 1);
    full = 1;
    wanted_elsewhere(A);
    settled();
    needs(!stash_get(A), "it is gone");
    settled();
    needs(!stash_get(A), "and doesn't come back yet");
    full = 0;
    ticker += TICKS * 60;
    settled();
    needs(stash_of(A) && stash_of(A)->tab[0] && stash_of(A)->tab[0]->itm[0].flags, "with what she put in");
    step();
}

// A server that shuts down while a stash is on its way to it
static void shutdown_coming_play(void) {
    if (!stash_get(A)) needs(stash_coming(A), "it is on its way");
    shutdown_save();
    A = B = 0;
    tick_login();
    if (work.depot[0].area != -1) needs(0, "nobody has it afterwards");
}

// The trade window (src/trade.c): a ring and gold for another one, both clients connected.
static void clicks(int cn, const char *format, ...) { // b, h or i for each number
    unsigned char buf[16];
    int len = 0, n, size;
    va_list args;
    unsigned int val;

    va_start(args, format);
    for (; *format; format++) {
        val = va_arg(args, unsigned int);
        size = *format == 'b' ? 1 : *format == 'h' ? 2
                                                   : 4;
        for (n = 0; n < size; n++) buf[len++] = val >> 8 * n;
    }
    va_end(args);
    trade_receive(ch[cn].player, buf, len);
}
static void window_clients(void) {
    int n, cn;

    if (ch[A].citem) store_citem(A);
    for (n = 0; n < 2; n++) {
        cn = n ? B : A;
        player[n + 1] = xcalloc(sizeof(struct player), IM_BASE);
        player[n + 1]->cn = cn;
        player[n + 1]->state = ST_NORMAL;
        player[n + 1]->client_version = 4;
        ch[cn].player = n + 1;
        clicks(cn, "bb", 0, 1);
    }
}
static void window_start(void) {
    two_players();
    window_clients();
}
static int slot_of(int cn, int in) {
    int n;

    for (n = 30; n < INVENTORYSIZE - 1 && ch[cn].item[n] != in; n++);
    return n;
}
static void window_offers(void) {
    clicks(A, "bh", 1, B);
    clicks(B, "bib", 2, ch[A].ID, 1);
    needs(trade_open(A) && trade_open(B), "the window is open");
    clicks(A, "bibb", 3, 1, slot_of(A, in1), 1);
    clicks(A, "bii", 4, 1, 30000);
    clicks(B, "bibb", 3, 1, slot_of(B, in2), 1);
    needs(trade_locked(A, in1) && trade_locked(B, in2), "both offer something");
    step();
    ticker += TICKS * 3;
    trade_tick();
    clicks(A, "bii", 5, 1, 4);
    clicks(B, "bii", 5, 1, 4);
    step();
    ticker += TICKS * 3;
    trade_tick();
    clicks(B, "bii", 7, 1, 5);
    step();
    needs(trade_open(A) && it[in1].carried == A && ch[A].gold == 100000, "one confirmed, nothing has moved");
}
static void window_play(void) {
    window_offers();
    clicks(A, "bii", 7, 1, 5);
    needs(!trade_open(A) && it[in1].carried == B && it[in2].carried == A && ch[A].gold == 70000 && ch[B].gold == 130000, "done");
    step();
    leaves(&A);
    step();
    leaves(&B);
    step();
}
static void window_gone_play(void) {
    window_offers();
    leaves(&B);
    trade_tick();
    clicks(A, "bii", 7, 1, 5);
    needs(!trade_open(A) && !trade_locked(A, in1) && it[in1].carried == A, "she still has everything");
    step();
    leaves(&A);
    step();
}

// What lies in the trade window isn't sold, filled up or paid with at the market
static int pile;
static void market_trade_start(void) {
    market_start();
    window_clients();
    pile = silver(B, 50);
}
static void market_trade_play(void) {
    int gold;

    clicks(A, "bh", 1, B);
    clicks(B, "bib", 2, ch[A].ID, 1);
    needs(trade_open(A) && trade_open(B), "the window is open");
    clicks(B, "bibb", 3, 1, slot_of(B, metal), 1);
    clicks(A, "bii", 4, 1, 30000);
    needs(trade_locked(B, metal) && trade_gold_offered(A) == 30000, "both offer something");

    offers(B, metal, 10, 1500);
    settle();
    needs(units(B) == 350 && !work.offer[0].amount, "not what he offers her");
    offers(B, pile, 51, 1500);
    settle();
    needs(units(B) == 350 && !work.offer[0].amount, "nor together with the rest");
    offers(B, pile, 50, 1500);
    settle();
    needs(units(B) == 300 && work.offer[0].amount == 50, "only the rest");

    gold = ch[A].gold;
    buys(A, 0, &metal_unit, 50, 75000);
    settle();
    needs(!units(A) && ch[A].gold == gold, "she can't spend what she offers him");
    buys(A, 0, &metal_unit, 40, 60000);
    settle();
    needs(units(A) == 40 && ch[A].gold == gold - 60000, "but the rest");

    wants(B, MARKET_CL_BACK, work.offer[0].ID);
    settle();
    wants(B, MARKET_CL_TAKE, 0);
    settle();
    needs(units(B) == 310 && market_units(it + metal) == 300 && trade_locked(B, metal), "what comes back doesn't go into the pile on offer");
    leaves(&A);
    step();
    leaves(&B);
    step();
}

// What is on offer can't go into the depot until it is taken back
static void window_depot_start(void) {
    window_start();
    depot_here();
}
static void window_depot_play(void) {
    struct stash *st;

    asks(A, STASH_CL_KNOWS, 0, 0, 0);
    needs(stash_of(A) != NULL, "her depot is here");
    clicks(A, "bh", 1, B);
    clicks(B, "bib", 2, ch[A].ID, 1);
    clicks(A, "bibb", 3, 1, slot_of(A, in1), 1);
    needs(trade_locked(A, in1), "she offers something");
    asks(A, STASH_CL_PUT, slot_of(A, in1), 0, 7);
    needs(trade_locked(A, in1) && it[in1].carried == A && (st = stash_of(A)) && !stash_used(stash_tab(st, 0)), "and it stays in her backpack");
    step();
    needs(stash_of(A) != NULL, "her depot is still here");
    clicks(A, "bibb", 3, 1, slot_of(A, in1), 0);
    asks(A, STASH_CL_PUT, slot_of(A, in1), 0, 7);
    needs((st = stash_of(A)) && st->tab[0]->itm[7].flags, "taken back, it goes into the depot");
    step();
    leaves(&A);
    trade_tick();
    step();
    leaves(&B);
    step();
}

static void shutdown_play(void) {
    acts(A, AC_GIVE, B, DX_RIGHT);
    step();
    shutdown_save();
    A = B = 0;
    step();
}

static void shop_play(void) {
    int n;

    buy(npc, A);
    step();
    for (n = 0; n < STORESIZE && !store[ch[npc].store]->ware[n].cnt; n++);
    needs(n < STORESIZE, "the merchant has it");
    needs(sell(npc, B, n), "Bert buys it");
    step();
    leaves(&B);
    step();
}

static void member(int cn) {
    ch[cn].clan = CLAN;
    strcpy(clan[CLAN].name, "Testers");
    ch[cn].clan_serial = clan[CLAN].status.serial = 7;
    map[ch[cn].x + ch[cn].y * MAXMAP].flags |= MF_RESTAREA;
    in2 = create_item("plain_gold_ring");
    snprintf(it[in2].description, sizeof(it[in2].description), "tag %d", next_tag++);
    if (ch[cn].citem) store_citem(cn);
    ch[cn].citem = in2;
    it[in2].carried = cn;
}
static void armory_start(void) {
    two_players();
    member(B);
}
static void armory_back_start(void) {
    two_players();
    member(A);
}
static int in_armory(void) {
    int n, cnt = 0;

    for (n = 0; n < KEPT; n++) cnt += work.kept[n].ID && work.kept[n].donor;
    return cnt;
}
static void to_armory(int cn) {
    armory_command(cn, "give");
    step();
    armory_tick();
    ticker += TICKS;
    armory_command(cn, "give confirm");
    needs(!ch[cn].citem, "the armory takes it");
    step();
    armory_tick();
}
static void armory_play(void) {
    in2 = ch[B].citem;
    ch[A].gold -= 500; // they shared something: both are in the save
    ch[B].gold += 500;
    exchange(A, B);
    step();
    to_armory(B);
    leaves(&A);
    step();
    leaves(&B);
    step();
    tick_login();
    needs(in_armory() == 1 && !in_graves(5001), "the clan has it");
}
static void armory_full_start(void) {
    int n;

    armory_start();
    for (n = 0; n < ARMORY_SIZE; n++) {
        work.kept[n].ID = ++work.next_kept;
        work.kept[n].clan = CLAN;
        work.kept[n].serial = 7;
    }
}
static void armory_full_play(void) {
    to_armory(B);
    leaves(&B);
    step();
    tick_login();
    needs(!in_armory() && in_graves(5001) == 1, "the grave keeper has it");
}
// Anna isn't ours, so the save of both is refused. The next one is his alone.
static void armory_refused_play(void) {
    work.chars[0].area = areaID + 7;
    to_disk();
    exchange(A, B);
    to_armory(B);
    step();
    save_char(B, 0);
    step();
    settled();
    needs(!B && !in_armory() && !in_graves(5001), "he is sent out, and nobody has it but her, in the save she can't change");
}
// Anna isn't ours, so nothing of hers is written. She comes back as she was, with the ring: the grave keeper must not bring another.
static void armory_back_play(void) {
    work.chars[0].area = areaID + 7;
    to_disk();
    to_armory(A);
    leaves(&A);
    step();
    tick_login();
    work.chars[0].area = work.chars[0].mirror = 0;
    to_disk();
    comes_back();
    step();
    leaves(&A);
    step();
    tick_login();
    needs(!in_armory() && !in_graves(5000), "she has it");
}

// She puts something down where everything is about to be cleared away (random dungeons).
static void cleared_play(void) {
    int ID = ch[A].ID, had = in_graves(ID);

    acts(A, AC_DROP, in1, DX_DOWN);
    needs(it[in1].x, "it lies there");
    step();
    remove_item(in1);
    exchange_grave(ID, &in1, 1);
    free_item(in1);
    step();
    if (!late) needs(in_graves(ID) == had + 1, "the grave keeper has it for her");
    leaves(&A);
    step();
}

static int bar(int units) {
    int in = create_item("silver");

    it[in].value *= units;
    *(unsigned int *)(it[in].drdata + 1) = units;
    return in;
}

static void carries(int cn, int in) {
    if (!in || !give_char_item(cn, in)) stop();
    if (ch[cn].citem) store_citem(cn);
}

static void online_as(int nr, int cn);

static void craft_start(void) {
    two_players();
    crafts_on = 1;
    carries(A, bar(400));
    carries(A, bar(300));
    carries(A, essence_create(25));
    craft_load(A, 0);
    tick_login();
}

// A lesson, two mastery choices (the second for essences) and three helmets
static void craft_play(void) {
    char reply[900];

    online_as(1, A);
    needs(craft_of(A) != NULL, "her account's record is here");
    needs(craft_teacher(A, P_SMITH, "Anna says: \"learn helmet\"", reply, sizeof(reply)) && craft_knows(craft_of(A), CRAFT_GEAR), "she learns to make helmets");
    step();
    craft_command(A, "mastery smith");
    needs(craft_of(A)->mastery == CRAFT_NONE, "she is asked first");
    craft_command(A, "mastery smith");
    needs(craft_of(A)->mastery == CRAFT_SMITH, "she is a smith");
    craft_command(A, "helmet 1 x2");
    needs(craft_has(A, MAT_SILVER) == 700 - 240, "two helmets are paid");
    step();
    craft_command(A, "mastery enhancer");
    craft_command(A, "mastery enhancer");
    needs(craft_of(A)->mastery == CRAFT_ENHANCER && essence_count(A) == 5, "she changed it once");
    step();
    craft_command(A, "mastery smith");
    craft_command(A, "mastery smith");
    needs(craft_of(A)->mastery == CRAFT_ENHANCER, "and not twice");
    craft_command(A, "helmet 1");
    step();
    player[1] = NULL;
    ch[A].player = 0;
    leaves(&A);
    step();
}

#define MAY_VANISH 1 // the first item: lies on the ground, or was sold
#define NO_GOLD 2 // gold is made and destroyed

static struct scenario {
    const char *name;
    void (*start)(void);
    void (*play)(void);
    int flags;
} scenario[] = {
    {"given to somebody", two_players, give_play, 0},
    {"given on to a third", three_players, chain_play, 0},
    {"dropped and picked up", two_players, ground_play, MAY_VANISH},
    {"clan bank", clan_start, clan_play, 0},
    {"club bank", club_start, club_play, 0},
    {"depot", two_players, depot_play, 0},
    {"depot goes elsewhere and back", two_players, release_play, 0},
    {"depot, two of the account", alts_start, alts_play, 0},
    {"depot from before the stash", old_start, old_play, 0},
    {"depot, old stones", stones_start, stones_play, 0},
    {"depot, save refused", two_players, stash_refused_play, 0},
    {"refused, what she gave away", two_players, refused_gift_play, 0},
    {"refused, and she left", two_players, refused_leaving_play, 0},
    {"refused, and picked up", two_players, refused_ground_play, MAY_VANISH},
    {"refused, and lies there", two_players, refused_lying_play, MAY_VANISH},
    {"refused, what she sold", refused_sale_start, refused_sale_play, MAY_VANISH | NO_GOLD},
    {"refused, clan bank", clan_start, refused_clan_play, 0},
    {"refused, club bank", club_start, refused_club_play, 0},
    {"refused, out of a body", death_start, refused_body_play, 0},
    {"refused, in a box", two_players, refused_box_play, 0},
    {"refused, in an NPC's hand", hand_start, refused_hand_play, 0},
    {"disk full", three_players, full_play, 0},
    {"one that can't be saved", three_players, full_one_play, 0},
    {"refused behind one that waits", three_players, full_refused_play, 0},
    {"disk full, depot wanted", two_players, full_depot_play, 0},
    {"waits after a refusal", late_release_start, late_release_play, 0},
    {"waits, and the next body", late_body_start, late_body_play, 0},
    {"waits, and the club", club_start, late_club_play, 0},
    {"waits, and is given up", three_players, give_up_play, 0},
    {"waits, and the club, 700 more", late_many_start, late_many_play, 0},
    {"waits, and the stash", alts_start, late_stash_play, 0},
    {"waits, no answer", two_players, no_answer_play, 0},
    {"market, an offer given up", market_start, market_up_offer_play, 0},
    {"market, a purchase given up", market_start, market_up_buy_play, 0},
    {"market, a pickup given up", market_up_start, market_up_take_play, 0},
    {"market, a pickup waits", market_up_start, market_late_take_play, 0},

    {"shutdown, depot on its way", two_players, shutdown_coming_play, 0},
    {"short depot of 3.5", short_start, short_play, 0},
    {"the grave keeper delivers", deliver_start, deliver_play, 0},
    {"death and looting", death_start, loot_play, 0},
    {"a body decays", decay_start, decay_play, 0},
    {"left where all is cleared", two_players, cleared_play, MAY_VANISH},
    {"market, offered", market_start, market_offer_play, 0},
    {"market, bought and paid out", market_start, market_buy_play, 0},
    {"market, the last one for two", market_start, market_last_play, 0},
    {"market, taken back", market_start, market_back_play, 0},
    {"market, no place for more", market_start, market_full_play, 0},
    {"market, save refused", market_start, market_refused_play, 0},
    {"market, her saves wait", market_start, market_late_play, 0},
    {"market, back from before", market_start, market_again_play, 0},
    {"market, sold while she left", two_rows_start, market_left_play, 0},
    {"market, a full purse", purse_start, market_purse_play, 0},
    {"market, sold to a dead one", two_rows_start, market_dead_play, 0},
    {"trade window", window_start, window_play, 0},
    {"trade window, one side left", window_start, window_gone_play, 0},
    {"market, while they trade", market_trade_start, market_trade_play, 0},
    {"trade window, and the depot", window_depot_start, window_depot_play, 0},
    {"shop", shop_start, shop_play, MAY_VANISH | NO_GOLD},
    {"given to the clan armory", armory_start, armory_play, 0},
    {"the clan armory is full", armory_full_start, armory_full_play, 0},
    {"clan armory, save refused", armory_start, armory_refused_play, 0},
    {"clan armory, back from before", armory_back_start, armory_back_play, 0},
    {"server shutdown", two_players, shutdown_play, 0},
    {"crafts", craft_start, craft_play, 0},
};

// Plays s in a process of its own. Returns its exit code: 0 it got to the end, 9 killed
static void stuck(int sig) {
    void *where[30];

    printf("FAIL it never ends, in\n");
    fflush(stdout);
    backtrace_symbols_fd(where, backtrace(where, 30), 1);
    _exit(4);
}

static int play(struct scenario *s, struct total *before) {
    int cn, status;

    fflush(stdout);
    if (!fork()) {
        signal(SIGALRM, stuck);
        alarm(30);
        next_tag = 0;
        A = B = C = npc = 0;
        s->start();
        memset(&shared->disk, 0, sizeof(shared->disk));
        for (cn = getfirst_char(); cn; cn = getnext_char(cn))
            if (ch[cn].flags & CF_PLAYER) save_char(cn, 0);
        shared->disk = work;
        tick_login();
        count(before, &shared->disk);

        armed = 1;
        s->play();
        tick_login();
        if (late || save_step)
            for (cn = getfirst_char(); cn; cn = getnext_char(cn))
                if (ch[cn].flags & CF_PLAYER) save_char(cn, 0);
        tick_login();
        shared->done = 1;
        _exit(0);
    }
    wait(&status);
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return 100 + WTERMSIG(status);
}

static int right(struct scenario *s, const struct total *was, char *why, int size) {
    struct total is;
    int n;

    count(&is, &shared->disk);
    for (n = 0; n < TAGS; n++) {
        if (is.item[n] == was->item[n]) continue;
        if (n == 0 && (s->flags & MAY_VANISH) && is.item[n] == 0) continue;
        snprintf(why, size, "item %d is there %d times", n, is.item[n]);
        return 0;
    }
    if (is.silver != was->silver) {
        snprintf(why, size, "%d units of silver became %d", was->silver, is.silver);
        return 0;
    }
    if (is.gold != was->gold && !(s->flags & NO_GOLD)) {
        snprintf(why, size, "%lld coins became %lld", was->gold, is.gold);
        return 0;
    }
    if (is.essences != was->essences) {
        snprintf(why, size, "%d essences became %d", was->essences, is.essences);
        return 0;
    }
    return 1;
}

static void all_faults(struct scenario *s) {
    static const char *const fault_name[] = {"killed", "connection lost", "connection lost after the commit", "deadlock", "deadlock with the rows"};
    static int *const who[] = {&A, &B};
    struct total *before = (struct total *)(shared + 1);
    int cnt = 0, bad = 0, ret, w, end;
    char why[100] = "";

    for (fault = KILL; fault <= DEADLOCK_ROWS; fault++)
        for (save_step = 0; save_step < (fault == KILL ? 6 : 1); save_step++) // somebody is saved as well, after this step
            for (w = 0; w < (save_step ? 2 : 1); w++)
                for (late = 0; late < 2; late++) // the database thread lags behind
                    for (fault_at = 1, end = 0; !end; fault_at++) {
                        save_who = who[w];
                        shared->done = shared->queries = shared->points = 0;
                        ret = play(s, before);
                        // the last one is the one nothing happened to
                        end = shared->done && (fault == KILL ? shared->points : shared->queries) < fault_at;
                        cnt++;
                        if (ret != 0 && ret != 9) snprintf(why, sizeof(why), "exit code %d", ret);
                        else if (right(s, before, why, sizeof(why))) continue;
                        if (!bad++) printf("FAIL %s: %s at %d (saved after step %d: %s%s): %s\n", s->name, fault_name[fault], fault_at, save_step, w ? "B" : "A", late ? ", late" : "", why);
                        if (ret != 0 && ret != 9) end = 1; // the exchange itself went wrong, that won't change
                    }
    checks++;
    if (bad) failures++;
    printf("exchange: %-28s %5d endings, %d wrong\n", s->name, cnt, bad);
}

// One of them isn't ours in the database: nothing of the exchange may be written.
static void refused(void) {
    struct total before, after;
    int status;

    fflush(stdout);
    if (!fork()) {
        next_tag = 0;
        two_players();
        save_char(A, 0);
        save_char(B, 0);
        tick_login();
        work.chars[1].area = areaID + 7;
        to_disk();
        count(&before, &shared->disk);
        acts(A, AC_GIVE, B, DX_RIGHT);
        leaves(&A);
        tick_login();
        count(&after, &shared->disk);
        if (memcmp(&before, &after, sizeof(before))) _exit(1);
        if (work.chars[0].area) _exit(2); // she must be able to come back

        settled();
        if (B) _exit(4); // he goes back as well
        _exit(0);
    }
    wait(&status);
    checks++;
    if (status) {
        failures++;
        printf("FAIL refused save: %d\n", WEXITSTATUS(status));
    }

    fflush(stdout);
    if (!fork()) {
        next_tag = 0;
        two_players();
        save_char(A, 0);
        save_char(B, 0);
        tick_login();
        count(&before, &shared->disk);

        // another area has the depot of who stays: nothing of it can be changed, and he goes back to his last save
        if (!stash_of(B) || !stash_gold(B, stash_of(B), 100)) _exit(3);
        work.depot[1].area = areaID + 7;
        to_disk();
        save_char(B, 0);
        tick_login();
        stash_tick();
        tick_login();
        count(&after, &shared->disk);
        if (before.gold != after.gold) _exit(5);
        if (work.chars[1].area || work.depot[1].area != areaID + 7) _exit(6);
        _exit(0);
    }
    wait(&status);
    checks++;
    if (!status) return;
    failures++;
    printf("FAIL refused save with a depot: %d\n", WEXITSTATUS(status));
}

// ----- capes from before there were earrings -----

static struct item old_cape(int strength) {
    int in = create_item("copper_earrings");
    struct item tmp = it[in];

    destroy_item(in);
    memset(tmp.description, 0, sizeof(tmp.description));
    strcpy(tmp.name, "Cape");
    strcpy(tmp.description, "Cape of Attack.");
    tmp.sprite = 50125;
    tmp.mod_index[1] = V_ATTACK, tmp.mod_value[1] = strength;
    return tmp;
}

static int is_pair(const struct item *in, int strength) {
    return !strcmp(in->name, "Earrings") && !strcmp(in->description, "Earrings of Attack.") && in->sprite == EARRINGS_SPRITE && in->mod_index[1] == V_ATTACK && in->mod_value[1] == strength && (in->flags & IF_WNEARRINGS);
}

// In the tables without a save version: the depot of the account, what the
// grave keeper has and the clan armory.
static void old_capes_play(void) {
    struct stash *st;
    int n, slot, pairs;

    next_tag = 0;
    two_players();
    if (!(st = stash_of(A))) _exit(4);
    {
        struct item first = old_cape(4), last = old_cape(5);

        stash_set(stash_tab(st, 0), 0, &first), stash_set(stash_tab(st, 1), STASH_SIZE - 1, &last);
    }
    stash_changed(st, 0, A), stash_changed(st, 1, A);
    leaves(&A);
    tick_login();
    for (n = 0; n < 2; n++) {
        work.grave[n].ID = ++work.next_grave;
        work.grave[n].cID = work.chars[0].ID;
        work.grave[n].item = old_cape(6 + n);
        work.grave[n].version = n ? 4 : 1;
    }
    to_disk();
    comes_back();
    stash_login(A);
    if (!(st = stash_of(A))) _exit(4);
    if (!is_pair(st->tab[0]->itm, 4) || !is_pair(st->tab[1]->itm + STASH_SIZE - 1, 5)) _exit(1);
    for (n = pairs = 0; n < STASH_SIZE; n++) pairs += is_pair(st->tab[0]->itm + n, 6) || is_pair(st->tab[0]->itm + n, 7);
    if (pairs != 2 || in_graves(ch[A].ID)) _exit(2);

    member(B);
    work.kept[0].ID = ++work.next_kept;
    work.kept[0].clan = CLAN;
    work.kept[0].serial = 7;
    work.kept[0].item = old_cape(8);
    to_disk();
    ticker += TICKS;
    armory_command(B, "borrow 1");
    tick_login();
    armory_tick();
    for (slot = 30; slot < INVENTORYSIZE; slot++)
        if (ch[B].item[slot] && is_pair(it + ch[B].item[slot], 8)) _exit(0);
    _exit(3);
}

static void old_capes(void) {
    int status;

    fflush(stdout);
    if (!fork()) old_capes_play();
    wait(&status);
    checks++;
    if (!status) return;
    failures++;
    printf("FAIL old capes become earrings: %d\n", status);
}

// ----- Hand to Hand from before it was taken out (docs/no-hand-to-hand.md) -----

static struct item old_gloves(int level) {
    int in = create_item("dagger1q1");
    struct item tmp = it[in];

    destroy_item(in);
    memset(tmp.name, 0, sizeof(tmp.name));
    memset(tmp.description, 0, sizeof(tmp.description));
    strcpy(tmp.name, "Pair of Gloves");
    strcpy(tmp.description, "Pair of Gloves of Hand to Hand.");
    tmp.flags &= ~IF_DAGGER;
    tmp.sprite = 51617;
    memset(tmp.mod_index, 0, sizeof(tmp.mod_index));
    memset(tmp.mod_value, 0, sizeof(tmp.mod_value));
    tmp.mod_index[0] = V_HAND, tmp.mod_value[0] = level;
    return tmp;
}

static int is_dagger(const struct item *in, int level) {
    int n, stat = 0, need = 0;

    for (n = 0; n < MAXMOD; n++) {
        if (in->mod_index[n] == V_DAGGER) stat = in->mod_value[n];
        if (in->mod_index[n] == -V_DAGGER) need = in->mod_value[n];
        if (in->mod_index[n] == V_HAND) return 0;
    }
    return !strcmp(in->name, "Dagger") && !strcmp(in->description, "Dagger of Dagger.") && (in->flags & IF_DAGGER) && stat == level && need;
}

static void old_hands_play(void) {
    struct stash *st;
    int n, used, spent, in;

    next_tag = 0;
    two_players();
    if ((in = ch[A].item[WN_RHAND])) {
        ch[A].item[WN_RHAND] = 0;
        destroy_item(in);
    }
    in = create_item("dagger1q1");
    it[in] = old_gloves(3);
    it[in].carried = A;
    ch[A].item[WN_RHAND] = in;
    ch[A].exp = 1000000;
    used = ch[A].exp_used = calc_exp(A); // the login corrects what does not add up
    for (n = 1, spent = 0; n < 30; n++) spent += raise_cost(V_HAND, n);
    ch[A].value[1][V_HAND] = 30;
    ch[A].exp_used += spent;
    if (!(st = stash_of(A))) _exit(8);
    {
        struct item gloves = old_gloves(4);

        stash_set(stash_tab(st, 0), 0, &gloves);
    }
    stash_changed(st, 0, A);
    leaves(&A);
    tick_login();
    comes_back();
    if (ch[A].value[1][V_HAND] || ch[A].value[0][V_HAND]) _exit(1);
    if (ch[A].exp_used != used || ch[A].exp != 1000000) _exit(2);
    if (!is_dagger(it + ch[A].item[WN_RHAND], 3)) _exit(3);
    if (!(st = stash_of(A)) || !is_dagger(st->tab[0]->itm, 4)) _exit(4);
    if (raise_value(A, V_HAND)) _exit(5);

    // without a weapon she still hits, as 3.5's at Hand to Hand 1
    destroy_item(ch[A].item[WN_RHAND]);
    ch[A].item[WN_RHAND] = 0;
    update_char(A);
    n = unarmed_skill(A);
    if (n < 2 || n > 16 + tactics2skill(ch[A].value[0][V_TACTICS]) || ch[A].value[0][V_OFFENSE] < n) _exit(6);
    leaves(&A);
    tick_login();
    comes_back();
    _exit(ch[A].exp_used == used ? 0 : 7);
}

static void old_hands(void) {
    int status;

    fflush(stdout);
    if (!fork()) old_hands_play();
    wait(&status);
    checks++;
    if (!status) return;
    failures++;
    printf("FAIL Hand to Hand comes back as experience: %d\n", status);
}

// ----- two characters of one account and its crafts -----

static int count_made(int cn) {
    int n, cnt = 0;

    for (n = 30; n < INVENTORYSIZE; n++) cnt += ch[cn].item[n] && (it[ch[cn].item[n]].flags & IF_MASTERWORK);
    return cnt;
}

static void ticks(int cnt) {
    for (; cnt > 0; cnt--, ticker++) {
        craft_tick(1);
        craft_tick(2);
        tick_login();
    }
}

// another server wrote it
static struct craft_record *elsewhere(void) { return &craft_row(ch[A].sID, 1)->r; }

static void craft_account_play(void) {
    char *const line = "helmet 1";
    int level, old, used, n;

    next_tag = 0;
    crafts_on = 1;
    two_players();
    online_as(1, A), online_as(2, B);
    carries(A, bar(1000)), carries(B, bar(1000));
    ch[B].sID = work.chars[1].sID = ch[A].sID; // B is another character of A's account

    // nothing is known before it is read, and what he typed happens by itself then
    if (craft_of(A) || craft_of(B)) _exit(1);
    craft_command(B, line);
    ticks(TICKS);
    if (!craft_of(A) || craft_of(A) != craft_of(B) || craft_knows(craft_of(A), CRAFT_GEAR)) _exit(2);

    // what one learns, the other knows at once, and the database with the next save
    if (!craft_add_recipe(A, CRAFT_GEAR, CRAFT_ALL) || craft_add_recipe(B, CRAFT_GEAR, CRAFT_ALL)) _exit(3);
    craft_command(B, line);
    if (count_made(B) != 1 || craft_has(B, MAT_SILVER) != 880) _exit(4);
    if (craft_row(ch[A].sID, 0)) _exit(5);
    save_char(B, 0);
    tick_login();
    if (craft_row(ch[A].sID, 0)) _exit(6); // B has nothing new
    ch[A].level = 30;
    craft_command(A, "mastery smith"), craft_command(A, "mastery smith");
    save_char(A, 0);
    tick_login();
    if (elsewhere()->tier[CRAFT_GEAR] != CRAFT_ALL || elsewhere()->mastery != CRAFT_SMITH) _exit(7);
    if (craft_master(B, CRAFT_SMITH) != B || get_support_prof(B, P_SMITH) != CRAFT_PROF || get_support_prof(B, P_ENHANCER)) _exit(8);

    // both dig here, and a third one in another area: every wall counts once
    for (n = 0; n < craft_walls(3); n++) craft_dug(n & 1 ? A : B);
    if (craft_miner(A) != 3 || craft_miner(B) != 3) _exit(9);
    elsewhere()->dug += 500;
    elsewhere()->tier[1] = CRAFT_ALL;
    save_char(A, 0), save_char(B, 0);
    save_char(A, 0), save_char(B, 0);
    tick_login();
    if (elsewhere()->dug != craft_walls(3) + 500) _exit(14);
    ticks(TICKS * 65);
    if (craft_of(A)->dug != craft_walls(3) + 500 || !craft_knows(craft_of(B), 1) || craft_of(B)->mastery != CRAFT_SMITH) _exit(16);

    // he logs out, she still knows everything
    player[2] = NULL, ch[B].player = 0;
    leaves(&B);
    tick_login();
    craft_command(A, line);
    if (count_made(A) != 1) _exit(17);
    memset(elsewhere(), 0, sizeof(struct craft_record));
    elsewhere()->tier[CRAFT_GEAR] = CRAFT_ALL;
    ch[A].sID = 99999; // another account: nothing of the first
    ticks(TICKS);
    if (!craft_of(A) || craft_of(A)->dug || craft_knows(craft_of(A), 1)) _exit(23);
    craft_add_recipe(A, CRAFT_GEAR, CRAFT_ALL);
    craft_command(A, line);
    if (count_made(A) != 2) _exit(24);

    // a save is refused: what she learnt is not in the database, and with the next reading nobody knows it
    craft_add_recipe(A, 2, CRAFT_ALL);
    craft_dug(A);
    work.chars[0].area = areaID + 7;
    save_char(A, 0);
    tick_login();
    work.chars[0].area = areaID;
    if (craft_row(99999, 0) && craft_row(99999, 0)->r.tier[2]) _exit(25);
    ticks(TICKS * 65);
    if (!craft_of(A) || craft_knows(craft_of(A), 2) || craft_of(A)->dug) _exit(26);
    craft_add_recipe(A, CRAFT_GEAR, CRAFT_ALL);

    // what waits for a save stays through a reading, and one that crosses a save is not believed
    craft_add_recipe(A, 2, CRAFT_ALL);
    craft_dug(A);
    ticks(TICKS * 65);
    if (!craft_knows(craft_of(A), 2) || craft_of(A)->dug != 1) _exit(27);
    ticker += TICKS * 10;
    craft_load(A, 0);
    craft_dug(A);
    craft_save(A);
    if (craft_of(A)->dug != 2) _exit(28);
    tick_login();
    if (craft_of(A)->dug != 2) _exit(29);
    craft_row(99999, 1)->r.dug = 2, craft_row(99999, 1)->r.tier[2] = craft_row(99999, 1)->r.tier[CRAFT_GEAR] = CRAFT_ALL; // that save

    // points of 3.5 come back as experience, once, and a Miner keeps what he found in the mines
    ch[A].value[1][V_PROFESSION] = max(1, ch[A].value[1][V_PROFESSION]);
    for (level = 0; level < 30; level++) {
        ch[A].exp += raise_cost(V_PROFESSION, ch[A].value[1][V_PROFESSION]);
        raise_value(A, V_PROFESSION);
    }
    old = ch[A].value[1][V_PROFESSION];
    used = ch[A].exp_used;
    ch[A].prof[P_MINER] = 15;
    ch[A].prof[P_TRADER] = 10;
    ticks(10);
    if (ch[A].prof[P_MINER] || ch[A].prof[P_TRADER] != 10 || ch[A].value[1][V_PROFESSION] != old - 15 || ch[A].exp_used >= used) _exit(10);
    if (craft_miner(A) != 15) _exit(11);
    used = ch[A].exp_used;
    ticks(10);
    if (ch[A].exp_used != used || ch[A].value[1][V_PROFESSION] != old - 15) _exit(12);
    ch[A].prof[P_MINER] = 20; // bought where crafts are off: gone, and worth nothing here
    ticks(10);
    if (ch[A].prof[P_MINER] || craft_miner(A) != 15) _exit(15);

    // studying: a plain piece at once, up to its tier, one with stats only the second time
    ch[A].citem = create_item("sword3q3");
    it[ch[A].citem].carried = A;
    craft_command(A, "study");
    if (ch[A].citem || craft_tier(craft_of(A), 4) != 3 || craft_knows_all(craft_of(A), CRAFT_GEAR + 4)) _exit(18);
    ch[A].citem = create_item("sword5q3");
    it[ch[A].citem].carried = A;
    for (n = 0; n < MAXMOD && it[ch[A].citem].mod_index[n]; n++);
    it[ch[A].citem].mod_index[n] = V_PARRY, it[ch[A].citem].mod_value[n] = 4;
    craft_command(A, "study");
    if (!ch[A].citem || craft_tier(craft_of(A), 4) != 3) _exit(19);
    craft_command(A, "study");
    if (ch[A].citem || craft_tier(craft_of(A), 4) != 5) _exit(20);
    carries(A, bar(2000));
    old = craft_has(A, MAT_SILVER);
    craft_command(A, "sword 6");
    if (craft_has(A, MAT_SILVER) != old || count_made(A) != 2) _exit(21);
    craft_command(A, "sword 5 x2");
    if (craft_has(A, MAT_SILVER) != old - 2000 || count_made(A) != 4) _exit(22);

    // no room, no silver, an unknown recipe: nothing is used up
    old = craft_has(A, MAT_SILVER);
    craft_command(A, "two-handed sword 1");
    craft_command(A, "helmet 10");
    craft_command(A, "helmet 11");
    craft_command(A, "helmet 1 x0");
    craft_command(A, "helmet 1 x51");
    craft_command(A, "helmet -1");
    for (level = 30; level < INVENTORYSIZE; level++)
        if (!ch[A].item[level]) carries(A, create_item("torch"));
    craft_command(A, line);
    if (craft_has(A, MAT_SILVER) != old || count_made(A) != 4) _exit(13);
    _exit(0);
}

static void craft_account(void) {
    int status;

    fflush(stdout);
    if (!fork()) craft_account_play();
    wait(&status);
    checks++;
    if (!status) return;
    failures++;
    printf("FAIL crafts of an account: %d\n", WIFEXITED(status) ? WEXITSTATUS(status) : -status);
}

// ----- everybody's turn (backup_players) -----

static void online_as(int nr, int cn) {
    player[nr] = xcalloc(sizeof(struct player), IM_BASE);
    player[nr]->state = ST_NORMAL;
    player[nr]->cn = cn;
    ch[cn].player = nr;
    exchange_enter(cn);
}

static int saved_at(int cn) {
    int group;

    return exchange_saved(cn, &group);
}

static void turns_play(void) {
    extern int used_queries;
    int n, a, b, c, saves = 0, longest = 0, busy;

    next_tag = 0;
    three_players();
    online_as(1, A), online_as(2, B), online_as(3, C);
    for (n = 0; n < SAVE_INTERVAL * 10; n++, ticker++) {
        // A and B share something again as soon as they were saved
        if (n % 100 == 0) exchange(A, B);
        a = saved_at(A), b = saved_at(B), c = saved_at(C);
        longest = max(longest, ticker - min(min(a, b), c));
        backup_players();
        if (used_queries > 1) _exit(1);
        if (used_queries) saves++;
        if ((saved_at(A) != a) + (saved_at(C) != c) > 1) _exit(2); // two groups at once
        if (saved_at(A) != saved_at(B)) _exit(3);
        tick_login();
    }
    if (longest > SAVE_INTERVAL) _exit(4);
    if (saves < 19 || saves > 21) _exit(5); // C, and the two others with one save

    // the database is busy: one save waits at most
    for (busy = 0, n = 0; n < SAVE_INTERVAL * 3; n++, ticker++) {
        backup_players();
        busy = max(busy, used_queries);
    }
    if (busy != 1) _exit(6);
    for (n = 0; n < 10; n++, ticker++) {
        tick_login();
        backup_players();
    }
    if (ticker - min(saved_at(A), saved_at(C)) > 10) _exit(7);
    _exit(0);
}

static void turns(void) {
    int status;

    fflush(stdout);
    if (!fork()) turns_play();
    wait(&status);
    checks++;
    if (!status) return;
    failures++;
    printf("FAIL everybody's turn: %d\n", WEXITSTATUS(status));
}

// Whoever loses his connection is saved at once and stays in the line
static void lagged_play(void) {
    extern int used_queries;
    const int *list;
    int n, was, saves = 0, longest = 0, start, busy;

    next_tag = 0;
    three_players();
    online_as(1, A), online_as(2, B), online_as(3, C);
    for (n = 0; n < SAVE_INTERVAL * 2 || ticker - saved_at(A) < TICKS * 20; n++, ticker++) backup_players(), tick_login();

    kick_player(1, NULL);
    if (player[1] || ch[A].player) _exit(1);
    // that she left is a query too, and somebody whose 2 minutes are over goes first
    was = ticker;
    for (n = 0; n < 3; n++, ticker++) tick_login(), backup_players();
    if (saved_at(A) < was) _exit(2);
    tick_login();

    // she stays: her turn comes as everybody's
    start = ticker;
    for (; ticker < start + SAVE_INTERVAL * 10; ticker++) {
        longest = max(longest, ticker - min(min(saved_at(A), saved_at(B)), saved_at(C)));
        backup_players();
        if (used_queries > 1) _exit(3);
        saves += used_queries;
        tick_login();
    }
    if (longest > SAVE_INTERVAL) _exit(4);
    if (saves < 28 || saves > 32) _exit(5);

    // just saved: not again
    for (; ticker - saved_at(B) != TICKS; ticker++) backup_players(), tick_login();
    was = saved_at(B);
    kick_player(2, NULL);
    for (n = 0; n < TICKS * 10; n++, ticker++) backup_players(), tick_login();
    if (saved_at(B) != was) _exit(6);

    // the database is busy: he waits until it is done
    for (; ticker - saved_at(C) < TICKS * 10; ticker++) backup_players(), tick_login();
    save_char(A, 0);
    was = saved_at(C);
    kick_player(3, NULL);
    busy = used_queries;
    for (n = 0; n < TICKS * 5; n++, ticker++) backup_players();
    if (saved_at(C) != was || used_queries != busy) _exit(7);
    was = ticker;
    for (n = 0; n < 4; n++, ticker++) tick_login(), backup_players();
    if (saved_at(C) < was) _exit(8);
    while (used_queries) tick_login();

    // who has left the game is out of the line
    kick_char(A);
    for (n = exchange_players(&list) - 1; n >= 0; n--)
        if (list[n] != B && list[n] != C) _exit(9);
    if (exchange_players(&list) != 2) _exit(10);
    kick_char(C);
    if (exchange_players(&list) != 1 || list[0] != B) _exit(11);
    _exit(0);
}

static void lagged(void) {
    int status;

    fflush(stdout);
    if (!fork()) lagged_play();
    wait(&status);
    checks++;
    if (!status) return;
    failures++;
    printf("FAIL lost connection: %d (signal %d)\n", WEXITSTATUS(status), WTERMSIG(status));
}

static long long cpu(void) {
    struct timespec t;

    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return t.tv_sec * 1000000000LL + t.tv_nsec;
}

// An hour with so many players, 40 things in every backpack and 80 in the depot
static void measure(int players) {
    static unsigned char ppd[8000];
    extern unsigned int save_char_cnt;
    long long t, all = 0, save = 0, longest = 0;
    int n, m, cn, in, before;
    struct stash *st = NULL;

    bench = 1;
    for (n = 1; n <= players; n++) {
        cn = create_char("new_warrior_m", 0);
        ch[cn].flags |= CF_USED | CF_ALIVE | CF_PLAYER;
        ch[cn].ID = ch[cn].sID = n;
        ch[cn].level = 50;
        for (m = 30; m < 70; m++) {
            if (ch[cn].item[m]) continue;
            in = create_special_item(1 + rand() % 60, 20, 10000, 50);
            ch[cn].item[m] = in;
            it[in].carried = cn;
        }
        for (m = 0; m < TICKS && !(st = stash_get(cn)); m++, ticker++) tick_login(), stash_tick();
        if (!st) {
            printf("FAIL no stash\n");
            exit(1);
        }
        for (m = 0; m < 80; m++) {
            in = create_special_item(1 + rand() % 60, 20, 10000, 50);
            stash_set(stash_tab(st, m / STASH_SIZE), m % STASH_SIZE, it + in);
            stash_changed(st, m / STASH_SIZE, cn);
            free_item(in);
        }
        memset(ppd, 0, sizeof(ppd));
        for (m = 0; m < (int)sizeof(ppd); m += 1 + rand() % 3) ppd[m] = rand(); // quests, missions and the like
        memcpy(set_data(cn, PERSISTENT_PLAYER_DATA | 0x7ffff, sizeof(ppd)), ppd, sizeof(ppd));
        online_as(n, cn);
    }
    before = save_char_cnt;
    for (n = 0; n < TICKS * 3600; n++, ticker++) {
        m = save_char_cnt;
        t = cpu();
        backup_players();
        t = cpu() - t;
        all += t;
        if (save_char_cnt != m) {
            save += t;
            longest = max(longest, t);
        }
        tick_login();
        if (n == SAVE_INTERVAL) bench_file = NULL;
        if (n % (TICKS * 600) == 0) // now and then somebody was at his depot
            for (m = 1; m <= players; m++)
                if ((st = stash_get(player[m]->cn))) stash_changed(st, rand() % 2, player[m]->cn);
    }
    m = save_char_cnt - before;
    printf("%d players: %d saves an hour, %.3f ms each on the game thread, %.3f ms at most; a tick without one %.1f us; %.1f MB of queries an hour, %.1f KB each\n", players, m, save / 1e6 / m, longest / 1e6, (all - save) / 1e3 / (TICKS * 3600 - m), bench_bytes / 1048576.0, bench_bytes / 1024.0 / m);
}

int main(int argc, char *argv[]) {
    int n;

    shared = mmap(NULL, sizeof(*shared) + sizeof(struct total), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (shared == MAP_FAILED) {
        printf("FAIL no memory\n");
        return 1;
    }

    maxchars = 384;
    maxitem = argc > 1 ? 40960 : 20480;
    maxeffect = 1024;
    areaID = 40; // nothing of its own to load
    areaM = 1;
    multi = 0;
    srand(1);
    ticker = 100000;
    time_now = realtime = time(NULL);

    if (!init_mem() || !init_prof() || !init_log() || !init_sector() || !init_los() || !init_timer() || !init_notify() || !init_create() || !init_lib() || !init_path() || !init_effect() || !init_container() || !init_store()) {
        printf("FAIL the world didn't start\n");
        return 1;
    }
    player = xcalloc(sizeof(struct player *) * MAXPLAYER, IM_BASE); // nobody is connected
    call_area_load();
    areaID = 13; // only there clans are saved
    tick_login();

    if (argc > 1) {
        if (argc > 2) bench_file = fopen(argv[2], "w");
        measure(min(atoi(argv[1]), MAXPLAYER - 1));
        return 0;
    }

    for (n = 0; n < ARRAYSIZE(scenario); n++)
        if (!getenv("ONLY") || strstr(scenario[n].name, getenv("ONLY"))) all_faults(scenario + n); // ONLY=refused
    refused();
    old_capes();
    old_hands();
    craft_account();
    turns();
    lagged();

    printf("exchange: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
