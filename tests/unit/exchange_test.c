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
#include "exchange.h"
#include "ext.h"
#include "libload.h"
#include "log.h"
#include "los.h"
#include "map.h"
#include "market.h"
#include "marketrule.h"
#include "mem.h"
#include "misc_ppd.h"
#include "notify.h"
#include "path.h"
#define NEED_PLAYER_STRUCT
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#undef NEED_PLAYER_STRUCT
#include "save.h"
#include "savepace.h"
#include "sector.h"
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

struct blob {
    int len;
    unsigned char data[BLOB];
};
struct char_row {
    int ID, sID, area, mirror;
    struct blob chr, item, ppd;
};
struct depot_row {
    int ID, area, mirror, cID;
    struct blob data;
};
struct grave_row {
    int ID, cID, area, mirror, keep, version;
    struct item item;
};
struct kept_row {
    int ID, clan, serial, donor;
    struct item item;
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
    struct offer_row offer[OFFERS];
    struct pickup_row pickup[OFFERS];
    int next_offer, next_pickup;
    long long cut;
    struct char_row chars[ROWS];
    struct depot_row depot[ROWS];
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
static int in_trx, my_errno, affected, last_ID;

enum { KILL,
       LOST,
       LOST_AFTER,
       DEADLOCK,
       FETCH }; // a deadlock, too, but told when the answer is fetched, as MariaDB may do for a select
static int fault, fault_at, points, queries, armed, fetch_fails;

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

static int unhex(const char *p, unsigned char *to, int size) {
    int n;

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
    int n, ID = 0, area = 0, mirror = 0, cID = 0, keep = 0, value;
    const char *p, *where = strstr(q, " where ");

    affected = 0;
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
        if (number_after(where, "cID=", &cID) && r->cID != cID) return;
        blob_after(q, "data='", &r->data);
        if ((p = strstr(q, "area=")) && p < where) {
            r->area = atoi(p + 5);
            number_after(p, "mirror=", &r->mirror);
            number_after(p, "cID=", &r->cID);
        }
    } else if (!strncmp(q, "insert into graves ", 19)) {
        struct grave_row *r;

        for (r = work.grave; r->ID; r++)
            if (r == work.grave + GRAVES - 1) unknown("so many graves");
        r->ID = ++work.next_grave;
        p = strstr(q, "values (");
        if (sscanf(p, "values (%d,%d,%d,%d,%d,%d,'", &r->cID, &value, &r->version, &r->area, &r->mirror, &r->keep) != 6) unknown(q);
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
        number_after(where, "area=", &area), number_after(where, "mirror=", &mirror), number_after(where, "keep=", &keep);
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
        for (p = q; (p = strstr(p, "(ID=")); p++) {
            struct depot_row *r = depot_row(atoi(p + 4));

            if (r && r->area == area && r->cID == atoi(strstr(p, "cID=") + 4)) num(now.rows++, 0, r->ID);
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
    } else if (!strncmp(q, "select data,area,mirror,cID from depot", 38) || !strncmp(q, "select data from depot", 22)) {
        struct depot_row *r;

        number_after(where, "ID=", &ID);
        if (!(r = depot_row(ID))) return;
        col(0, 0, r->data.len ? r->data.data : NULL, r->data.len);
        num(0, 1, r->area), num(0, 2, r->mirror), num(0, 3, r->cID);
        now.rows = 1;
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
    } else if (strstr(q, " graves") || strstr(q, " depot set") || strstr(q, " clans set") || strstr(q, " clubs set") || strstr(q, " clan_armory")) unknown(q);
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
    if (!strncmp(q, "select ID from chars", 20))
        for (p = strstr(q, " in ("); p; p = strchr(p + 1, ',')) now.rows++;
    if (!strncmp(q, "select ID from depot", 20))
        for (p = q; (p = strstr(p + 1, "(ID="));) now.rows++;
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
        if (fault == FETCH) fetch_fails = queries == fault_at && in_trx && !strncmp(q, "select ", 7) && (strstr(q, " market_offer ") || strstr(q, " pickup "));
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

    if (!strcmp(q, "start transaction")) in_trx = 1;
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

    if (fetch_fails) {
        fetch_fails = in_trx = 0;
        work = shared->disk;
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
unsigned int __wrap_sleep(unsigned int seconds) { return 0; }
unsigned long __wrap_mysql_real_escape_string(MYSQL *my, char *to, const char *from, unsigned long len) {
    static const char hex[] = "0123456789abcdef";
    unsigned long n;
    char *start = to;

    if (bench) { // as MariaDB does it
        for (n = 0; n < len; n++) {
            const char *p = memchr("\0\n\r\\'\"\032", from[n], 7);

            if (p) *to++ = '\\';
            *to++ = p ? "0nr\\'\"Z"[p - "\0\n\r\\'\"\032"] : from[n];
        }
        *to = 0;
        return to - start;
    }
    for (n = 0; n < len; n++) {
        *to++ = hex[(unsigned char)from[n] / 16];
        *to++ = hex[(unsigned char)from[n] % 16];
    }
    *to = 0;
    return len * 2;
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
    int silver; // units of the metal
    long long gold;
};

static void count_item(struct total *t, const struct item *in) {
    if (!in->flags) return;
    if (in->flags & IF_MONEY) t->gold += in->value;
    else if (in->driver == IDR_ENHANCE) t->silver += market_units(in);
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
        if (d->ID && d->data.len) {
            uncompress_string(buf, (unsigned char *)d->data.data, sizeof(buf));
            t->gold += depot->gold;
            for (m = 0; m < MAXDEPOT; m++) count_item(t, depot->itm + m);
        }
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
    struct depot_ppd *depot;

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
    depot = set_data(cn, DRD_DEPOT_PPD, sizeof(struct depot_ppd));
    depot->loaded = 1;
    depot->gold = 5000;
    depot->changes++;
    update_char(cn);
    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
    ch[cn].duration = 1000;
    if (!drop_char(cn, x, y, 0)) {
        printf("FAIL no room for %s\n", name);
        stop();
    }

    for (n = 0; work.chars[n].ID; n++);
    work.chars[n].ID = work.chars[n].sID = ch[cn].ID;
    work.depot[n].ID = work.depot[n].cID = ch[cn].ID;
    work.chars[n].area = work.depot[n].area = areaID;
    work.chars[n].mirror = work.depot[n].mirror = areaM;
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

static int in1, in2;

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

static void depot_play(void) {
    struct depot_ppd *depot = set_data(A, DRD_DEPOT_PPD, sizeof(struct depot_ppd));

    player_depot(A, 0, 1, 1, 1);
    depot->changes++;
    needs(!ch[A].citem && depot->itm[0].flags, "it lies in the depot");
    ch[A].gold -= 4000;
    depot->gold += 4000;
    step();
    player_depot(A, 0, 1, 0, 1);
    depot->changes++;
    needs(ch[A].citem, "she has it again");
    step();
    leaves(&A);
    step();
}

// the account's depot goes to another character, who is in another area
static void release_play(void) {
    struct depot_ppd *depot = set_data(A, DRD_DEPOT_PPD, sizeof(struct depot_ppd));

    player_depot(A, 0, 1, 0, 1);
    depot->changes++;
    step();
    release_depot(ch[A].sID, 1);
    step();
    needs(!depot->loaded, "she has it no more");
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
    leaves(&A);
    tick_login();
    point();
    comes_back();
    step();
    leaves(&A);
    step();
}

static int body, ct;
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
static void asks(int cn, int what, int ID) {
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
    asks(B, MARKET_CL_TAKE, 0);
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
    asks(B, MARKET_CL_BACK, 1);
    settle();
    needs(!work.offer[0].ID && work.pickup[0].amount == 300 && !units(B), "it waits for him");
    needs(said == MARKET_DONE_BACK, "and he is told so");
    asks(B, MARKET_CL_TAKE, 1);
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

// The save with the purchase is refused, as her row isn't ours. The next one pays for it.
static void market_refused_play(void) {
    int gold = ch[A].gold;

    offers(B, metal, 100, 50);
    settle();
    work.chars[0].area = areaID + 7;
    to_disk();
    buys(A, 0, &metal_unit, 40, 2000);
    settle();
    needs(!units(A) && ch[A].gold == gold - 2000 && work.offer[0].amount == 100, "nothing happened yet");
    work.chars[0].area = areaID;
    to_disk();
    save_char(A, 0);
    settle();
    needs(units(A) == 40 && ch[A].gold == gold - 2000 && work.offer[0].amount == 60, "now it did");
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
    work.chars[0].area = areaID + 7; // the next one will be refused
    to_disk();
    market_tick();
    needs(units(A) == 40, "she has it in the game");
    step();
    leaves(&A);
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
    asks(A, MARKET_CL_TAKE, 0);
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

// The trade window (src/trade.c): a ring and gold for another one, both clients connected.
static void clicks(int cn, const char *format, ...) { // b, h or i for each number
    unsigned char buf[16];
    int len = 0, n, size;
    va_list args;
    unsigned int val;

    va_start(args, format);
    for (; *format; format++) {
        val = va_arg(args, unsigned int);
        size = *format == 'b' ? 1 : *format == 'h' ? 2 : 4;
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

    asks(B, MARKET_CL_BACK, work.offer[0].ID);
    settle();
    asks(B, MARKET_CL_TAKE, 0);
    settle();
    needs(units(B) == 310 && market_units(it + metal) == 300 && trade_locked(B, metal), "what comes back doesn't go into the pile on offer");
    leaves(&A);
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

static void shop_start(void) {
    three_players();
    npc = npc_at(30, 31, 0);
    create_store(npc, 0);
    memset(store[ch[npc].store], 0, sizeof(struct store));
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
static int in_graves(int ID) {
    int n, cnt = 0;

    for (n = 0; n < GRAVES; n++) cnt += work.grave[n].ID && work.grave[n].cID == ID && !work.grave[n].area;
    return cnt;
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
    leaves(&B);
    step();
    tick_login();
    // saved in between, she left the group before the gift: then it works
    needs(in_armory() + in_graves(5001) == 1 && (save_step || !in_armory()), "he gets it back");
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
    work.depot[0].area = work.depot[0].mirror = work.depot[0].cID = -1;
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
    {"depot changes hands", two_players, release_play, 0},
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
    {"market, back from before", market_start, market_again_play, 0},
    {"market, sold while she left", two_rows_start, market_left_play, 0},
    {"market, a full purse", purse_start, market_purse_play, 0},
    {"market, sold to a dead one", two_rows_start, market_dead_play, 0},
    {"trade window", window_start, window_play, 0},
    {"trade window, one side left", window_start, window_gone_play, 0},
    {"market, while they trade", market_trade_start, market_trade_play, 0},
    {"shop", shop_start, shop_play, MAY_VANISH | NO_GOLD},
    {"given to the clan armory", armory_start, armory_play, 0},
    {"the clan armory is full", armory_full_start, armory_full_play, 0},
    {"clan armory, save refused", armory_start, armory_refused_play, 0},
    {"clan armory, back from before", armory_back_start, armory_back_play, 0},
    {"server shutdown", two_players, shutdown_play, 0},
};

// Plays s in a process of its own. Returns its exit code: 0 it got to the end, 9 killed
static int play(struct scenario *s, struct total *before) {
    int cn, status;

    fflush(stdout);
    if (!fork()) {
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
    return 1;
}

static void all_faults(struct scenario *s) {
    static const char *const fault_name[] = {"killed", "connection lost", "connection lost after the commit", "deadlock", "deadlock told late"};
    static int *const who[] = {&A, &B};
    struct total *before = (struct total *)(shared + 1);
    int cnt = 0, bad = 0, ret, w, end;
    char why[100] = "";

    for (fault = KILL; fault <= FETCH; fault++)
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
    struct depot_ppd *depot;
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
        if (work.depot[0].area > 0) _exit(4); // and her depot

        // who stays is written completely the next time, also what the refused save should have changed in his depot
        work.chars[1].area = areaID;
        to_disk();
        depot = set_data(B, DRD_DEPOT_PPD, sizeof(struct depot_ppd));
        depot->gold += 100;
        depot->changes++;
        ch[B].gold -= 100;
        work.depot[1].area = areaID + 7;
        to_disk();
        save_char(B, 0);
        tick_login();
        work.depot[1].area = areaID;
        to_disk();
        save_char(B, 0);
        tick_login();
        count(&after, &shared->disk);
        if (before.gold != after.gold) _exit(5);
        _exit(0);
    }
    wait(&status);
    checks++;
    if (!status) return;
    failures++;
    printf("FAIL refused save: %d\n", WEXITSTATUS(status));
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
    struct depot_ppd *depot;
    int n, slot, pairs;

    next_tag = 0;
    two_players();
    depot = set_data(A, DRD_DEPOT_PPD, sizeof(struct depot_ppd));
    depot->itm[0] = old_cape(4), depot->itm[MAXDEPOT - 1] = old_cape(5);
    depot->changes++;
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
    depot = set_data(A, DRD_DEPOT_PPD, sizeof(struct depot_ppd));
    if (!is_pair(depot->itm, 4) || !is_pair(depot->itm + MAXDEPOT - 1, 5)) _exit(1);
    for (n = pairs = 0; n < MAXDEPOT; n++) pairs += is_pair(depot->itm + n, 6) || is_pair(depot->itm + n, 7);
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
    struct depot_ppd *depot;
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
    depot = set_data(A, DRD_DEPOT_PPD, sizeof(struct depot_ppd));
    depot->itm[0] = old_gloves(4);
    depot->changes++;
    leaves(&A);
    tick_login();
    comes_back();
    if (ch[A].value[1][V_HAND] || ch[A].value[0][V_HAND]) _exit(1);
    if (ch[A].exp_used != used || ch[A].exp != 1000000) _exit(2);
    if (!is_dagger(it + ch[A].item[WN_RHAND], 3)) _exit(3);
    depot = set_data(A, DRD_DEPOT_PPD, sizeof(struct depot_ppd));
    if (!is_dagger(depot->itm, 4)) _exit(4);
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
    struct depot_ppd *depot;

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
        depot = set_data(cn, DRD_DEPOT_PPD, sizeof(struct depot_ppd));
        for (m = 0; m < 80; m++) {
            in = create_special_item(1 + rand() % 60, 20, 10000, 50);
            depot->itm[m] = it[in];
            free_item(in);
        }
        depot->loaded = depot->changes = 1;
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
            for (m = 1; m <= players; m++) ((struct depot_ppd *)set_data(player[m]->cn, DRD_DEPOT_PPD, sizeof(struct depot_ppd)))->changes++;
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
        if (!getenv("ONLY") || strstr(scenario[n].name, getenv("ONLY"))) all_faults(scenario + n); // while working on one
    refused();
    old_capes();
    old_hands();
    turns();
    lagged();

    printf("exchange: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
