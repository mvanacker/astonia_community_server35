/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <mysql/mysql.h>
#include <mysql/mysqld_error.h>
#include <pthread.h>
#include <ctype.h>
#include <zlib.h>
#include <math.h>

#include "server.h"
#include "classpick.h"
#define GRAVES_TABLE "create table if not exists graves (ID int not null auto_increment, cID int not null, created int not null, save_version int not null, item blob not null, primary key (ID), key cID (cID))"
#define GRAVES_COLUMNS "alter table graves add column if not exists area int not null default 0, add column if not exists mirror int not null default 0, add column if not exists keep bigint unsigned not null default 0, add key if not exists place (area,mirror,keep)"
#define GRAVES_KEEP "alter table graves modify column keep bigint unsigned not null default 0" // it was an int
#define LAST_SAVE_TABLE "create table if not exists last_save (area int not null, mirror int not null, nr bigint unsigned not null, primary key (area,mirror)) engine=InnoDB"
#include "mirror.h"
#include "save.h"
#include "weaponrule.h"
#include "earrings.h"
#include "log.h"
#include "create.h"
#include "tool.h"
#include "drdata.h"
#include "drvlib.h"
#include "direction.h"
#include "map.h"
#include "mem.h"
#include "lookup.h"
#include "chat.h"
#include "database.h"
#include "task.h"
#include "skill.h"
#include "talk.h"
#include "sleep.h"
#include "clan.h"
#include "armory.h"
#include "market.h"
#include "io.h"
#include "player.h"
#include "btrace.h"
#include "date.h"
#include "club.h"
#include "badip.h"
#include "stash.h"
#include "craft.h"
#include "container.h"
#include "note.h"
#include "argon.h"
#include "config.h"
#include "preconnect.h"
#include "regen.h"
#include "party.h"
#include "exchange.h"
#include "telemetry.h"
#include "starter.h"
#include "demonkind.h"
// what an account knows of the crafts: craftstore.c, docs/crafts.md. Saves write here, so InnoDB
#define CRAFT_ACCOUNT_TABLE "create table if not exists craft_account (ID int not null, mastery int not null default 0, changes int not null default 0, miner int not null default 0, dug int not null default 0, primary key (ID)) engine=InnoDB"
#define CRAFT_RECIPE_TABLE "create table if not exists craft_recipe (ID int not null, recipe int not null, tier int not null, primary key (ID,recipe)) engine=InnoDB"
#define PARTY_TABLE "create table if not exists party (ID int not null auto_increment, leader int not null, created int not null, primary key (ID))"
#define PARTY_MEMBER_TABLE "create table if not exists party_member (cID int not null, party int not null, joined int not null, seen int not null, primary key (cID), key party (party))"
#define PARTY_INVITE_TABLE "create table if not exists party_invite (cID int not null, from_cID int not null, created int not null, declined tinyint not null default 0, primary key (cID,from_cID), key from_cID (from_cID))"
#define ARMORY_TABLE "create table if not exists clan_armory (ID int not null auto_increment, clan int not null, clan_serial int not null, donor int not null, donated int not null, borrower int not null default 0, loan int not null default 0, lent int not null default 0, save_version int not null, item blob not null, primary key (ID), key clan (clan,clan_serial), key borrower (borrower)) engine=InnoDB"
// The stash of an account (stash.c). The table depot has one row for it: gold and the like, and which area has it.
// depot.data is 3.5's, moved to stash_tab when the account uses it next, with a copy in depot_old
#define DEPOT_COLUMNS "alter table depot add column if not exists version int not null default 1, add column if not exists gold int not null default 0, add column if not exists graves int not null default 0, add column if not exists bought int not null default 0"
#define STASH_TAB_TABLE "create table if not exists stash_tab (ID int not null, tab int not null, color int not null default 0, save_version int not null, name varbinary(40) not null, items blob not null, primary key (ID,tab)) engine=InnoDB"
#define DEPOT_OLD_TABLE "create table if not exists depot_old (nr int not null auto_increment, ID int not null, moved int not null, data blob not null, primary key (nr), key ID (ID)) engine=InnoDB"
#define AREA_EXITS_TABLE "create table if not exists area_exits (area int not null, x int not null, y int not null, to_area int not null, tx int not null, ty int not null, side int not null default 0, primary key (area,x,y), key to_area (to_area))"
#define AREA_EXITS_COLUMNS "alter table area_exits add column if not exists side int not null default 0"
#define PRECONNECT_TABLE "create table if not exists preconnect (ID int not null auto_increment, pass char(16) not null, cID int unsigned not null, name varchar(40) not null, from_area int not null, to_area int not null, to_mirror int not null, x int not null, y int not null, ip int unsigned not null, vflags int not null, created int not null, expires int not null, used tinyint not null default 0, light int not null default 0, x0 int not null default 0, y0 int not null default 0, x1 int not null default 0, y1 int not null default 0, primary key (ID), unique key pass (pass), key expires (expires))"
#define PRECONNECT_COLUMNS "alter table preconnect add column if not exists light int not null default 0, add column if not exists x0 int not null default 0, add column if not exists y0 int not null default 0, add column if not exists x1 int not null default 0, add column if not exists y1 int not null default 0"

#define DT_QUERY 1
#define DT_LOAD 2
#define DT_AREA 3
#define DT_LOOKUP_ID 4
#define DT_LOOKUP_NAME 5
#define DT_PUNISH 6
#define DT_CLANLOG 7
#define DT_EXTERMINATE 8
#define DT_CHECK_TASK 9
#define DT_RENAME 10
#define DT_RESCUE 11
#define DT_STAT_UPDATE 12
#define DT_LASTSEEN 13
#define DT_LOCKNAME 14
#define DT_UNLOCKNAME 15
#define DT_CLUBS 16
#define DT_CLANS 17
#define DT_CLANMEMBERS 18
#define DT_WARN 19
#define DT_READNOTES 20
#define DT_KARMALOG 21
#define DT_PLRNOTES 22
#define DT_SHOWALTS 23
#define DT_SUMMARY 24
#define DT_UPDATEGLOBAL 25
#define DT_PRECONNECT 27 // Astonia 4: area pre-connect passes (preconnect.c)
#define DT_PARTY 28 // Astonia 4: parties (party.c)
#define DT_SAVE 29 // Astonia 4: a batch, everything in one transaction (exchange.c)
#define DT_ARMORY 30 // Astonia 4: clan armories (armory.c)
#define DT_MARKET 31 // Astonia 4: the market (market.c)
#define DT_CRAFT 33 // Astonia 4: what accounts know of the crafts (craftstore.c)
#define DT_STASH 32 // Astonia 4: the stashes of accounts (stash.c)
#define DT_LATE 35 // Astonia 4: saves that wait, for staff (late_command())

#define MAXAREA 60
#define MAXMIRROR 27

#define SAVEBLOCKSIZE 4096

MYSQL mysql;

static void *db_thread(void *);
static int add_query(int type, char *opt1, char *opt2, int nolock);
static void load_char(char *name, char *password);
static void update_arealist(void);
void db_readnotes(int masterID, int victimID);
void db_showalts(int masterID, int victimID);
void db_plr_notes(int victimID, int sID);
void db_punish(char *who, char *desc);
void db_warn(char *who, char *desc);
void db_lookup_id(char *tID);
void db_lookup_name(char *name);
void db_karmalog(int masterID);
void db_lastseen(char *suID, char *srID);
void db_read_clanlog(char *query);
void db_exterminate(char *name, char *master);
void db_rename(char *name, char *master);
void db_lockname(char *name, char *master);
void db_unlockname(char *name, char *master);
void db_rescue_char(char *IDstring);
void db_stat_update(void);
void db_read_clubs(void);
void db_read_clans(void);
int isbanned_iplog(int ip);
void add_iplog(int ID, unsigned int ip);
void db_read_clan_membercount(int cnr);
void db_summary(char *key, int sID);
void db_update_global(void);

static pthread_t db_tid;
static pthread_mutex_t data_mutex;
static pthread_mutex_t server_mutex;

static volatile int db_thread_quit = 0;
volatile int global_online;

unsigned int query_cnt = 0, query_long = 0, query_long_max = 0;
unsigned long long query_time = 0, query_long_time = 0;

int summary_query_cnt = 0, summary_query_hour = 0;
long long summary_query_time = 0, summary_query_long = 0;

unsigned int save_char_cnt = 0, save_area_cnt = 0, exit_char_cnt = 0, save_subscriber_cnt = 0, save_char_mirror_cnt = 0, load_char_cnt = 0;

unsigned int query_stat[20];

int mysql_query_con(MYSQL *my, const char *query) {
    int err, ret, nr;
    unsigned long long start, diff;
    char buf[80];

    start = timel();

    while (1) {
        ret = mysql_query(my, query);
        err = mysql_errno(my);

        if (err >= CR_MIN_ERROR && err <= CR_MAX_ERROR) {
            elog("lost connection to server: %s", mysql_error(my));
            mysql_close(my);
            sleep(1);
            mysql_real_connect(my, config_data.dbhost, config_data.dbuser, config_data.dbpass, config_data.dbname, 0, NULL, 0);
        } else if (err == ER_NO_SUCH_TABLE) { // is this still needed? We are logging in with the correct database set already?
            elog("wrong database: %s", mysql_error(my));
            snprintf(buf, sizeof(buf), "use %s", config_data.dbname);
            mysql_query(my, buf);
        } else break;
    }

    diff = timel() - start;

    query_cnt++;
    query_time += diff;
    if (diff > 10000000) {
        query_long++;
        query_long_time += diff;
        if (diff > query_long_max) query_long_max = diff;
    }

    nr = diff / (500 * 1000ull);
    if (nr >= 0 && nr < 20) {
        query_stat[nr]++;
    }

    summary_query_long = max(diff, summary_query_long);
    summary_query_cnt++;
    summary_query_time += diff;

    return ret;
}

volatile int db_store = 0;

MYSQL_RES *mysql_store_result_cnt(MYSQL *my) {
    db_store++;

    return mysql_store_result(my);
}

void mysql_free_result_cnt(MYSQL_RES *result) {
    db_store--;

    mysql_free_result(result);
}

static int start_db_thread(void) {
    pthread_attr_t attr;

    if (pthread_mutex_init(&data_mutex, NULL)) return 0;
    if (pthread_mutex_init(&server_mutex, NULL)) return 0;

    if (pthread_attr_init(&attr)) return 0;
    if (pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_JOINABLE)) return 0;

    if (pthread_create(&db_tid, &attr, db_thread, NULL)) return 0;

    xlog("Created background thread for database accesses");

    return 1;
}

static void wait_db_thread(void) {
    int exit_status;

    xlog("Waiting for database thread to finish");
    db_thread_quit = 1;

    pthread_join(db_tid, (void **)&exit_status);

    xlog("Database thread finished with exit code %d", exit_status);

    if (query_cnt == 0) query_cnt = 1; // sanity check, should never happen...
    xlog("%d queries, %.2fs (%.2fms/q), %d long queries. Average long query: %.2fms, longest query: %.2fms.",
         query_cnt, query_time / 1000000.0, (double)query_time / query_cnt / 1000.0,
         query_long,
         query_long ? query_long_time / query_long / 1000.0 : 0.0,
         query_long_max / 1000.0);

    xlog("save_char_cnt=%d, save_area_cnt=%d, exit_char_cnt=%d, save_subscriber_cnt=%d, save_char_mirror_cnt=%d, load_char_cnt=%d",
         save_char_cnt, save_area_cnt, exit_char_cnt, save_subscriber_cnt, save_char_mirror_cnt, load_char_cnt);
}

// saves are transactions, which only InnoDB tables have (MariaDB's default)
static int need_transactions(void) {
    static const char *const table[] = {"chars", "depot", "stash_tab", "graves", "clans", "clubs", "clan_armory", "last_save", "market_offer", "market_sale", "pickup"};
    char query[256];
    MYSQL_RES *result;
    int n, cnt;

    for (n = 0; n < ARRAYSIZE(table); n++) {
        snprintf(query, sizeof(query), "select engine from information_schema.tables where table_schema=database() and table_name='%s' and engine<>'InnoDB'", table[n]);
        if (mysql_query(&mysql, query) || !(result = mysql_store_result(&mysql))) {
            elog("Could not read the engine of table %s: Error: %s (%d)", table[n], mysql_error(&mysql), mysql_errno(&mysql));
            return 0;
        }
        cnt = mysql_num_rows(result);
        mysql_free_result(result);
        if (!cnt) continue;

        xlog("converting table %s to InnoDB", table[n]);
        snprintf(query, sizeof(query), "alter table %s engine=InnoDB", table[n]);
        if (mysql_query(&mysql, query)) {
            elog("Could not convert table %s: Error: %s (%d)", table[n], mysql_error(&mysql), mysql_errno(&mysql));
            return 0;
        }
    }
    return 1;
}

// start connection to database and initialise database if needed
int init_database(void) {
    char buf[1024];

    // init database client
    if (!mysql_init(&mysql)) {
        elog("Failed to initialise database: Error: %s", mysql_error(&mysql));
        return 0;
    }

    // try to login as root with our password
    if (!mysql_real_connect(&mysql, config_data.dbhost, config_data.dbuser, config_data.dbpass, config_data.dbname, 0, NULL, 0)) {
        xlog("Connect to database failed.");
        return 0;
    } else {
        xlog("Login to database as root OK");
    }

    // sweep database, remove all players marked as online here. we're just starting, there shouldnt be any...
    snprintf(buf, sizeof(buf), "update chars set current_area=0,current_mirror=0 where current_area=%d and current_mirror=%d", areaID, areaM);
    if (mysql_query(&mysql, buf)) {
        elog("Could not sweep database: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    xlog("sweep_database: removed %lld characters", mysql_affected_rows(&mysql));

    snprintf(buf, sizeof(buf), "update depot set area=-1,mirror=-1,cID=-1 where area=%d and mirror=%d", areaID, areaM);
    if (mysql_query(&mysql, buf)) {
        elog("Could not sweep database(2): Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    xlog("sweep_database: removed %lld depots", mysql_affected_rows(&mysql));

    // Hell came after the databases that are in use: without its row nobody could be sent there
    if (areaID == HELL_AREA) {
        snprintf(buf, sizeof(buf), "insert ignore into area (ID,mirror,name) select %d,%d,if(%d=1,'Hell Pents','Hell Pents %d') from dual where not exists (select 1 from area where ID=%d and mirror=%d)", areaID, areaM, areaM, areaM, areaID, areaM);
        if (mysql_query(&mysql, buf)) {
            elog("Could not add Hell to the areas: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
            return 0;
        }
    }

    snprintf(buf, sizeof(buf), "update area set players=0 where ID=%d and mirror=%d", areaID, areaM);
    if (mysql_query(&mysql, buf)) {
        elog("Could not reset area online count: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }

    // saves carry their format version (save.h); add the column to older databases
    if (mysql_query(&mysql, "alter table chars add column if not exists save_version int not null default 1")) {
        elog("Could not add chars.save_version: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    // items from decayed player bodies, waiting for their owner (grave_store)
    if (mysql_query(&mysql, GRAVES_TABLE)) {
        elog("Could not create table graves: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    if (mysql_query(&mysql, GRAVES_COLUMNS) || mysql_query(&mysql, GRAVES_KEEP)) { // from before bodies were saved while they lie there
        elog("Could not add the columns of table graves: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    snprintf(buf, sizeof(buf), "update graves set area=0,mirror=0,keep=0 where area=%d and mirror=%d", areaID, areaM);
    if (mysql_query(&mysql, buf)) {
        elog("Could not sweep database(3): Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    if (mysql_affected_rows(&mysql)) xlog("sweep_database: the grave keeper has %lld items from before the crash", mysql_affected_rows(&mysql));
    if (areaID == CLOSED_AREA_TO) { // what the closed area's server would have swept, had it crashed
        static const char *sweep[] = {"update chars set current_area=0,current_mirror=0 where current_area=%d", "update depot set area=-1,mirror=-1,cID=-1 where area=%d", "update graves set area=0,mirror=0,keep=0 where area=%d"};

        for (int n = 0; n < ARRAYSIZE(sweep); n++) {
            snprintf(buf, sizeof(buf), sweep[n], CLOSED_AREA);
            if (mysql_query(&mysql, buf)) elog("Could not sweep closed area %d: Error: %s (%d)", CLOSED_AREA, mysql_error(&mysql), mysql_errno(&mysql));
        }
    }
    if (mysql_query(&mysql, LAST_SAVE_TABLE)) {
        elog("Could not create table last_save: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    if (mysql_query(&mysql, DEPOT_COLUMNS) || mysql_query(&mysql, STASH_TAB_TABLE) || mysql_query(&mysql, DEPOT_OLD_TABLE)) {
        elog("Could not create the tables of the stash: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    if (!need_transactions()) return 0;

    // one-time passes for area pre-connect views (preconnect.c)
    if (mysql_query(&mysql, PRECONNECT_TABLE)) {
        elog("Could not create table preconnect: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    if (mysql_query(&mysql, PRECONNECT_COLUMNS)) { // from before views followed the player
        elog("Could not add the columns of table preconnect: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    // cross-area exits of all areas, for pairing edge exits (preconnect.c)
    if (mysql_query(&mysql, AREA_EXITS_TABLE)) {
        elog("Could not create table area_exits: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    if (mysql_query(&mysql, AREA_EXITS_COLUMNS)) { // from before inland passages said their side
        elog("Could not add the columns of table area_exits: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    // parties, their members and open invitations (party.c)
    if (mysql_query(&mysql, PARTY_TABLE) || mysql_query(&mysql, PARTY_MEMBER_TABLE) || mysql_query(&mysql, PARTY_INVITE_TABLE)) {
        elog("Could not create the party tables: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    // what accounts know of the crafts (craftstore.c)
    if (mysql_query(&mysql, CRAFT_ACCOUNT_TABLE) || mysql_query(&mysql, CRAFT_RECIPE_TABLE)) {
        elog("Could not create the tables of the crafts: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    // items that clans lend to their members (armory.c)
    if (mysql_query(&mysql, ARMORY_TABLE)) {
        elog("Could not create table clan_armory: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    // offers, sales, and what waits to be picked up (market.c)
    for (int n = 0; market_tables[n]; n++) {
        if (mysql_query(&mysql, market_tables[n])) {
            elog("Could not create the market's tables: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
            return 0;
        }
    }

    // we need an up to date arealist before starting
    update_arealist();
    db_read_clubs();

    if (multi) return start_db_thread();
    else return 1;
}

// mysql_real_escape_string() without its connection: the game thread writes its
// queries while the database thread may just be closing and opening that one.
// What it makes is the same with every character set the server uses, in which no
// byte of a longer character looks like one of these.
unsigned long db_escape(char *to, const char *from, unsigned long len) {
    const char *start = to;
    char c;

    for (; len; len--, from++) {
        switch (*from) {
        case 0:
            c = '0';
            break;
        case '\n':
            c = 'n';
            break;
        case '\r':
            c = 'r';
            break;
        case 26:
            c = 'Z';
            break;
        case '\\':
        case '\'':
        case '"':
            c = *from;
            break;
        default:
            *to++ = *from;
            continue;
        }
        *to++ = '\\';
        *to++ = c;
    }
    *to = 0;
    return to - start;
}

#define MAXDRDATA (1024 * 64)

#define COMPRESS_MAGIC 0x84736251

int compress_escape_string(unsigned char *dst, unsigned char *src, int ilen, int *xlen) {
    struct z_stream_s zs;
    int ret, olen, rlen;
    unsigned char buf[ilen * 2 + 64]; // room for the header and an empty block: a character may carry nothing at all
    void *my_zlib_malloc(void *dummy, unsigned int cnt, unsigned int size);
    void my_zlib_free(void *dummy, void *ptr);

    bzero(&zs, sizeof(zs));
    zs.zalloc = my_zlib_malloc;
    zs.zfree = my_zlib_free;

    deflateInit(&zs, 1);
    zs.next_in = src;
    zs.avail_in = ilen;

    zs.next_out = buf + 12;
    zs.avail_out = sizeof(buf) - 12;

    ret = deflate(&zs, Z_SYNC_FLUSH);
    deflateEnd(&zs);

    if (ret != Z_OK) {
        elog("compression failure #1, database");
        return 0;
    }

    if (zs.avail_in) {
        elog("compression failure #2, database");
        return 0;
    }

    olen = (sizeof(buf) - 12) - zs.avail_out;
    *(unsigned int *)(buf + 0) = COMPRESS_MAGIC;
    *(unsigned int *)(buf + 4) = ilen;
    *(unsigned int *)(buf + 8) = olen;

    db_escape((char *)dst, (char *)buf, olen + 12);

    rlen = strlen(dst);

    if (xlen) *xlen = olen + 12;

    return rlen;
}

int uncompress_string(unsigned char *dst, unsigned char *src, int maxout) {
    struct z_stream_s zs;
    int ret, size;
    void *my_zlib_malloc(void *dummy, unsigned int cnt, unsigned int siz);
    void my_zlib_free(void *dummy, void *ptr);

    bzero(&zs, sizeof(zs));
    zs.zalloc = my_zlib_malloc;
    zs.zfree = my_zlib_free;

    inflateInit(&zs);

    zs.next_in = src + 12;
    zs.avail_in = *(unsigned int *)(src + 8);

    zs.next_out = dst;
    zs.avail_out = maxout;

    ret = inflate(&zs, Z_SYNC_FLUSH);
    inflateEnd(&zs);
    if (ret != Z_OK) {
        elog("Compression error %d\n", ret);
        return 0;
    }

    size = maxout - zs.avail_out;

    if (zs.avail_in) {
        elog("HELP (%d, want=%d, got=%d)", zs.avail_in, maxout, size);
        btrace("oopsie in uncompress_string()");
    }

    return size;
}

// ----- saving: everything that belongs together in one transaction (exchange.c) -----
//
// The game thread writes a batch, the database thread runs it: all of it or
// nothing. A batch is a list of strings, each with its kind in front.

#define BATCH_GUARD 'g' // "<n> <query>": the query must count n rows, or nothing is written
#define BATCH_QUERY 'q'
#define BATCH_REFUSED 'r' // only when a guard failed
#define BATCH_CHAR 'c' // "<ID>": this character is saved, armory.c may owe him something
#define BATCH_NODE 'n' // "<node> <save>": what is saved here (exchange.c)
#define BATCH_NEEDS 'd' // "<node> <save>": a save this one builds on
#define BATCH_STASH 's' // "<ID>": the queries change the stash of this account, see db_late_stash()
#define BATCH_GIFT 'a' // to the clan's armory, written and read by armory.c
#define BATCH_MARKET 'm' // to or from the market, written and read by market.c

struct text {
    char *buf;
    int len, size;
};

static struct text batch, batch_chars, batch_depots;
static int batch_char_cnt, batch_depot_cnt, batch_leaves;
static unsigned long long batch_nr;
static char refused_why[24]; // the last one

static void text_need(struct text *t, int len) {
    if (t->len + len <= t->size) return;
    t->size = (t->len + len) * 2;
    t->buf = xrealloc(t->buf, t->size, IM_DATABASE);
    if (!t->buf) {
        elog("memory low in text_need!");
        exit(1);
    }
}

static void text_add(struct text *t, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void text_add(struct text *t, const char *format, ...) {
    va_list args;
    int len;

    text_need(t, 1024);
    va_start(args, format);
    len = vsnprintf(t->buf + t->len, 1024, format, args);
    va_end(args);
    if (len >= 1024) elog("text_add: %.40s... is too long", t->buf + t->len);
    t->len += min(len, 1023);
}

static void text_raw(struct text *t, const void *data, int len) {
    text_need(t, len * 2 + 1);
    t->len += db_escape(t->buf + t->len, data, len);
}

static void text_packed(struct text *t, void *data, int len) {
    text_need(t, len * 4 + 256); // compress_escape_string() packs into twice the size, each byte may need two
    t->len += compress_escape_string((unsigned char *)t->buf + t->len, data, len, NULL);
}

static void text_end(struct text *t) {
    text_need(t, 1);
    t->buf[t->len++] = 0;
}

void batch_begin(void) {
    batch.len = batch_chars.len = batch_depots.len = 0;
    batch_char_cnt = batch_depot_cnt = batch_leaves = 0;
}

static void text_stash_tab(struct text *t, const struct stash *st, int nr) {
    struct stash_tab *tab = st->tab[nr];

    text_add(t, "replace into stash_tab (ID,tab,color,save_version,name,items) values (%d,%d,%d,%d,'", st->sID, nr, tab->color, SAVE_VERSION);
    text_raw(t, tab->name, strlen(tab->name));
    text_add(t, "','");
    text_packed(t, tab->itm, sizeof(tab->itm));
    text_add(t, "')");
}

static void text_stash_head(struct text *t, const struct stash *st) {
    text_add(t, "gold=%d,graves=%d,version=%d", st->gold, st->graves, STASH_VERSION);
}

static void batch_has_stash(int sID) {
    text_add(&batch, "%c%d", BATCH_STASH, sID);
    text_end(&batch);
}

// The stash of an account. Not written: bought, which others change
void batch_stash(struct stash *st, int leaves) {
    unsigned long long tabs = st->changed;
    int n, head = st->head;

    st->changed = st->head = 0;
    if (!head && !tabs && !leaves) return;
    batch_has_stash(st->sID);

    if (head || tabs) text_add(&batch_depots, "%s%d", batch_depot_cnt++ ? "," : "", st->sID);
    for (n = 0; n < STASH_TABS; n++) {
        if (!(tabs & 1ull << n) || !st->tab[n]) continue;
        text_add(&batch, "%c", BATCH_QUERY);
        text_stash_tab(&batch, st, n);
        text_end(&batch);
    }
    if (head || leaves) {
        text_add(&batch, "%cupdate depot set ", BATCH_QUERY);
        if (head) text_stash_head(&batch, st);
        if (leaves) text_add(&batch, "%sarea=-1,mirror=-1,cID=-1", head ? "," : "");
        text_add(&batch, " where ID=%d and area=%d and mirror=%d", st->sID, areaID, areaM);
        text_end(&batch);
    }
    if (leaves) {
        text_add(&batch, "%cupdate depot set area=-1,mirror=-1,cID=-1 where ID=%d and area=%d and mirror=%d", BATCH_REFUSED, st->sID, areaID, areaM);
        text_end(&batch);
    }
}

// The same in the database thread, for a stash that was just read
int trx_stash(const struct stash *st) {
    static struct text t;
    int n, ret = TRX_OK;

    for (n = 0; n < STASH_TABS && ret == TRX_OK; n++) {
        if (!(st->changed & 1ull << n) || !st->tab[n]) continue;
        t.len = 0;
        text_stash_tab(&t, st, n);
        text_end(&t);
        ret = trx_query(t.buf);
    }
    if (ret != TRX_OK) return ret;
    t.len = 0;
    text_add(&t, "update depot set ");
    text_stash_head(&t, st);
    text_add(&t, " where ID=%d", st->sID);
    text_end(&t);
    return trx_query(t.buf);
}

// character cn with his items and data. area: 0 he stays, else he leaves for it.
void batch_char(int cn, int area) {
    static unsigned char idata[sizeof(struct item) * (INVENTORYSIZE + 1)], ddata[MAXDRDATA];
    int n, in, ilen = 0, dlen = 0;
    struct item *itmp = (void *)(idata);
    struct data *dat;

    for (n = 0; n < INVENTORYSIZE; n++) {
        if ((in = ch[cn].item[n])) {
            *itmp = it[in];
            ilen += sizeof(struct item);
            if (IDR_ISSPELL(itmp->driver)) { // make drdata contain the remaining duration
                *(int *)(itmp->drdata) -= ticker;
                *(int *)(itmp->drdata + 4) -= ticker;
            }
            itmp++;
        }
    }

    if ((in = ch[cn].citem)) {
        *itmp++ = it[in];
        ilen += sizeof(struct item);
    }

    // drdata aka ppd
    for (dat = ch[cn].dat; dat; dat = dat->next) {
        if (!(dat->ID & PERSISTENT_PLAYER_DATA)) continue;
        if (dlen + 8 + dat->size > (int)sizeof(ddata)) { // all blocks we know of fit, so this is a bug
            elog("save_char: no room for data block %X (%d bytes) of %s", dat->ID, dat->size, ch[cn].name);
            continue;
        }

        *(unsigned int *)(ddata + dlen) = dat->ID;
        dlen += 4;
        *(unsigned int *)(ddata + dlen) = dat->size;
        dlen += 4;
        memcpy(ddata + dlen, dat->data, dat->size);
        dlen += dat->size;
    }

    text_add(&batch_chars, "%s%d", batch_char_cnt++ ? "," : "", ch[cn].ID);

    text_add(&batch, "%cupdate chars set chr='", BATCH_QUERY);
    text_raw(&batch, ch + cn, sizeof(struct character));
    text_add(&batch, "',item='");
    text_packed(&batch, idata, ilen);
    text_add(&batch, "',ppd='");
    text_packed(&batch, ddata, dlen);
    text_add(&batch, "',save_version=%d,", SAVE_VERSION);
    if (area) text_add(&batch, "current_area=0,current_mirror=0,allowed_area=%d,logout_time=%d,", area, time_now);
    text_add(&batch, "class=%u,clan=%d,clan_rank=%d,clan_serial=%d,experience=%d,mirror=%d where ID=%d and current_area=%d and current_mirror=%d",
             (unsigned int)(ch[cn].flags & 0x0fffffff),
             ch[cn].clan,
             ch[cn].clan_rank,
             ch[cn].clan_serial,
             max(ch[cn].exp, ch[cn].exp_used),
             ch[cn].mirror,
             ch[cn].ID,
             areaID,
             areaM);
    text_end(&batch);

    text_add(&batch, "%c%d", BATCH_CHAR, ch[cn].ID);
    text_end(&batch);
    craft_save(cn);

    if (area) {
        // he can't stay online in an area he left; he comes back as he was last saved
        text_add(&batch, "%cupdate chars set current_area=0,current_mirror=0 where ID=%d and current_area=%d and current_mirror=%d", BATCH_REFUSED, ch[cn].ID, areaID, areaM);
        text_end(&batch);
        batch_leaves = 1;
        exit_char_cnt++;
    } else save_char_cnt++;
}

// The number of what lies in a body or goes to the grave keeper. Never used twice, also
// not after a restart: a save that waits must not meet somebody else's things.
unsigned long long batch_number(void) {
    static unsigned long long nr;

    if (!nr) nr = (unsigned long long)time(NULL) << 20;
    return ++nr;
}

// Things of character cID that lie in a body or are on their way to the grave keeper. keep: the
// batch_number() they are known by until batch_bury(). Returns 1 if any were written.
int batch_things(unsigned long long keep, int cID, const int *item, int cnt, int stored) {
    struct item tmp;
    int n, written = 0;

    if (stored) {
        text_add(&batch, "%cdelete from graves where area=%d and mirror=%d and keep=%llu", BATCH_QUERY, areaID, areaM, keep);
        text_end(&batch);
    }
    for (n = 0; n < cnt; n++) {
        tmp = it[item[n]];
        if (IDR_DONTSAVE(tmp.driver) || (tmp.flags & IF_LABITEM) || tmp.armory) continue; // never kept, as at login; the clan has its item anyway

        tmp.x = tmp.y = tmp.carried = tmp.contained = 0;
        tmp.flags &= ~IF_VOID;
        text_add(&batch, "%cinsert into graves (cID,created,save_version,area,mirror,keep,item) values (%d,%d,%d,%d,%d,%llu,'", BATCH_QUERY, cID, time_now, SAVE_VERSION, areaID, areaM, keep);
        text_raw(&batch, &tmp, sizeof(tmp));
        text_add(&batch, "')");
        text_end(&batch);
        written++;
    }
    return written > 0;
}

// The grave keeper has them now, deliver_graves() brings them at the next login
#define BURY "update graves set area=0,mirror=0,keep=0 where area=%d and mirror=%d and keep=%llu"
void batch_bury(unsigned long long keep, int refused) {
    text_add(&batch, "%c" BURY, refused ? BATCH_REFUSED : BATCH_QUERY, areaID, areaM, keep);
    text_end(&batch);
}

// The same whether what it waits for was written or refused
static void release(const char *format, int a, int b, unsigned long long c) {
    const char kind[] = {BATCH_QUERY, BATCH_REFUSED};
    int n;

    for (n = 0; n < ARRAYSIZE(kind); n++) {
        text_add(&batch, "%c", kind[n]);
        text_add(&batch, format, a, b, c);
        text_end(&batch);
    }
}

void batch_release_char(int cn) {
    xlog("release char %s (%d, ID=%d)", ch[cn].name, cn, ch[cn].ID);
    release("update chars set current_area=0,current_mirror=0 where current_area=%d and current_mirror=%d and ID=%llu", areaID, areaM, ch[cn].ID);
}

void batch_release_stash(int sID) {
    batch_has_stash(sID);
    release("update depot set area=-1,mirror=-1,cID=-1 where area=%d and mirror=%d and ID=%llu", areaID, areaM, sID);
}

void batch_release_things(unsigned long long keep) {
    release(BURY, areaID, areaM, keep);
}

void batch_node(int node, int save) {
    text_add(&batch, "%c%d %d", BATCH_NODE, node, save);
    text_end(&batch);
}

void batch_needs(int node, int save) {
    text_add(&batch, "%c%d %d", BATCH_NEEDS, node, save);
    text_end(&batch);
}

int batch_empty(void) { return !batch.len; }

void batch_clan(int cnr) {
    extern struct clan clan[];
    extern int this_clan_changed[];

    this_clan_changed[cnr] = 0;
    text_add(&batch, "%cupdate clans set data='", BATCH_QUERY);
    text_raw(&batch, &clan[cnr], sizeof(struct clan));
    text_add(&batch, "' where ID=%d", cnr);
    text_end(&batch);
}

void batch_club(int cnr) {
    char ename[2 * sizeof(club[0].name) + 1];

    text_add(&batch, "%cupdate clubs set name='%s', paid=%d, money=%d, serial=%d where ID=%d", BATCH_QUERY, sql_esc(ename, sizeof(ename), club[cnr].name), club[cnr].paid, club[cnr].money, club[cnr].serial, cnr);
    text_end(&batch);
}

static void batch_step(char kind, const char *text) {
    text_need(&batch, strlen(text) + 2);
    batch.buf[batch.len++] = kind;
    memcpy(batch.buf + batch.len, text, strlen(text) + 1);
    batch.len += strlen(text) + 1;
}

void batch_query(const char *query) { batch_step(BATCH_QUERY, query); } // one more for the transaction that is being put together
void batch_gift(const char *gift) { batch_step(BATCH_GIFT, gift); }
void batch_market(const char *step) { batch_step(BATCH_MARKET, step); }

static int add_batch(char *text);
extern int used_queries;

static struct {
    int groups, chars, bytes;
} saves; // since the last line of telemetry
static volatile unsigned int save_usec; // of the database thread, all in all

int database_waits(void) { return used_queries; }

void tel_saves(int oldest) {
    static unsigned int told;
    unsigned int now = save_usec;

    if (saves.groups || oldest) tel("saves", "groups=%d chars=%d kb=%d db_ms=%.1f oldest_s=%d", saves.groups, saves.chars, saves.bytes / 1024, (now - told) / 1000.0, oldest);
    bzero(&saves, sizeof(saves));
    told = now;
}

int batch_end(void) {
    char head[256], *text, *p;
    int size;

    if (!batch.len) return 1; // nothing changed

    // The guards lock their rows, characters first, so nobody else can come between.
    size = batch.len + batch_chars.len + batch_depots.len + 1024;
    if (!(text = p = xmalloc(size, IM_QUERY))) return 0;
    if (batch_char_cnt) {
        text_end(&batch_chars);
        p += sprintf(p, "%c%d select ID from chars where current_area=%d and current_mirror=%d and ID in (%s) order by ID for update", BATCH_GUARD, batch_char_cnt, areaID, areaM, batch_chars.buf) + 1;
    }
    if (batch_depot_cnt) {
        text_end(&batch_depots);
        p += sprintf(p, "%c%d select ID from depot where area=%d and mirror=%d and ID in (%s) order by ID for update", BATCH_GUARD, batch_depot_cnt, areaID, areaM, batch_depots.buf) + 1;
    }
    memcpy(p, batch.buf, batch.len);
    p += batch.len;

    // tells after a lost connection whether the commit was the last thing that worked
    if (!batch_nr) batch_nr = (unsigned long long)time(NULL) << 24;
    snprintf(head, sizeof(head), "%creplace into last_save (area,mirror,nr) values (%d,%d,%llu)", BATCH_QUERY, areaID, areaM, ++batch_nr);
    strcpy(p, head);
    p += strlen(p) + 1;
    *p = 0;

    saves.groups++;
    saves.chars += batch_char_cnt;
    saves.bytes += p - text;
    add_batch(text);
    if (batch_leaves) add_query(DT_UPDATEGLOBAL, "", "update_global", 0);
    return 1;
}

static int lost_connection(void) {
    int err = mysql_errno(&mysql);

    return err >= CR_MIN_ERROR && err <= CR_MAX_ERROR;
}

static void reconnect(void) {
    elog("lost connection to server: %s", mysql_error(&mysql));
    mysql_close(&mysql);
    sleep(1);
    mysql_real_connect(&mysql, config_data.dbhost, config_data.dbuser, config_data.dbpass, config_data.dbname, 0, NULL, 0);
}

static int again(int err) {
    return (err >= CR_MIN_ERROR && err <= CR_MAX_ERROR) || err == ER_LOCK_DEADLOCK || err == ER_LOCK_WAIT_TIMEOUT;
}

// One step of a transaction. After a lost connection the whole of it must be repeated, not the last query.
int trx_query(const char *query) {
    int err;

    query_cnt++;
    if (!mysql_query(&mysql, query)) return TRX_OK;
    err = mysql_errno(&mysql);
    if (again(err)) return TRX_AGAIN;

    snprintf(refused_why, sizeof(refused_why), "error%d", err);
    elog("save: %.60s: Error: %s (%d)", query, mysql_error(&mysql), err);
    return TRX_FAILED;
}

// What the last step found. A select that locks can also end in a deadlock here,
// while its rows are sent.
int trx_result(MYSQL_RES **result) {
    int err;

    if ((*result = mysql_store_result_cnt(&mysql))) return TRX_OK;
    db_store--;
    err = mysql_errno(&mysql);
    if (again(err)) return TRX_AGAIN;

    snprintf(refused_why, sizeof(refused_why), "error%d", err);
    elog("save: no result: Error: %s (%d)", mysql_error(&mysql), err);
    return TRX_FAILED;
}

// nothing of a save was written: somebody has to look at this
static void tel_refused(const char *text) {
    char ids[200] = "";
    const char *p;
    int len = 0, chars = 0, leaving = 0, gifts = 0, market = 0;

    for (p = text; *p; p += strlen(p) + 1) {
        if (*p == BATCH_CHAR) {
            if (len < (int)sizeof(ids) - 12) len += sprintf(ids + len, "%s%s", chars ? "," : "", p + 1);
            chars++;
        } else if (*p == BATCH_GIFT) gifts++;
        else if (*p == BATCH_MARKET) market++;
        else if (*p == BATCH_REFUSED && !strncmp(p + 1, "update chars", 12)) leaving++;
    }
    tel("saverefused", "why=%s chars=%d ids=%s leaving=%d gifts=%d market=%d", refused_why, chars, chars ? ids : "-", leaving, gifts, market);
}

static int trx_guard(const char *text) {
    MYSQL_RES *result;
    int want = atoi(text), got, ret;

    if ((ret = trx_query(strchr(text, ' ') + 1)) != TRX_OK) return ret;
    if ((ret = trx_result(&result)) != TRX_OK) return ret;
    got = mysql_num_rows(result);
    mysql_free_result_cnt(result);
    if (got == want) return TRX_OK;

    snprintf(refused_why, sizeof(refused_why), "%s", strstr(text, "from depot") ? "depot" : "chars");
    elog("save refused, %d of %d rows are ours: %.200s", got, want, text);
    return TRX_REFUSED;
}

// did the commit whose answer was lost come through? 1 yes, 0 no, -1 can't tell yet
static int was_committed(const char *last) {
    MYSQL_RES *result;
    char query[128];
    int cnt;

    snprintf(query, sizeof(query), "select nr from last_save where area=%d and mirror=%d and nr=%s", areaID, areaM, last);
    if (mysql_query(&mysql, query) || !(result = mysql_store_result_cnt(&mysql))) return -1;
    cnt = mysql_num_rows(result);
    mysql_free_result_cnt(result);
    return cnt > 0;
}

static int trx_run(const char *text) {
    const char *p;
    int ret;

    market_trx_start();
    if ((ret = trx_query("start transaction")) != TRX_OK) return ret;
    for (p = text; *p; p += strlen(p) + 1) {
        if (*p == BATCH_GUARD) ret = trx_guard(p + 1);
        else if (*p == BATCH_QUERY) ret = trx_query(p + 1);
        else if (*p == BATCH_MARKET) ret = market_trx_step(p + 1);
        else if (*p == BATCH_GIFT) ret = armory_trx_gift(p + 1);
        if (ret != TRX_OK) return ret;
    }
    return TRX_OK;
}

int db_transaction(int (*work)(void *), void *arg) {
    int ret;

    while (1) {
        if ((ret = trx_query("start transaction")) == TRX_OK) ret = work(arg);
        if (ret == TRX_OK) {
            if (!mysql_query(&mysql, "commit")) return TRX_OK;
            ret = TRX_AGAIN;
        }
        if (lost_connection()) {
            reconnect(); // which rolls back
            continue;
        }
        mysql_query(&mysql, "rollback");
        if (ret != TRX_AGAIN) return ret;
    }
}

// Saves that were refused: the database has none of them, and must not get what
// builds on them, or a part of an exchange would be written and the rest not
#define MAXREFUSED 4096
static struct {
    int node, from, to;
} refused[MAXREFUSED]; // the latest ones, those in a row together
static int refused_cnt;

static int builds_on_refused(const char *text) {
    const char *p;
    int n, node, save;

    for (p = text; refused_cnt && *p; p += strlen(p) + 1) {
        if (*p != BATCH_NEEDS || sscanf(p + 1, "%d %d", &node, &save) != 2) continue;
        for (n = 0; n < refused_cnt && n < MAXREFUSED; n++) {
            if (refused[n].node != node || save < refused[n].from || save > refused[n].to) continue;
            snprintf(refused_why, sizeof(refused_why), "earlier");
            return 1;
        }
    }
    return 0;
}

static void remember_refused(const char *text) {
    struct text nodes = {NULL, 0, 0};
    const char *p;
    int n, node, save;

    for (p = text; *p; p += strlen(p) + 1) {
        if (*p != BATCH_NODE || sscanf(p + 1, "%d %d", &node, &save) != 2) continue;
        for (n = 0; n < refused_cnt && n < MAXREFUSED && (refused[n].node != node || refused[n].to != save - 1); n++);
        if (n < refused_cnt && n < MAXREFUSED) refused[n].to = save;
        else {
            n = refused_cnt++ % MAXREFUSED;
            refused[n].node = node;
            refused[n].from = refused[n].to = save;
        }
        text_add(&nodes, "%d %d,", node, save);
    }
    if (!nodes.len) return;
    exchange_refused(nodes.buf);
    xfree(nodes.buf);
}

// One try. Everything of it is written, or nothing
static int transact(const char *text) {
    const char *p, *last = NULL;
    char nr[24] = "";
    int ret, done, err;

    for (p = text; *p; p += strlen(p) + 1)
        if (*p == BATCH_QUERY) last = p;
    if (last && !strncmp(last + 1, "replace into last_save", 22) && (last = strrchr(last, ','))) snprintf(nr, sizeof(nr), "%.*s", (int)strcspn(last + 1, ")"), last + 1);

    while (1) {
        ret = trx_run(text);
        if (ret == TRX_OK) {
            if (!mysql_query(&mysql, "commit")) return TRX_OK;
            err = mysql_errno(&mysql);
            ret = again(err) ? TRX_AGAIN : TRX_FAILED;
            snprintf(refused_why, sizeof(refused_why), "error%d", err);
            if (*nr && (ret == TRX_FAILED || lost_connection())) { // it may have come through all the same
                if (!lost_connection()) elog("save: commit: Error: %s (%d)", mysql_error(&mysql), err);
                while (1) {
                    if (lost_connection()) reconnect();
                    else mysql_query(&mysql, "rollback");
                    if ((done = was_committed(nr)) >= 0) break;
                    sleep(1);
                }
                if (done) return TRX_OK;
                if (ret == TRX_FAILED) return ret;
                continue;
            }
        }
        if (ret == TRX_AGAIN && lost_connection()) { // no query, no news: the error may be an old one
            reconnect(); // which rolls back
            continue;
        }
        mysql_query(&mysql, "rollback");
        if (ret != TRX_AGAIN) return ret;
    }
}

// Saves the database couldn't do. They wait here, in their order, and with them
// whatever builds on them. Everybody else's go on. Database thread only.
#define LATE_PAUSE 30 // seconds between two tries, at most
#define LATE_QUIT 20 // how long the last tries go on when the server shuts down
#define LATE_ALARM 180 // seconds until staff is told, and between two such calls
static struct late {
    struct late *next;
    char *text;
    int *node, nodes, *need, needs; // pairs: number and save
    int nr; // for staff
    int tries;
    time_t since, due;
    char why[40];
} *late;
static pthread_mutex_t late_mutex = PTHREAD_MUTEX_INITIALIZER; // the database thread changes the list with it, the game reads with it

static int pairs(const char *text, char kind, int **to) {
    const char *p;
    int cnt = 0, n = 0;

    for (p = text; *p; p += strlen(p) + 1) cnt += *p == kind;
    if (!cnt) return 0;
    if (!(*to = xmalloc(sizeof(int) * 2 * cnt, IM_DATABASE))) return 0;
    for (p = text; *p; p += strlen(p) + 1)
        if (*p == kind && sscanf(p + 1, "%d %d", *to + 2 * n, *to + 2 * n + 1) == 2) n++;
    return n;
}

// the one it builds on that waits before end, or NULL
static const struct late *builds_on_late(const int *need, int needs, const struct late *end) {
    const struct late *l;
    int n, m;

    for (l = late; l && l != end; l = l->next)
        for (n = 0; n < needs; n++)
            for (m = 0; m < l->nodes; m++)
                if (l->node[2 * m] == need[2 * n] && l->node[2 * m + 1] == need[2 * n + 1]) return l;
    return NULL;
}

int db_any_late(void) { return late != NULL; }

int db_late_stash(int sID) {
    const struct late *l;
    const char *p;

    for (l = late; l; l = l->next)
        for (p = l->text; *p; p += strlen(p) + 1)
            if (*p == BATCH_STASH && atoi(p + 1) == sID) return 1;
    return 0;
}

// the characters in it
static const char *late_ids(const struct late *l) {
    static __thread char ids[200];
    const char *p;
    int len = 0;

    strcpy(ids, "-");
    for (p = l->text; *p; p += strlen(p) + 1)
        if (*p == BATCH_CHAR && len < (int)sizeof(ids) - 12) len += sprintf(ids + len, "%s%s", len ? "," : "", p + 1);
    return ids;
}

static void tell_late(const struct late *l, const char *what) {
    const char *ids = late_ids(l);
    int waiting = 0;
    const struct late *w;

    for (w = late; w; w = w->next) waiting++;
    elog("SAVE %s: number %d, %s, characters %s, %d tries in %d s, %d saves wait", what, l->nr, l->why, ids, l->tries, (int)(time(NULL) - l->since), waiting);
    tel("savelate", "what=%s why=%s ids=%s tries=%d secs=%d waiting=%d", what, l->why, ids, l->tries, (int)(time(NULL) - l->since), waiting);
}

static void keep_late(char *text, int tries, time_t since) {
    static int nr;
    struct late *l = xcalloc(sizeof(*l), IM_DATABASE), **end;

    if (!l) {
        elog("memory low in keep_late!");
        exit(1); // as in a crash, everybody is back at his last save
    }
    l->text = text;
    l->nodes = pairs(text, BATCH_NODE, &l->node);
    l->needs = pairs(text, BATCH_NEEDS, &l->need);
    l->nr = ++nr;
    l->tries = tries;
    l->since = since;
    l->due = time(NULL);
    if (tries) {
        l->due++;
        strcpy(l->why, refused_why);
    } else strcpy(l->why, "earlier");
    pthread_mutex_lock(&late_mutex);
    for (end = &late; *end; end = &(*end)->next);
    *end = l;
    pthread_mutex_unlock(&late_mutex);
    exchange_late(l->node, l->nodes, 1);
    if (tries) tell_late(l, "FAILED");
}

static void run_batch(char *text, time_t since);

static void gifts_done(const char *text, int ok) {
    const char *p;

    for (p = text; *p; p += strlen(p) + 1)
        if (*p == BATCH_GIFT) armory_gift_done(p + 1, ok);
}

static void nodes_written(const char *text) {
    const char *p;
    int node, save;

    for (p = text; *p; p += strlen(p) + 1)
        if (*p == BATCH_NODE && sscanf(p + 1, "%d %d", &node, &save) == 2) exchange_written(node, save);
}

// nothing of it is written, now or later
static void refuse(const char *text) {
    const char *p;
    char *then;
    int len = 0;

    gifts_done(text, 0);
    for (p = text; *p && *p != BATCH_NODE; p += strlen(p) + 1);
    if (*p) tel_refused(text);
    remember_refused(text);

    // what has to be done instead, in a transaction too: it may fail like any other
    for (p = text; *p; p += strlen(p) + 1)
        if (*p == BATCH_REFUSED) len += strlen(p) + 1;
    if (!len) return;
    for (p = text; *p; p += strlen(p) + 1)
        if (*p == BATCH_STASH) len += strlen(p) + 1;
    if (!(then = xmalloc(len + 1, IM_QUERY))) return;
    for (len = 0, p = text; *p; p += strlen(p) + 1) {
        if (*p != BATCH_REFUSED && *p != BATCH_STASH) continue;
        strcpy(then + len, p);
        if (*p == BATCH_REFUSED) then[len] = BATCH_QUERY;
        len += strlen(p) + 1;
    }
    then[len] = 0;
    run_batch(then, time(NULL));
}

// 1: it is over, written or refused. 0: try again later
static int try_batch(const char *text) {
    int ret;

    strcpy(refused_why, "other");
    ret = builds_on_refused(text) ? TRX_REFUSED : transact(text);
    market_trx_end(ret == TRX_OK); // of what is refused nothing happened: they go back to before they offered, paid or picked up
    if (ret == TRX_FAILED) return 0;
    if (ret == TRX_OK) {
        gifts_done(text, 1);
        nodes_written(text);
    } else refuse(text);
    return 1;
}

// called from the database thread. The text is its own from now on
static void run_batch(char *text, time_t since) {
    unsigned long long start = timel(), diff;
    int *need = NULL, needs, waits = 0;

    if (late) { // also if it will be refused: its rows must not be free while an older save of them waits
        needs = pairs(text, BATCH_NEEDS, &need);
        waits = builds_on_late(need, needs, NULL) != NULL;
        if (need) xfree(need);
    }
    if (waits) keep_late(text, 0, since);
    else if (try_batch(text)) xfree(text);
    else keep_late(text, 1, since);

    diff = timel() - start;
    query_time += diff;
    save_usec += diff;
    if (diff > 10000000) {
        query_long++;
        query_long_time += diff;
        if (diff > query_long_max) query_long_max = diff;
    }
}

// It is out of the list already
static void free_late(struct late *l) {
    exchange_late(l->node, l->nodes, 0);
    xfree(l->text);
    if (l->node) xfree(l->node);
    if (l->need) xfree(l->need);
    xfree(l);
}

// Gives up save nr of the list, as if the database had refused it
static void db_late(int cnID, int nr) {
    const struct late *first;
    struct late **at, *l;

    for (at = &late; (l = *at) && l->nr != nr; at = &l->next);
    if (!l) {
        tell_chat(0, cnID, 1, "No save with number %d waits in area %d.", nr, areaID);
        return;
    }
    if ((first = builds_on_late(l->need, l->needs, l))) {
        tell_chat(0, cnID, 1, "Number %d waits behind number %d. Give up that one first.", nr, first->nr);
        return;
    }
    if (!l->nodes) {
        tell_chat(0, cnID, 1, "Number %d only frees the rows of somebody who was sent out. He can't come back without it.", nr);
        return;
    }
    pthread_mutex_lock(&late_mutex);
    *at = l->next;
    pthread_mutex_unlock(&late_mutex);
    tell_late(l, "GIVENUP");
    strcpy(refused_why, "givenup");
    refuse(l->text);
    tell_chat(0, cnID, 1, "Number %d is given up. Characters %s go back to their last save, and so does whoever shared something with them since.", nr, late_ids(l));
    free_late(l);
}

static void retry_late(void) {
    struct late **at, *l, *w;
    time_t now = time(NULL);
    static time_t told;

    for (at = &late; (l = *at);) {
        if (builds_on_late(l->need, l->needs, l) || (now < l->due && !builds_on_refused(l->text))) {
            at = &l->next;
            continue;
        }
        l->tries++;
        if (!try_batch(l->text)) {
            pthread_mutex_lock(&late_mutex);
            strcpy(l->why, refused_why);
            pthread_mutex_unlock(&late_mutex);
            l->due = now + min(LATE_PAUSE, 1 << min(l->tries, 10));
            at = &l->next;
            continue;
        }
        pthread_mutex_lock(&late_mutex);
        *at = l->next;
        pthread_mutex_unlock(&late_mutex);
        if (l->tries > 1) tell_late(l, "OVER");
        for (w = late; w; w = w->next) // the others with the same trouble needn't wait any longer
            if (!strcmp(w->why, l->why)) w->due = 0;
        free_late(l);
    }
    if (late && now >= told + 10) {
        told = now;
        tell_late(late, "WAITS");
    }
}

// What the save migrations do with items, for tables with items only
void convert_old_item(struct item *in, int version) {
    if (version < 3) weaponrule_convert(in);
    earrings_convert(in);
    weaponrule_handless(in);
}

// save character cn to database, with everybody he shared something with
// will mark cn as logged out if area is not zero
int save_char(int cn, int area) { return exchange_save(cn, area); }

void exit_database(void) {
    if (multi) wait_db_thread(); // wait for background thread to write back data still in buffers
    else tick_login(); // write back data still in buffers

    mysql_close(&mysql);
}

void area_alive(int godown) {
    char buf[256];
    static int last_time = 0;
    static unsigned long long last_transfer = 0;
    unsigned long long diff;
    int bps = 0, tdiff;
    extern int mmem_usage, last_error;

    if (last_time) {
        diff = sent_bytes_raw + rec_bytes_raw - last_transfer;
        tdiff = time_now - last_time;
        if (tdiff) bps = diff / tdiff;
    }
    last_time = time_now;
    last_transfer = sent_bytes_raw + rec_bytes_raw;

    if (!godown) {
        snprintf(buf, sizeof(buf), "update area set alive_time=%d,idle=%d,players=%d,server=%u,port=%d,bps=%d,mem_usage=%d,last_error=%d where ID=%d and mirror=%d",
                 time_now,
                 server_idle,
                 online,
                 serverID,
                 server_port,
                 bps,
                 mmem_usage,
                 last_error,
                 areaID,
                 areaM);
    } else {
        snprintf(buf, sizeof(buf), "update area set alive_time=0,idle=0,players=0,server=0,port=0,bps=0,mem_usage=0,last_error=0 where ID=%d and mirror=%d",
                 areaID,
                 areaM);
    }

    if (!add_query(DT_QUERY, buf, "area_alive", 0)) {
        elog("Could not add query to update area_alive");
    }
    save_area_cnt++;
}

void call_area_load(void) {
    if (!add_query(DT_AREA, NULL, "area load", 0)) {
        elog("Could note add query to load area");
    }
}

void call_check_task(void) {
    if (!add_query(DT_CHECK_TASK, NULL, "check task", 0)) {
        elog("Could note add query to check task");
    }
}

void call_stat_update(void) {
    if (!add_query(DT_STAT_UPDATE, NULL, "stat update", 0)) {
        elog("Could note add query for stat update");
    }
}

void log_dc(int cn) {
    char buf[80];

    if (!(ch[cn].flags & CF_PLAYER)) {
        elog("log_dc called for non-player %d (%s)", cn, ch[cn].name);
        return;
    }

    snprintf(buf, sizeof(buf), "update chars set logout_time=%d where ID=%d", time_now, ch[cn].ID);
    add_query(DT_QUERY, buf, "log_dc", 0);
}

// Escape text for use inside '...' in an SQL statement. dst gets at most
// dstsize - 1 characters; src is cut short if its escaped form would not fit.
char *sql_esc(char *dst, size_t dstsize, const char *src) {
    size_t len = strlen(src);

    if (dstsize == 0) return dst;
    if (len > (dstsize - 1) / 2) len = (dstsize - 1) / 2;
    db_escape(dst, src, len);
    return dst;
}

int add_task(void *task, int len) {
    char buf[len * 4 + 256];
    char data[len * 4];

    db_escape(data, task, len);

    snprintf(buf, sizeof(buf), "insert into task values(0,'%s')", data);

    if (!add_query(DT_QUERY, buf, "add_task", 0)) {
        elog("Failed to add task");
        return 0;
    }
    return 1;
}

int db_preconnect(char *opt1, char *opt2) {
    return add_query(DT_PRECONNECT, opt1, opt2, 0);
}

int db_party(char *opt1, char *opt2) {
    return add_query(DT_PARTY, opt1, opt2, 0);
}

int db_armory(char *opt1, char *opt2) {
    return add_query(DT_ARMORY, opt1, opt2, 0);
}

int db_market(char *opt1, char *opt2) {
    return add_query(DT_MARKET, opt1, opt2, 0);
}

int db_stash(char *opt1, char *opt2) {
    return add_query(DT_STASH, opt1, opt2, 0);
}

int db_craft(char *account) {
    return add_query(DT_CRAFT, account, "craft", 0);
}

int change_area(int cn, int area, int x, int y) {
    int server, port, nr;

    if (!get_area(area, ch[cn].mirror, &server, &port)) return 0;

    preconnect_depart(cn, area, x, y, server, port); // Astonia 4: tell the client if this is the exit it was hinted

    ch[cn].tmpx = x;
    ch[cn].tmpy = y;
    ch[cn].tmpa = area;
    ch[cn].flags |= CF_AREACHANGE;
    if (ch[cn].flags & CF_SEAMCROSS) regen_carry(cn); // Astonia 4: nothing starts afresh at a border you walk over

    kick_char(cn);

    nr = ch[cn].player;

    if (nr) player_to_server(nr, server, port);

    return 1;
}

int dlog(int cn, int in, char *format, ...) {
    char tbuf[1024], pbuf[80], xbuf[1024] = {""}, ibuf[1024] = {""};
    va_list args;
    unsigned long long prof;
    int nr, addr;

    prof = prof_start(25);

    va_start(args, format);
    vsnprintf(tbuf, 1020, format, args);
    va_end(args);

    if (cn) {
        if ((ch[cn].flags & CF_PLAYER) && (nr = ch[cn].player) && (addr = get_player_addr(nr))) snprintf(pbuf, sizeof(pbuf), ",IP=%u.%u.%u.%u", (addr >> 0) & 255, (addr >> 8) & 255, (addr >> 16) & 255, (addr >> 24) & 255);
        else pbuf[0] = 0;
        snprintf(ibuf, sizeof(ibuf), " [name=%s,level=%d,saves=%d,hp=%d,end=%d,mana=%d,exp=%d,gold=%d,pos=%d,%d%s]",
                 ch[cn].name,
                 ch[cn].level,
                 ch[cn].saves,
                 ch[cn].hp / POWERSCALE,
                 ch[cn].endurance / POWERSCALE,
                 ch[cn].mana / POWERSCALE,
                 ch[cn].exp,
                 ch[cn].gold,
                 ch[cn].x,
                 ch[cn].y,
                 pbuf);
    }
    if (in) {
        snprintf(xbuf, sizeof(xbuf), " [name=%s, desc=%s, value=%d, sprite=%d, driver=%d, ID=%X, mods=(%d:%d, %d:%d, %d:%d, %d:%d, %d:%d), complex=%d, quality=%d]",
                 it[in].name,
                 it[in].description,
                 it[in].value,
                 it[in].sprite,
                 it[in].driver,
                 it[in].ID,
                 it[in].mod_index[0], it[in].mod_value[0],
                 it[in].mod_index[1], it[in].mod_value[1],
                 it[in].mod_index[2], it[in].mod_value[2],
                 it[in].mod_index[3], it[in].mod_value[3],
                 it[in].mod_index[4], it[in].mod_value[4],
                 it[in].complexity,
                 it[in].quality);
    }
    ilog("sID=%d: %s%s%s", cn ? ch[cn].sID : 0, tbuf, ibuf, xbuf);

    prof_stop(25, prof);

    return 1;
}
int add_note(int sID, int kind, char *desc, ...) {
    va_list args;
    char buf[1024], ebuf[2048], buf2[2048 + 256];

    va_start(args, desc);
    vsnprintf(buf, 900, desc, args);
    va_end(args);

    snprintf(buf2, sizeof(buf2), "insert into sub_note values(0,%d,%d,%d,'%s')", sID, kind, time_now, sql_esc(ebuf, sizeof(ebuf), buf));
    return add_query(DT_QUERY, buf2, "add_note", 0);
}

int add_clanlog(int clan, int serial, int cID, int prio, char *format, ...) {
    char buf[256], ebuf[512], qbuf[1024];
    va_list args;

    va_start(args, format);
    vsnprintf(buf, 250, format, args);
    va_end(args);

    db_escape(ebuf, buf, strlen(buf));

    snprintf(qbuf, sizeof(qbuf), "insert into clanlog values(0,%d,%d,%d,%d,%d,'%s')",
             time_now,
             clan,
             serial,
             cID,
             prio,
             ebuf);
    return add_query(DT_QUERY, qbuf, "add_clanlog", 0);
}
//select 278527,clan,serial,time,content from clanlog where time>=1055577172 and time<=1059173572 and clan=14 and serial=15 and cID=104665
int lookup_clanlog(int cnID, int clan, int serial, int coID, int prio, int from_time, int to_time) {
    char buf[512];
    int len;

    len = snprintf(buf, sizeof(buf), "select %d,clan,serial,time,content from clanlog where time>=%d and time<=%d", cnID, from_time, to_time);
    if (clan) len = sapp(buf, ASIZE(buf), len, " and clan=%d", clan);
    if (serial) len = sapp(buf, ASIZE(buf), len, " and serial=%d", serial);
    if (coID) len = sapp(buf, ASIZE(buf), len, " and cID=%d", coID);
    if (prio) len = sapp(buf, ASIZE(buf), len, " and prio<=%d", prio);
    len = sapp(buf, ASIZE(buf), len, " order by time limit 51");

    return add_query(DT_CLANLOG, buf, "lookup_clanlog", 0);
}

int exterminate(int masterID, int victimID, char *desc) {
    char buf[80];
    snprintf(buf, sizeof(buf), "%010d:%010d", masterID, victimID);

    return add_query(DT_EXTERMINATE, buf, desc, 0);
}

int punish(int masterID, int victimID, char *desc) {
    char buf[80];
    snprintf(buf, sizeof(buf), "%010d:%010d", masterID, victimID);

    return add_query(DT_PUNISH, buf, desc, 0);
}

int warn(int masterID, int victimID, char *desc) {
    char buf[80];
    snprintf(buf, sizeof(buf), "%010d:%010d", masterID, victimID);

    return add_query(DT_WARN, buf, desc, 0);
}

int rescue_char(int ID) {
    char buf[80];

    snprintf(buf, sizeof(buf), "%d", ID);

    return add_query(DT_RESCUE, buf, "rescue char", 0);
}

int do_rename(int masterID, char *from, char *to) {
    char buf[256];

    snprintf(buf, sizeof(buf), "%10d:%s", masterID, to);

    return add_query(DT_RENAME, from, buf, 0);
}

int do_lockname(int masterID, char *from) {
    char buf[256];

    snprintf(buf, sizeof(buf), "%10d", masterID);

    return add_query(DT_LOCKNAME, from, buf, 0);
}
int do_unlockname(int masterID, char *from) {
    char buf[256];

    snprintf(buf, sizeof(buf), "%10d", masterID);

    return add_query(DT_UNLOCKNAME, from, buf, 0);
}

void lock_server(void) {
    pthread_mutex_lock(&server_mutex);
}

void unlock_server(void) {
    pthread_mutex_unlock(&server_mutex);
}

int query_name(char *name) {
    return add_query(DT_LOOKUP_NAME, name, "lookup name", 0);
}

int query_ID(unsigned int ID) {
    char buf[80];

    snprintf(buf, sizeof(buf), "%u", ID);
    return add_query(DT_LOOKUP_ID, buf, "lookup ID", 0);
}

int lastseen(int uID, int rID) {
    char op1[80], op2[80];

    snprintf(op1, sizeof(op1), "%d", uID);
    snprintf(op2, sizeof(op2), "%d", rID);

    return add_query(DT_LASTSEEN, op1, op2, 0);
}

int readnotes(int masterID, int victimID) {
    char op1[80], op2[80];

    snprintf(op1, sizeof(op1), "%d", masterID);
    snprintf(op2, sizeof(op2), "%d", victimID);

    return add_query(DT_READNOTES, op1, op2, 0);
}

int showalts(int masterID, int victimID) {
    char op1[80], op2[80];

    snprintf(op1, sizeof(op1), "%d", masterID);
    snprintf(op2, sizeof(op2), "%d", victimID);

    return add_query(DT_SHOWALTS, op1, op2, 0);
}

int summary(char *key, int sID) {
    char op2[80];

    snprintf(op2, sizeof(op2), "%d", sID);

    return add_query(DT_SUMMARY, key, op2, 0);
}

int plrnotes(int victimID, int sID) {
    char op1[80], op2[80];

    snprintf(op1, sizeof(op1), "%d", victimID);
    snprintf(op2, sizeof(op2), "%d", sID);

    return add_query(DT_PLRNOTES, op1, op2, 0);
}

int karmalog(int masterID) {
    char op1[80];

    snprintf(op1, sizeof(op1), "%d", masterID);

    return add_query(DT_KARMALOG, op1, "karmalog", 0);
}

// -------------- database thread for background database access --------------------

struct query {
    int type;

    char *opt1;
    char *opt2;

    struct query *next;

    int nr;
    time_t since;
};

static time_t busy_since; // the job the database thread is busy with is that old, 0: none. With data_mutex
static int running_query_nr = 1;
int used_queries = 0;

static struct query
    *fquery = NULL, // free queries
    *wquery = NULL, // top of used queries
        *equery = NULL; // end of used queries

// own: opt1 comes from xmalloc() and belongs to the queue now, it is not copied
static int queue_query(int type, char *opt1, char *opt2, int nolock, int own) {
    struct query *q;

    if (!nolock) pthread_mutex_lock(&data_mutex);

    q = fquery;
    if (!q) q = xmalloc(sizeof(struct query), IM_QUERY);
    else fquery = q->next;

    if (!q) {
        elog("memory low in add_query!");
        exit(1);
    } // memory low!!! handle me !!!

    q->type = type;
    if (opt1) q->opt1 = own ? opt1 : xstrdup(opt1, IM_QUERY);
    else q->opt1 = NULL;
    if (opt2) q->opt2 = xstrdup(opt2, IM_QUERY);
    else q->opt2 = NULL;

    if ((opt1 && !q->opt1) || (opt2 && !q->opt2)) {
        elog("memory low in add_query!");
        exit(1);
    } // memory low!!! handle me !!!

    // add to end of list, update equery and wquery
    if (equery) equery->next = q;
    else wquery = q;

    equery = q;
    q->next = NULL;

    q->nr = running_query_nr++;
    q->since = time(NULL);
    used_queries++;

    if (!nolock) pthread_mutex_unlock(&data_mutex);

    return 1;
}

static int add_query(int type, char *opt1, char *opt2, int nolock) { return queue_query(type, opt1, opt2, nolock, 0); }
static int add_batch(char *text) { return queue_query(DT_SAVE, text, NULL, 0, 1); }

// Since when has the oldest job been waiting for the database that isn't done, 0:
// none? Also if its thread hangs in a query. Not only saves: while there is
// anything in the queue nobody is saved (backup_players()), so there may be none.
// cnt: how many there are, without the list of late saves. Game thread, as all of these
static time_t oldest_job(int *cnt, char *why, int size) {
    const struct query *q;
    const struct late *l;
    time_t since;

    *cnt = 0;
    pthread_mutex_lock(&data_mutex);
    since = busy_since;
    if (since) ++*cnt;
    for (q = wquery; q; q = q->next) {
        if (!since) since = q->since;
        ++*cnt;
    }
    pthread_mutex_unlock(&data_mutex);
    snprintf(why, size, "no answer");

    pthread_mutex_lock(&late_mutex);
    for (l = late; l; l = l->next) {
        if (since && since <= l->since) continue;
        since = l->since;
        snprintf(why, size, "%s", l->why);
    }
    pthread_mutex_unlock(&late_mutex);
    return since;
}

// The log alone is easily missed, and there is more to lose every minute
int late_alarm(void) {
    static time_t last;
    time_t now = time(NULL), since;
    char buf[200], why[40];
    int cnt;

    if (!(since = oldest_job(&cnt, why, sizeof(why))) || now < since + LATE_ALARM || now < last + LATE_ALARM) return 0;
    last = now;
    elog("SAVE ALARM: the database has been behind for %d minutes (%s), and saves wait. Repair it, and do NOT restart this area: they are only in its memory. /latesaves in the game lists them (docs/saves.md)", (int)(now - since) / 60, why);
    tel("savelate", "what=ALARM why=%s ids=- tries=0 secs=%d waiting=%d", strcmp(why, "no answer") ? why : "noanswer", (int)(now - since), cnt);
    snprintf(buf, sizeof(buf), "0000000000\260c03Area %d, mirror %d: the database has been behind for %d minutes (%s), and saves wait. Use /latesaves there. Don't restart the area.", areaID, areaM, (int)(now - since) / 60, why);
    server_chat(31, buf);
    return 1;
}

void late_command(int cn, int giveup) {
    const struct late *first, *l;
    time_t now = time(NULL), since;
    char why[40], id[16], nr[16];
    int cnt = 0, queued;

    since = oldest_job(&queued, why, sizeof(why));
    if (giveup) {
        snprintf(id, sizeof(id), "%d", ch[cn].ID);
        snprintf(nr, sizeof(nr), "%d", giveup);
        add_query(DT_LATE, id, nr, 0);
        if (since && !strcmp(why, "no answer") && now > since + 5) log_char(cn, LOG_SYSTEM, 0, "The database doesn't answer. Number %d is given up as soon as it does, if it still waits then.", giveup);
        return;
    }

    pthread_mutex_lock(&late_mutex);
    for (l = late; l; l = l->next) {
        if (cnt++ >= 20) continue;
        if ((first = builds_on_late(l->need, l->needs, l))) log_char(cn, LOG_SYSTEM, 0, "Number %d: waits behind number %d, characters %s", l->nr, first->nr, late_ids(l));
        else log_char(cn, LOG_SYSTEM, 0, "Number %d: %s, characters %s, %d seconds, %d tries", l->nr, l->why, l->nodes ? late_ids(l) : "- (only frees rows)", (int)(now - l->since), l->tries);
    }
    pthread_mutex_unlock(&late_mutex);
    log_char(cn, LOG_SYSTEM, 0, "%d saves of area %d wait.%s", cnt, areaID, cnt ? " /latesaves giveup <number> gives one up: everybody in it goes back to his last save." : "");
    if (queued) log_char(cn, LOG_SYSTEM, 0, "The database has %d more things to do, the oldest for %d seconds.%s", queued, (int)(now - since), now >= since + 60 ? " Until then nobody is saved." : "");
}

static int remove_top_query(void) {
    struct query *q;

    // remove from work list
    q = wquery;
    wquery = q->next;

    if (!wquery) equery = NULL;

    // add to free list
    q->next = fquery;
    fquery = q;
    used_queries--;

    return 1;
}
void check_task(void);

void list_queries(int cn) {
    int n;

    if (query_cnt == 0) query_cnt = 1; // sanity check, should never happen...
    log_char(cn, LOG_SYSTEM, 0, "%d queries, %.2fs (%.2fms/q), %d long queries. Average long query: %.2fms, longest query: %.2fms.",
             query_cnt, query_time / (1000 * 1000.0), (double)query_time / query_cnt / 1000.0,
             query_long,
             query_long ? query_long_time / query_long / 1000.0 : 0.0,
             query_long_max / 1000.0);
    log_char(cn, LOG_SYSTEM, 0, "save_char_cnt=%d, save_area_cnt=%d, exit_char_cnt=%d, save_subscriber_cnt=%d, save_char_mirror_cnt=%d, load_char_cnt=%d",
             save_char_cnt, save_area_cnt, exit_char_cnt, save_subscriber_cnt, save_char_mirror_cnt, load_char_cnt);

    for (n = 0; n < 20; n++) {
        log_char(cn, LOG_SYSTEM, 0, "queries <%.4fs: %d", (n + 1) * 500 / 1000.0, query_stat[n]);
    }
}

static void spec_log(unsigned char *src) {
    char buf[65536];
    int n;

    for (n = 0; n < 65536 && src[n]; n++) {
        if (src[n] >= ' ') buf[n] = src[n];
        else buf[n] = '*';
    }
    buf[n] = 0;
    printf("Query: %s\n", buf);
}

static void db_thread_sub(void) {
    int type;
    time_t since;
    char *opt1, *opt2;

    // get lock
    pthread_mutex_lock(&data_mutex);
    if (wquery) {

        // get strings to work on
        type = wquery->type;
        opt1 = wquery->opt1;
        opt2 = wquery->opt2;
        since = wquery->since;
        busy_since = since;

        // free query
        remove_top_query();

        // free lock
        pthread_mutex_unlock(&data_mutex);

        switch (type) {
        case DT_QUERY:
            if (mysql_query_con(&mysql, opt1)) {
                elog("Failed to create %s entry query=\"%60.60s\": Error: %s (%d)", opt2, opt1, mysql_error(&mysql), mysql_errno(&mysql));
            }
            if (mysql_affected_rows(&mysql) == 0) {
                if (strncmp(opt1, "insert ignore", 13)) {
                    elog("(%20.20s) affected %llu rows", opt1, mysql_affected_rows(&mysql));
                    spec_log(opt1);
                }
            }
            break;
        case DT_SAVE:
            run_batch(opt1, since);
            opt1 = NULL;
            break;
        case DT_LOAD:
            load_char(opt1, opt2);
            break;
        case DT_AREA:
            update_arealist();
            break;
        case DT_LOOKUP_ID:
            db_lookup_id(opt1);
            break;
        case DT_LOOKUP_NAME:
            db_lookup_name(opt1);
            break;
        case DT_CLANLOG:
            db_read_clanlog(opt1);
            break;
        case DT_EXTERMINATE:
            db_exterminate(opt1, opt2);
            break;
        case DT_PUNISH:
            db_punish(opt1, opt2);
            break;
        case DT_WARN:
            db_warn(opt1, opt2);
            break;
        case DT_CHECK_TASK:
            check_task();
            break;
        case DT_RENAME:
            db_rename(opt1, opt2);
            break;
        case DT_LOCKNAME:
            db_lockname(opt1, opt2);
            break;
        case DT_UNLOCKNAME:
            db_unlockname(opt1, opt2);
            break;
        case DT_RESCUE:
            db_rescue_char(opt1);
            break;
        case DT_STAT_UPDATE:
            db_stat_update();
            break;
        case DT_LASTSEEN:
            db_lastseen(opt1, opt2);
            break;
        case DT_READNOTES:
            db_readnotes(atoi(opt1), atoi(opt2));
            break;
        case DT_SHOWALTS:
            db_showalts(atoi(opt1), atoi(opt2));
            break;
        case DT_PLRNOTES:
            db_plr_notes(atoi(opt1), atoi(opt2));
            break;
        case DT_KARMALOG:
            db_karmalog(atoi(opt1));
            break;
        case DT_CLUBS:
            db_read_clubs();
            break;
        case DT_CLANS:
            db_read_clans();
            break;
        case DT_CLANMEMBERS:
            db_read_clan_membercount(atoi(opt1));
            break;
        case DT_SUMMARY:
            db_summary(opt1, atoi(opt2));
            break;
        case DT_UPDATEGLOBAL:
            db_update_global();
            break;
        case DT_PRECONNECT:
            preconnect_db(opt1, opt2);
            break;
        case DT_PARTY:
            party_db(opt1, opt2);
            break;
        case DT_CRAFT:
            craft_db(opt1);
            break;
        case DT_ARMORY:
            armory_db(opt1, opt2);
            break;
        case DT_MARKET:
            market_db(opt1, opt2);
            break;
        case DT_STASH:
            stash_db(opt1, opt2);
            break;
        case DT_LATE:
            db_late(atoi(opt1), atoi(opt2));
            break;
        }

        pthread_mutex_lock(&data_mutex);
        busy_since = 0;
        pthread_mutex_unlock(&data_mutex);

        // free the strings
        if (opt1) xfree(opt1);
        if (opt2) xfree(opt2);

    } else pthread_mutex_unlock(&data_mutex);
}

void *db_thread(void *dummy) {
    sigset_t set;
    struct timeval tv;
    time_t quit_at = 0;

    // block ALL signals besides programming errors, main thread shall get them!
    sigfillset(&set);
    sigdelset(&set, SIGSEGV);
    sigdelset(&set, SIGFPE);
    sigdelset(&set, SIGBUS);
    sigdelset(&set, SIGSTKFLT);
    pthread_sigmask(SIG_BLOCK, &set, NULL);

    while (42) {
        if (late) retry_late();
        if (wquery) { // work to be done?
            db_thread_sub();
        } else {
            if (db_thread_quit) {
                if (!quit_at) quit_at = time(NULL);
                if (!late) break;
                if (time(NULL) >= quit_at + LATE_QUIT) {
                    struct late *l;

                    for (l = late; l; l = l->next) tell_late(l, "LOST");
                    break; // as in a crash: everybody is back at his last save, all of it together
                }
            }

            tv.tv_sec = 0;
            tv.tv_usec = 10000;
            select(0, NULL, NULL, NULL, &tv); // sleep for 1/100 of a second. wish i had yield(). or semaphores.
        }
    }
    xlog("DB thread exiting");

    return (void *)(0);
}

// ----------- character login -----------
// three important parts in two threads, passing data through the login structure:
// - find_login initiates the action and finishes it. it is called from the player login
//   routines.
// - load_char is called from the database thread and loads the character data from the
//   database, checks for validity of name/password and will note if the character is
//   supposed to be on a different area
// - tick_login is called from the main server loop and will take a character loaded
//   by load_char and put it into the game
// last step is then find_login again, which is called repeatedly by the player login
// routines to check if the character is ready. it will add a player to the character.
//
// note that we process only one login-request at once. this is to avoid race conditions
// with the same character trying to login from different computers at once. some thought
// would be needed to make this work in parallel.

#define LS_EMPTY 0 // no query in progress
#define LS_READ 1 // waiting for database read to finish
#define LS_CREATE 2 // waiting for character create/usurp to finish
#define LS_OK 3 // character created and ready for takeoff
#define LS_NEWAREA 4 // send player to another area
#define LS_FAILED 5 // error, send player away
#define LS_LOCKED 6 // error, send player away
#define LS_PASSWD 7 // error, send player away

#define LS_NOPAY 9 // error, send player away
#define LS_SHUTDOWN 10 // error, send player away
#define LS_IPLOCKED 11 // error, send player away

#define LS_TOOMANY 13 // error, send player away
#define LS_LIMITED 14 // error, send player away
#define LS_KARMA 15 // error, send player away
#define LS_TIMEBAN 16 // error, send player away
#define LS_BADSAVE 17 // error, the saved character cannot be read by this server

struct login {
    int status;

    int didusurp;

    int age;

    // in
    char name[sizeof(ch->name)];
    char password[MAXPASSWORD];

    // working data
    int ID;
    int sID;
    int current; // DB: current area of char
    unsigned char *chr; // DB: character data
    int chr_len;
    unsigned char *itm; // DB: item data
    int itm_len;
    unsigned char *ppd; // DB: persistent player data
    int ppd_len;
    int ip;
    int graves; // the grave keeper has something for him

    // out
    int cn, new_area, mirror;
    int timeleft;
};

static struct login login = {LS_EMPTY};

int find_login(char *name, char *password, int *area_ptr, int *cn_ptr, int *mirror_ptr, int *ID_ptr, unsigned int ip, int *timeleft) {
    char *ptr;

    // spaces and punctuation in text keys confuse mysql. sucks.
    for (ptr = name; *ptr; ptr++) {
        if (!isalpha(*ptr)) return -3;
    }
    pthread_mutex_lock(&data_mutex);

    // remove stale login data if it wasnt collected for two ticks
    if (login.status > LS_CREATE && ticker > login.age + 2) {
        if (login.status == LS_OK) { // character has been created but client did not pick it up - we must destroy it.
            if (!login.didusurp) {
                // save_char() needs the lock; nobody else touches login before it says LS_READ
                login.status = LS_EMPTY;
                pthread_mutex_unlock(&data_mutex);
                save_char(login.cn, areaID);
                remove_destroy_char(login.cn);
                pthread_mutex_lock(&data_mutex);
            } else {
                ch[login.cn].driver = CDR_LOSTCON;
            }
        }
        login.status = LS_EMPTY;
    }

    if (login.status == LS_EMPTY) { // no login waiting? add this one
        bzero(&login, sizeof(login));
        login.status = LS_READ;
        login.age = ticker;
        strcpy(login.name, name);
        strcpy(login.password, password);
        login.ip = ip;
        pthread_mutex_unlock(&data_mutex);

        add_query(DT_LOAD, name, password, 0); // send query to database
        return 0;
    }

    if (strcasecmp(login.name, name)) { // not our login? leave and try again later
        pthread_mutex_unlock(&data_mutex);
        return 0;
    }

    if (login.status == LS_FAILED) { // login failed. send him away and mark login as free
        login.status = LS_EMPTY;
        pthread_mutex_unlock(&data_mutex);
        return -1;
    }

    if (login.status == LS_LOCKED) { // login failed. send him away and mark login as free
        login.status = LS_EMPTY;
        pthread_mutex_unlock(&data_mutex);
        return -2;
    }

    if (login.status == LS_PASSWD) { // login failed. send him away and mark login as free
        login.status = LS_EMPTY;
        pthread_mutex_unlock(&data_mutex);
        return -3;
    }

    if (login.status == LS_NOPAY) { // login failed. send him away and mark login as free
        login.status = LS_EMPTY;
        pthread_mutex_unlock(&data_mutex);
        return -5;
    }
    if (login.status == LS_SHUTDOWN) { // login failed. send him away and mark login as free
        login.status = LS_EMPTY;
        pthread_mutex_unlock(&data_mutex);
        return -6;
    }

    if (login.status == LS_IPLOCKED) { // login failed. send him away and mark login as free
        login.status = LS_EMPTY;
        pthread_mutex_unlock(&data_mutex);
        return -7;
    }

    if (login.status == LS_TOOMANY) { // login failed. send him away and mark login as free
        login.status = LS_EMPTY;
        pthread_mutex_unlock(&data_mutex);
        return -9;
    }

    if (login.status == LS_LIMITED) { // login failed. send him away and mark login as free
        login.status = LS_EMPTY;
        pthread_mutex_unlock(&data_mutex);
        return -10;
    }

    if (login.status == LS_TIMEBAN) { // login failed. send him away and mark login as free
        login.status = LS_EMPTY;
        if (timeleft) *timeleft = login.timeleft;
        pthread_mutex_unlock(&data_mutex);
        return -11;
    }

    if (login.status == LS_BADSAVE) { // login failed. send him away and mark login as free
        login.status = LS_EMPTY;
        pthread_mutex_unlock(&data_mutex);
        return -13;
    }
    if (login.status == LS_KARMA) { // login failed. send him away and mark login as free
        login.status = LS_EMPTY;
        pthread_mutex_unlock(&data_mutex);
        return -12;
    }

    if (login.status == LS_NEWAREA) { // he's supposed to be on a different area. sent him there (ugly) and mark login as free
        login.status = LS_EMPTY;
        if (area_ptr) *area_ptr = login.new_area;
        if (mirror_ptr) *mirror_ptr = login.mirror;
        if (cn_ptr) *cn_ptr = 0;
        if (ID_ptr) *ID_ptr = login.ID;
        pthread_mutex_unlock(&data_mutex);
        return 1;
    }

    if (login.status == LS_OK) { // ok, we got him. return character and free login
        login.status = LS_EMPTY;
        if (area_ptr) *area_ptr = 0;
        if (mirror_ptr) *mirror_ptr = 0;
        if (cn_ptr) *cn_ptr = login.cn;
        if (ID_ptr) *ID_ptr = login.ID;
        pthread_mutex_unlock(&data_mutex);
        return 1;
    }

    login.age = ticker;

    // working status, return busy
    pthread_mutex_unlock(&data_mutex);
    return 0;
}

static void login_ok(int cn, int didusurp) {
    pthread_mutex_lock(&data_mutex);
    login.status = LS_OK;
    login.cn = cn;
    login.age = ticker;
    login.didusurp = didusurp;
    pthread_mutex_unlock(&data_mutex);
}

static void login_failed(void) {
    pthread_mutex_lock(&data_mutex);
    login.status = LS_FAILED;
    login.age = ticker;
    pthread_mutex_unlock(&data_mutex);
}

static void login_badsave(void) {
    pthread_mutex_lock(&data_mutex);
    login.status = LS_BADSAVE;
    login.age = ticker;
    pthread_mutex_unlock(&data_mutex);
}

static void login_locked(void) {
    pthread_mutex_lock(&data_mutex);
    login.status = LS_LOCKED;
    login.age = ticker;
    pthread_mutex_unlock(&data_mutex);
}

static void login_iplocked(void) {
    pthread_mutex_lock(&data_mutex);
    login.status = LS_IPLOCKED;
    login.age = ticker;
    pthread_mutex_unlock(&data_mutex);
}

static void login_limited(void) {
    pthread_mutex_lock(&data_mutex);
    login.status = LS_LIMITED;
    login.age = ticker;
    pthread_mutex_unlock(&data_mutex);
}

static void login_timeban(int timeleft) {
    pthread_mutex_lock(&data_mutex);
    login.status = LS_TIMEBAN;
    login.age = ticker;
    login.timeleft = timeleft;
    pthread_mutex_unlock(&data_mutex);
}

static void login_karma(void) {
    pthread_mutex_lock(&data_mutex);
    login.status = LS_KARMA;
    login.age = ticker;
    pthread_mutex_unlock(&data_mutex);
}

static void login_passwd(void) {
    pthread_mutex_lock(&data_mutex);
    login.status = LS_PASSWD;
    login.age = ticker;
    pthread_mutex_unlock(&data_mutex);
}

static void login_toomany(void) {
    pthread_mutex_lock(&data_mutex);
    login.status = LS_TOOMANY;
    login.age = ticker;
    pthread_mutex_unlock(&data_mutex);
}

static void login_nopay(void) {
    pthread_mutex_lock(&data_mutex);
    login.status = LS_NOPAY;
    login.age = ticker;
    pthread_mutex_unlock(&data_mutex);
}

static void login_shutdown(void) {
    pthread_mutex_lock(&data_mutex);
    login.status = LS_SHUTDOWN;
    login.age = ticker;
    pthread_mutex_unlock(&data_mutex);
}

static void login_newarea(int area, int mirror) {
    pthread_mutex_lock(&data_mutex);
    login.status = LS_NEWAREA;
    login.age = ticker;
    login.new_area = area;
    login.mirror = mirror;
    pthread_mutex_unlock(&data_mutex);
}

void check_prof_max(int cn) {
    int cnt, n;

    cnt = ch[cn].value[1][V_PROFESSION];

    for (n = 0; n < P_MAX; n++) {
        if (ch[cn].prof[n] > cnt) {
            ch[cn].prof[n] = cnt;
            cnt = 0;
        } else cnt -= ch[cn].prof[n];
    }
}

void tick_login(void) {
    int cn, n, in, pos, ppd_id, ppd_size, newbie = 0, seam = 0;
    unsigned char *ppd;
    struct item *itmp;
    unsigned long long flags;
    char buf[256];

    // do background thread work if running single-threaded
    while (!multi && wquery) {
        unsigned long long prof;

        prof = prof_start(37);
        unlock_server();
        db_thread_sub();
        lock_server();
        prof_stop(37, prof);
    }
    if (!multi && late) retry_late();

    // make sure input data is ready
    pthread_mutex_lock(&data_mutex);
    if (login.status != LS_CREATE) { // no work
        pthread_mutex_unlock(&data_mutex);
        return;
    }
    pthread_mutex_unlock(&data_mutex);

    if (login.current) {
        // he's supposed to be online here. find the corresponding character
        for (n = 1; n < MAXCHARS; n++) {
            if (ch[n].flags && ch[n].ID == login.ID) { // and return it
                if (ch[n].flags & CF_PLAYER) {
                    xfree(login.chr);
                    xfree(login.itm);
                    xfree(login.ppd);
                    ch[n].flags |= CF_AREACHANGE;

                    if (ch[n].player) {
                        exit_player(ch[n].player);
                        ch[n].player = 0;
                    }

                    ch[n].driver = 0; // disable lostcon
                    login_ok(n, 1);
                    return;
                } else elog("character %s (%d) has ID %d but isn't a player", ch[n].name, n, ch[n].ID);
            }
        }
        // the character was online when we read the values from the database, but isn't online anymore
        // that means the database values we read are invalid, and the player needs to try again, hence login_failed
        login_failed();
        return;
    }

    // is it a new account?
    flags = *(unsigned long long *)(login.chr);

    if (!(flags & CF_USED)) { // character marked as unused, new account
        if ((flags & (CF_WARRIOR | CF_MAGE)) == (CF_WARRIOR | CF_MAGE)) {
            if (flags & CF_MALE) cn = create_char("seyan_m", 0);
            else cn = create_char("seyan_f", 0);
        } else if (flags & CF_WARRIOR) {
            if (flags & CF_MALE) cn = create_char("new_warrior_m", 0);
            else cn = create_char("new_warrior_f", 0);
        } else {
            if (flags & CF_MALE) cn = create_char("new_mage_m", 0);
            else cn = create_char("new_mage_f", 0);
        }
        if (!cn) {
            elog("tick_login: create newbie failed");
            xfree(login.chr);
            xfree(login.itm);
            xfree(login.ppd);
            login_failed();
            return;
        }

        ch[cn].flags |= flags;

        ch[cn].tmpa = ch[cn].resta = 1;
        ch[cn].tmpx = ch[cn].restx = 126;
        ch[cn].tmpy = ch[cn].resty = 179;

        ch[cn].channel |= (1 | 128 | 256); // make them join channel info, area and mirror

        newbie = 1;
        classchoice_new(cn);

        snprintf(buf, sizeof(buf), "0000000000\260c17%s\260c18, a new player, has entered the game.", login.name);
        server_chat(1, buf);

    } else { // existing account, retrieve items
        cn = alloc_char();
        if (!cn) {
            elog("alloc_char returned error");
            xfree(login.chr);
            xfree(login.itm);
            xfree(login.ppd);
            login_failed();
            return;
        }

        // character data
        copy_char(ch + cn, (void *)login.chr);
        ch[cn].serial = sercn++;
        ch[cn].ef[0] = ch[cn].ef[1] = ch[cn].ef[2] = ch[cn].ef[3] = 0;

        // items
        itmp = (void *)(login.itm);

        for (n = 0; n < INVENTORYSIZE; n++) {
            if (ch[cn].item[n]) {
                if (IDR_DONTSAVE(itmp->driver) || (itmp->flags & IF_LABITEM)) {
                    itmp++;
                    ch[cn].item[n] = 0;
                    continue;
                }
                in = alloc_item();
                if (!in) {
                    // should destroy character and items !!!
                    elog("tick_login(): could not alloc item");
                    xfree(login.chr);
                    xfree(login.itm);
                    xfree(login.ppd);
                    login_failed();
                    return;
                }

                it[in] = *itmp++;
                it[in].carried = cn;
                it[in].x = it[in].y = it[in].contained = 0;
                it[in].serial = serin++;

                if (!(it[in].flags)) {
                    elog("trying to load already free item %s for %s", it[in].name, ch[cn].name);
                    it[in].flags = IF_USED;
                    free_item(in);
                    ch[cn].item[n] = 0;
                    continue;
                }

                set_legacy_item_lvl(in, cn);
                update_fix_item(in, cn);

                if (IDR_ISSPELL(it[in].driver)) {
                    *(int *)(it[in].drdata) += ticker;
                    *(int *)(it[in].drdata + 4) += ticker;
                    create_spell_timer(cn, in, n);
                } else {
                    if (it[in].driver) {
                        call_item(it[in].driver, in, 0, ticker + 1);
                    }
                }

                ch[cn].item[n] = in;
            }
        }
        if (ch[cn].citem) {
            if (IDR_DONTSAVE(itmp->driver) || (itmp->flags & IF_LABITEM)) {
                itmp++;
                ch[cn].citem = 0;
            } else {
                in = alloc_item();
                if (!in) {
                    // should destroy character and items !!!
                    elog("tick_login(): could not alloc item");
                    xfree(login.chr);
                    xfree(login.itm);
                    xfree(login.ppd);
                    login_failed();
                    return;
                }

                it[in] = *itmp++;
                it[in].carried = cn;
                it[in].x = it[in].y = it[in].contained = 0;

                ch[cn].citem = in;

                set_legacy_item_lvl(in, cn);
                update_fix_item(in, cn);

                if (it[in].driver) {
                    call_item(it[in].driver, in, 0, ticker + 1);
                }
            }
        }

        // drdata aka persistent player data (ppd)
        ch[cn].dat = NULL; // start with empty set...

        for (pos = 0; pos < login.ppd_len;) {
            ppd_id = *(unsigned int *)(login.ppd + pos);
            pos += 4;
            ppd_size = *(unsigned int *)(login.ppd + pos);
            pos += 4;

            if (ppd_id != DRD_JUNK_PPD) {
                ppd = set_data(cn, ppd_id, ppd_size);
                memcpy(ppd, login.ppd + pos, ppd_size);
            }
            pos += ppd_size;
        }
        // update legacy arches to have new skills
        if (ch[cn].flags & CF_ARCH) {
            if ((ch[cn].flags & (CF_WARRIOR | CF_MAGE)) == CF_WARRIOR) {
                if (ch[cn].value[1][V_RAGE] == 0) ch[cn].value[1][V_RAGE] = 1;
            }
            if ((ch[cn].flags & (CF_WARRIOR | CF_MAGE)) == CF_MAGE) {
                if (ch[cn].value[1][V_DURATION] == 0) ch[cn].value[1][V_DURATION] = 1;
            }
        }

        {
            int expe, diff;

            diff = ch[cn].exp - ch[cn].exp_used;

            expe = calc_exp(cn);
            if (ch[cn].exp_used != expe) {
                elog("char %s: used_exp=%d, calculated=%d", ch[cn].name, ch[cn].exp_used, expe);
            }
            ch[cn].exp_used = expe;
            ch[cn].exp = max((int)ch[cn].exp, expe + diff); // signed: who owes much may have less than diff
        }
    }

    xfree(login.chr);
    xfree(login.itm);
    xfree(login.ppd);

    // initialize character data
    ch[cn].ID = login.ID;
    ch[cn].mirror = login.mirror;
    strcpy(ch[cn].name, login.name);
    ch[cn].arg = NULL;
    ch[cn].msg = NULL;
    ch[cn].msg_last = NULL;
    ch[cn].driver = 0;
    ch[cn].x = ch[cn].y = ch[cn].tox = ch[cn].toy = 0;
    ch[cn].regen_ticker = 0;
    ch[cn].last_regen = ticker;
    ch[cn].player = 0;
    ch[cn].sID = login.sID;
    ch[cn].login_time = realtime;
    ch[cn].supported = 0;
    ch[cn].supporting = 0;

    if (!ch[cn].tmpa) ch[cn].tmpa = areaID;
    if (ch[cn].resta < 1 || ch[cn].resta >= MAXAREA ||
        ch[cn].restx < 1 || ch[cn].restx >= MAXMAP ||
        ch[cn].resty < 1 || ch[cn].resty >= MAXMAP ||
        ch[cn].tmpa < 1 || ch[cn].tmpa >= MAXAREA ||
        ch[cn].tmpx < 1 || ch[cn].tmpx >= MAXMAP ||
        ch[cn].tmpy < 1 || ch[cn].tmpy >= MAXMAP) {
        ch[cn].tmpa = ch[cn].resta = 1;
        ch[cn].tmpx = ch[cn].restx = 126;
        ch[cn].tmpy = ch[cn].resty = 179;
    }

    if (ch[cn].level >= 20 && !ch[cn].value[1][V_PROFESSION]) {
        ch[cn].value[1][V_PROFESSION] = 1;
    }
    if ((ch[cn].flags & CF_MAGE) && !ch[cn].value[1][V_PULSE]) ch[cn].value[1][V_PULSE] = 1; // made before Pulse came back
    forget_hands(cn);
    classchoice_login(cn);
    check_prof_max(cn);
    check_can_wear_item(cn);

    ch[cn].flags |= CF_ALIVE;

    if (!ch[cn].c1 || !ch[cn].c2 || !ch[cn].c3) {
        ch[cn].c1 = 0x3def;
        ch[cn].c2 = 0x294a;
        ch[cn].c3 = 0x5220;
    }

    if (!isalpha(ch[cn].staff_code[0]) || !isalpha(ch[cn].staff_code[1]) || ch[cn].staff_code[2] || ch[cn].staff_code[3]) {
        ch[cn].staff_code[0] = 'A';
        ch[cn].staff_code[1] = 'A';
        ch[cn].staff_code[2] = 0;
        ch[cn].staff_code[3] = 0;
    }

    update_char(cn);
    if (newbie) {
        ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
        ch[cn].endurance = ch[cn].value[0][V_ENDURANCE] * POWERSCALE;
        ch[cn].mana = ch[cn].value[0][V_MANA] * POWERSCALE;
        starter_new(cn); // his account is known by now
    }
    seam = preconnect_arrive(cn); // Astonia 4: walked across a paired edge: keep facing the way it walked
    if (!seam || ch[cn].dir < 1 || ch[cn].dir > 8) ch[cn].dir = DX_RIGHTDOWN;
    ch[cn].group = cn + 65536;
    ch[cn].flags &= ~(CF_DEAD | CF_NOGIVE);
    ch[cn].action = ch[cn].duration = ch[cn].step = 0;
    ch[cn].player = 0;
    ch[cn].regen_ticker = ticker;
    regen_reset(cn);
    regen_arrive(cn, seam);

    if (!(ch[cn].flags & CF_GOD)) ch[cn].flags &= ~(CF_INVISIBLE | CF_IMMORTAL | CF_INFRARED);

    // A spot nobody can stand on (a god's /goto into a wall) would fail every
    // later login too. Try the rest point when it is in this area; when it is
    // in another area, save the character there so the next login works.
    // (the mirrored spot of a paired edge exit may be the other side's step
    // trap: standing there must not send the character straight back)
    if (!(seam ? drop_char_extended_nostep(cn, ch[cn].tmpx, ch[cn].tmpy, 6) : drop_char_extended(cn, ch[cn].tmpx, ch[cn].tmpy, 6))) {
        int rest_here = ch[cn].resta == areaID && (ch[cn].tmpx != ch[cn].restx || ch[cn].tmpy != ch[cn].resty);

        if (!rest_here || !drop_char_extended(cn, ch[cn].restx, ch[cn].resty, 6)) {
            xlog("drop failed for %s at %d,%d in tick_login()", ch[cn].name, ch[cn].tmpx, ch[cn].tmpy);
            if (ch[cn].resta != areaID) {
                ch[cn].tmpa = ch[cn].resta;
                ch[cn].tmpx = ch[cn].restx;
                ch[cn].tmpy = ch[cn].resty;
                xlog("sending %s back to the rest point %d,%d in area %d", ch[cn].name, ch[cn].tmpx, ch[cn].tmpy, ch[cn].tmpa);
                save_char(cn, ch[cn].tmpa);
            } else save_char(cn, areaID);
            destroy_char(cn);
            login_failed();
            return;
        }
        xlog("drop failed for %s at %d,%d, used the rest point", ch[cn].name, ch[cn].tmpx, ch[cn].tmpy);
    }

    exchange_enter(cn);
    if (login.graves) stash_expect(cn);
    login_ok(cn, 0);
}

// Checking a password takes about 60 ms on purpose, and a login does it with
// the tables locked. A password that was right a moment ago, against the
// same stored hash, needs no second check: that is every area change of
// somebody who announced it (preconnect_early()) or just came from there.
// Only right ones are remembered. Database thread only.
#define PWD_REMEMBER 32
#define PWD_SECONDS 180

static struct {
    char stored[256], pass[MAXPASSWORD + 1];
    int until;
} pwd_known[PWD_REMEMBER];

static int password_ok(const char *stored, const char *pass) {
    int n, oldest = 0, now = time(NULL);

    for (n = 0; n < PWD_REMEMBER; n++) {
        if (pwd_known[n].until > now && !strcmp(pwd_known[n].stored, stored) && !strcmp(pwd_known[n].pass, pass)) return 1;
        if (pwd_known[n].until < pwd_known[oldest].until) oldest = n;
    }
    if (argon2id_verify_password(stored, pass, NULL) != 1) return 0;
    if (strlen(stored) < sizeof(pwd_known[0].stored) && strlen(pass) < sizeof(pwd_known[0].pass)) {
        strcpy(pwd_known[oldest].stored, stored);
        strcpy(pwd_known[oldest].pass, pass);
        pwd_known[oldest].until = now + PWD_SECONDS;
    }
    return 1;
}

void db_check_password(char *name, char *password, unsigned int ip) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    char buf[256];

    if (is_badpass_ip(&mysql, ip)) return;
    // the name is letters only (preconnect_early())
    snprintf(buf, sizeof(buf), "select account.password from chars,account where chars.name='%.40s' and account.ID=chars.sID", name);
    if (mysql_query_con(&mysql, buf)) {
        elog("early login: could not read the account of %s: %s (%d)", name, mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }
    if (!(result = mysql_store_result_cnt(&mysql))) return;
    row = mysql_fetch_row(result);
    if (!row || !row[0] || !password_ok(row[0], password)) add_badpass_ip(&mysql, ip); // counts like a failed login
    mysql_free_result_cnt(result);
}

static int load_char_pwd(char *pass, int sID, int logout_time, int *ptimeleft) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    char buf[256], stat_state[80];
    int login_time;
    int banned_till, karma, day1, day2;
    struct tm tm;

    //                          0      1     2           3          4          5
    snprintf(buf, sizeof(buf), "select password,banned,karma,banned_till,stat_state,login_time from account where ID=%d", sID);
    if (mysql_query_con(&mysql, buf)) {
        elog("Failed to select account ID=%d: Error: %s (%d)", sID, mysql_error(&mysql), mysql_errno(&mysql));
        return 1;
    }
    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 1;
    }
    if (mysql_num_rows(result) == 0) {
        elog("account %d not found??", sID);
        mysql_free_result_cnt(result);
        return 1;
    }
    if (!(row = mysql_fetch_row(result))) {
        elog("load_char_pwd: fetch_row returned NULL");
        mysql_free_result_cnt(result);
        return 1;
    }
    if (!row[0]) {
        elog("load_char_pwd: one of the values NULL");
        mysql_free_result_cnt(result);
        return 1;
    }

    if (!password_ok(row[0], pass)) {
        mysql_free_result_cnt(result);
        return 1;
    }

    // banned?
    if (row[1] && row[1][0] == 'Y') {
        mysql_free_result_cnt(result);
        return 2;
    }

    // ip-ban?
    if (isbanned_iplog(login.ip) && (!row[1] || row[1][0] != 'N')) {
        mysql_free_result_cnt(result);
        return 3;
    }

    if (row[2]) karma = atoi(row[2]);
    else karma = 0;
    if (row[3]) banned_till = atoi(row[3]);
    else banned_till = 0;
    if (row[4]) strcpy(stat_state, row[4]);
    if (row[5]) login_time = atoi(row[5]);
    else login_time = 0;

    if (banned_till > time_now) {
        if (ptimeleft) *ptimeleft = (banned_till - time_now);
        mysql_free_result_cnt(result);
        return 7;
    }

    if (karma >= 12) {
        mysql_free_result_cnt(result);
        return 8;
    }

    // all fine
    mysql_free_result_cnt(result);

    // update summary: accounts_logged_in
    if (!strcmp(stat_state, "Char") || !strcmp(stat_state, "Created")) {
        db_summary("accounts_logged_in", 0);
        snprintf(buf, sizeof(buf), "update account set stat_state='Logged' where ID=%d", sID);
        if (mysql_query_con(&mysql, buf))
            elog("Failed to update account ID=%d (1): Error: %s (%d)", sID, mysql_error(&mysql), mysql_errno(&mysql));
    }

    // update summary: unique logins
    tm = *localtime((time_t *)&login_time);
    day1 = tm.tm_mday;
    tm = *localtime((time_t *)&time_now);
    day2 = tm.tm_mday;
    if (day1 != day2) db_summary("unique_logins", 0);

    // update login_time
    snprintf(buf, sizeof(buf), "update account set login_time=%d where ID=%d", time_now, sID);
    if (mysql_query_con(&mysql, buf))
        elog("Failed to update account ID=%d (2): Error: %s (%d)", sID, mysql_error(&mysql), mysql_errno(&mysql));

    return 0;
}

// does the grave keeper have something for this character?
static int graves_for(int cID) {
    char query[100];
    MYSQL_RES *result;
    MYSQL_ROW row;
    int cnt = 0;

    snprintf(query, sizeof(query), "select count(*) from graves where cID=%d and area=0", cID);
    if (mysql_query_con(&mysql, query) || !(result = mysql_store_result_cnt(&mysql))) return 0;
    if ((row = mysql_fetch_row(result)) && row[0]) cnt = atoi(row[0]);
    mysql_free_result_cnt(result);
    return cnt;
}

void update_global_online(void) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    char buf[256], date[80];
    struct tm tm;
    int pcu = 0;

    // read count
    if (mysql_query_con(&mysql, "select count(*) from chars where current_area>0")) {
        elog("update_global: Could not read cur_on: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }
    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("update_global: Failed to store result(2): Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }
    if ((row = mysql_fetch_row(result)) && row[0]) global_online = atoi(row[0]);
    mysql_free_result_cnt(result);

    // update count
    snprintf(buf, sizeof(buf), "update vars set val=%d where name='cur_on'", global_online);
    if (mysql_query_con(&mysql, buf))
        elog("update cur_on failed: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));

    tm = *localtime((time_t *)&time_now);
    snprintf(date, sizeof(date), "D%02d%02d%02d", tm.tm_year % 100, tm.tm_mon + 1, tm.tm_mday);

    // read PCU
    mysql_query_con(&mysql, "lock table summary write");
    snprintf(buf, sizeof(buf), "select PCU from summary where name='%s'", date);
    if (mysql_query_con(&mysql, buf)) {
        elog("update_global: Could not read cur_on: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        mysql_query_con(&mysql, "unlock tables");
        return;
    }
    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("update_global: Failed to store result(2): Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        mysql_query_con(&mysql, "unlock tables");
        return;
    }
    if ((row = mysql_fetch_row(result)) && row[0]) pcu = atoi(row[0]);
    else {
        snprintf(buf, sizeof(buf), "insert summary set name='%s'", date);
        mysql_query(&mysql, buf);
        pcu = 0;
    }
    mysql_free_result_cnt(result);

    if (global_online > pcu) {
        snprintf(buf, sizeof(buf), "update summary set PCU=%d where name='%s'", global_online, date);
        if (mysql_query(&mysql, buf)) {
            elog("update summary: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        } else xlog("set PCU to %d", global_online);
    }
    mysql_query_con(&mysql, "unlock tables");
}

// load character from database, checking for validity of password
// and allowed_area.
static void load_char(char *name, char *password) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    char buf[256];
    int current, allowed, was_in, ID, mirror, tomirror, current_mirror, newmirror = 0, tmp, sID;
    int logout_time, timeleft;
    unsigned long *len;
    int save_version;

    // make sure input data is ready
    pthread_mutex_lock(&data_mutex);
    if (login.status != LS_READ) {
        pthread_mutex_unlock(&data_mutex);
        elog("load_char got called but no login is waiting (%s,%s,%d)", name, password, login.status);
        return;
    }
    pthread_mutex_unlock(&data_mutex);
    if (is_badpass_ip(&mysql, login.ip)) {
        xlog("ip blocked for %s (%d.%d.%d.%d)", name, (login.ip >> 24) & 255, (login.ip >> 16) & 255, (login.ip >> 8) & 255, (login.ip >> 0) & 255);
        login_toomany();
        return;
    }

    // lock character and account table to avoid misshap
    if (mysql_query_con(&mysql, "lock tables chars write, account write, iplog write, ipban write, summary write")) {
        elog("Failed to lock chars, account table: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        login_failed();
        return;
    }

    // read the data we need
    //                     0   1    2    3            4            5  6   7      8              9          10    11    12
    char ename[2 * 40 + 1];
    snprintf(buf, sizeof(buf), "select sID,chr,item,name,current_area,allowed_area,ID,ppd,mirror,current_mirror,logout_time,class,save_version from chars where name='%s'", sql_esc(ename, sizeof(ename), login.name));
    if (mysql_query_con(&mysql, buf)) {
        elog("Failed to select account name=%s: Error: %s (%d)", login.name, mysql_error(&mysql), mysql_errno(&mysql));
        mysql_query_con(&mysql, "unlock tables");
        login_failed();
        return;
    }
    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        mysql_query_con(&mysql, "unlock tables");
        login_failed();
        return;
    }
    if (mysql_num_rows(result) == 0) {
        mysql_free_result_cnt(result);
        mysql_query_con(&mysql, "unlock tables");
        login_passwd();
        return;
    }
    if (!(row = mysql_fetch_row(result))) {
        elog("load_char: fetch_row returned NULL");
        mysql_free_result_cnt(result);
        mysql_query_con(&mysql, "unlock tables");
        login_failed();
        return;
    }

    if (!row[2] || !row[7]) {
        elog("load_char: row2 or row7 is NULL");
        mysql_free_result_cnt(result);
        mysql_query_con(&mysql, "unlock tables");
        login_failed();
        return;
    }

    sID = atoi(row[0]);
    ID = atoi(row[6]);
    logout_time = atoi(row[10]);

    if ((tmp = load_char_pwd(login.password, atoi(row[0]), logout_time, &timeleft))) {
        if (tmp == 1) xlog("password for ID=%d (%s) is wrong", ID, row[3]);
        else if (tmp == 2) xlog("account locked for ID=%d (%s)", ID, row[3]);
        else if (tmp == 3) xlog("account ipbanned for ID=%d (%s) (%d.%d.%d.%d)", ID, row[3], (login.ip >> 24) & 255, (login.ip >> 16) & 255, (login.ip >> 8) & 255, (login.ip >> 0) & 255);
        else if (tmp == 6) xlog("unpaid player limit reached ID=%d (%s)", ID, row[3]);
        else if (tmp == 7) xlog("timed ban for ID=%d (%s)", ID, row[3]);
        else if (tmp == 8) xlog("karma ban for ID=%d (%s)", ID, row[3]);
        else xlog("account not paid for for ID=%d (%s)", ID, row[3]);
        mysql_free_result_cnt(result);
        mysql_query_con(&mysql, "unlock tables");
        if (tmp == 1) {
            login_passwd();
            add_badpass_ip(&mysql, login.ip);
        } else if (tmp == 2) login_locked();
        else if (tmp == 3) login_iplocked();
        else if (tmp == 6) login_limited();
        else if (tmp == 7) login_timeban(timeleft);
        else if (tmp == 8) login_karma();
        else login_nopay();
        return;
    }

    if (nologin && !(atoi(row[11]) & CF_GOD)) {
        mysql_free_result_cnt(result);
        mysql_query_con(&mysql, "unlock tables");
        login_shutdown();
        return;
    }

    current = atoi(row[4]);
    was_in = atoi(row[5]);
    allowed = save_open_area(was_in);
    if (current == CLOSED_AREA) current = 0; // nobody is online there any more
    if (row[9]) current_mirror = atoi(row[9]);
    else current_mirror = 0;

    if (row[8]) mirror = atoi(row[8]);
    else mirror = 0;
    if (!mirror) {
        newmirror = 1;
        mirror = MIRROR_DEFAULT;
    }

    login.ID = ID;

    // is he supposed to be somewhere else?
    if (allowed != areaID) { // nope, send him to where he belongs
        mysql_free_result_cnt(result);
        if (newmirror) {
            snprintf(buf, sizeof(buf), "update chars set mirror=%d where ID=%d", mirror, ID);
            mysql_query_con(&mysql, buf);
            save_char_mirror_cnt++;
        }
        mysql_query_con(&mysql, "unlock tables");
        if (current) {
            if (check_area(current, current_mirror)) login_newarea(current, current_mirror);
            else login_newarea(-1, current_mirror);
        } else login_newarea(allowed, get_mirror(allowed, mirror));
        return;
    }

    // database thinks the player is currently online somewhere
    if (current) {
        if (current != areaID || current_mirror != areaM) { // online in a different area. send him there.
            mysql_free_result_cnt(result);
            if (newmirror) {
                snprintf(buf, sizeof(buf), "update chars set mirror=%d where ID=%d", mirror, ID);
                mysql_query_con(&mysql, buf);
                save_char_mirror_cnt++;
            }
            mysql_query_con(&mysql, "unlock tables");

            if (check_area(current, current_mirror)) login_newarea(current, current_mirror);
            else login_newarea(-1, current_mirror);
            return;
        }

        // he's supposed to be online here... we should simply set login.current and leave, instead of reading all the data.

        login.current = current;
    }

    tomirror = get_mirror(areaID, mirror);
    if (areaM != tomirror) {
        mysql_free_result_cnt(result);
        if (newmirror) {
            snprintf(buf, sizeof(buf), "update chars set mirror=%d where ID=%d", mirror, ID);
            mysql_query_con(&mysql, buf);
            save_char_mirror_cnt++;
        }
        mysql_query_con(&mysql, "unlock tables");
        login_newarea(allowed, tomirror);
        return;
    }
    len = mysql_fetch_lengths(result);

    if (*(unsigned int *)(row[2]) != COMPRESS_MAGIC) {
        // copy data to login structure
        login.chr = xcalloc(max(sizeof(struct character), len[1]), IM_DATABASE);
        login.itm = xmalloc(len[2], IM_DATABASE);
        login.ppd = xmalloc(len[7], IM_DATABASE);

        if (!login.chr || !login.itm || !login.ppd) {
            elog("memory low in load_char"); // !!! handle gracefully !!!
            exit(1);
        }

        login.chr_len = len[1];
        login.itm_len = len[2];
        login.ppd_len = len[7];

        if (row[1]) memcpy(login.chr, row[1], len[1]);
        else bzero(login.chr, sizeof(struct character));
        memcpy(login.itm, row[2], len[2]);
        memcpy(login.ppd, row[7], len[7]);
    } else {
        login.chr = xcalloc(max(sizeof(struct character), len[1]), IM_DATABASE);
        login.chr_len = len[1];
        login.itm = xmalloc(*(unsigned int *)(row[2] + 4), IM_DATABASE);
        login.ppd = xmalloc(*(unsigned int *)(row[7] + 4), IM_DATABASE);

        if (row[1]) memcpy(login.chr, row[1], len[1]);
        else bzero(login.chr, sizeof(struct character));
        login.itm_len = uncompress_string(login.itm, row[2], *(unsigned int *)(row[2] + 4));
        login.ppd_len = uncompress_string(login.ppd, row[7], *(unsigned int *)(row[7] + 4));
    }

    login.mirror = mirror;
    login.sID = sID;

    strcpy(login.name, row[3]);

    save_version = row[12] ? atoi(row[12]) : 0;

    mysql_free_result_cnt(result);

    // check the save format and upgrade older saves
    {
        struct save_blobs b = {login.chr, login.chr_len, login.itm, login.itm_len, login.ppd, login.ppd_len};
        const char *why = save_load_check(save_version, &b);

        if (why) {
            elog("load_char: cannot load %s (ID %d, save version %d, this server writes %d): %s", login.name, ID, save_version, SAVE_VERSION, why);
            xfree(login.chr);
            xfree(login.itm);
            xfree(login.ppd);
            mysql_query_con(&mysql, "unlock tables");
            login_badsave();
            return;
        }
        login.chr = b.chr;
        login.chr_len = b.chr_len;
        login.itm = b.itm;
        login.itm_len = b.itm_len;
        login.ppd = b.ppd;
        login.ppd_len = b.ppd_len;
    }
    save_leave_closed((struct character *)login.chr, was_in);

    // mark character as online in database
    snprintf(buf, sizeof(buf), "update chars set current_area=%d, current_mirror=%d, allowed_area=%d, login_time=%d where ID=%d",
             areaID,
             areaM,
             areaID,
             time_now,
             ID);

    load_char_cnt++;

    if (mysql_query_con(&mysql, buf)) {
        elog("Failed to update account %s (ID=%d) on login: Error: %s (%d)", login.name, ID, mysql_error(&mysql), mysql_errno(&mysql));
        mysql_query_con(&mysql, "unlock tables");

        login_failed();
        return;
    }
    mysql_query_con(&mysql, "unlock tables");

    if (!login.current) login.graves = graves_for(ID); // somebody who is still in the game was told already
    add_iplog(sID, login.ip);
    update_global_online();
    if (!login.current) market_loaded(ID); // the same for the market, and what was on its way to him waits again

    pthread_mutex_lock(&data_mutex);
    login.status = LS_CREATE;
    pthread_mutex_unlock(&data_mutex);
}

struct area {
    int server;
    int port;
    int status;
    int players;
};

static struct area area[MAXAREA][MAXMIRROR];

static void update_arealist(void) {
    char buf[256];
    MYSQL_RES *result;
    MYSQL_ROW row;
    unsigned int server, port, ID, mirror;
    int alive;

    snprintf(buf, sizeof(buf), "select ID,server,port,alive_time,mirror,players from area");
    if (mysql_query_con(&mysql, buf)) {
        elog("update_arealist: Could not read area table: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("update_arealist: Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    while ((row = mysql_fetch_row(result))) {
        if (!row[0] || !row[1] || !row[2] || !row[3] || !row[4]) {
            elog("update_arealist: Incomplete row: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
            continue;
        }

        ID = atoi(row[0]);
        server = strtoul(row[1], (char **)NULL, 10);
        port = atoi(row[2]);
        alive = atoi(row[3]);
        mirror = atoi(row[4]);

        if (ID < 1 || ID >= MAXAREA) {
            elog("update_arealist: got weird ID %d, ignoring", ID);
            continue;
        }
        if (mirror < 1 || mirror >= MAXMIRROR) {
            elog("update_arealist: got weird mirror %d, ignoring", mirror);
        }

        if (mirror < 1 || mirror >= MAXMIRROR) continue;

        area[ID][mirror].server = server;
        area[ID][mirror].players = row[5] ? atoi(row[5]) : 0;
        area[ID][mirror].port = port;
        if (time_now - alive < 60 * 5) area[ID][mirror].status = 1;
        else area[ID][mirror].status = 0;
    }
    mysql_free_result_cnt(result);

    if (mysql_query_con(&mysql, "select val from vars where name='cur_on'")) {
        elog("update_arealist: Could not read cur_on: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }
    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("update_arealist: Failed to store result(2): Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }
    if ((row = mysql_fetch_row(result)) && row[0]) global_online = atoi(row[0]);
    mysql_free_result_cnt(result);
}

int check_area(int ID, int mirror) {
    if (ID < 1 || ID >= MAXAREA) {
        elog("check_area: got weird ID %d, ignoring", ID);
        return 0;
    }
    if (mirror < 1 || mirror >= MAXMIRROR) {
        elog("check_area: got weird mirror %d, ignoring", mirror);
        return 0;
    }
    if (area[ID][mirror].status == 1) return 1;
    else return 0;
}

int get_mirror(int ID, int mirror) {
    int n, running[MAXMIRROR], players[MAXMIRROR];

    if (ID < 1 || ID >= MAXAREA) {
        elog("get_mirror: got weird ID %d, ignoring", ID);
        return 0;
    }
    if (mirror < 1 || mirror >= MAXMIRROR) {
        elog("get_mirror: got weird mirror %d, ignoring", mirror);
        return 0;
    }

    for (n = 0; n < MAXMIRROR; n++) {
        running[n] = n > 0 && area[ID][n].status == 1;
        players[n] = area[ID][n].players;
    }

    return mirror_choose(mirror, running, players, MAXMIRROR, config_data.mirror_cap);
}

int get_area(int ID, int mirror, int *pserver, int *pport) {
    int tomirror;

    if (ID < 1 || ID >= MAXAREA) {
        elog("get_area: got weird ID %d, ignoring", ID);
        return 0;
    }
    if (mirror < 1 || mirror >= MAXMIRROR) {
        elog("get_area: got weird mirror %d, ignoring", mirror);
        return 0;
    }
    if (!(tomirror = get_mirror(ID, mirror))) return 0;

    if (pserver) *pserver = area[ID][tomirror].server;
    if (pport) *pport = area[ID][tomirror].port;

    return 1;
}

void db_lookup_id(char *tID) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    char buf[256], name[80];
    unsigned int ID;

    ID = strtoul(tID, (char **)NULL, 10);

    // avoid suplicate lookups
    if (lookup_ID(NULL, ID)) return;

    snprintf(buf, sizeof(buf), "select name from chars where ID=%d", ID);

    if (mysql_query_con(&mysql, buf)) {
        elog("Failed to lookup ID: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if ((row = mysql_fetch_row(result)) && row[0]) {

        strncpy(name, row[0], 40);
        name[39] = 0;

        mysql_free_result_cnt(result);

        lookup_add_cache(ID, name);

        return;
    }

    mysql_free_result_cnt(result);

    lookup_add_cache(ID, NULL);
}

void db_lookup_name(char *name) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    char buf[256], realname[80];
    int ID;

    // avoid suplicate lookups
    if (lookup_name(name, NULL)) return;

    char ename[2 * 40 + 1];
    snprintf(buf, sizeof(buf), "select ID,name from chars where name='%s'", sql_esc(ename, sizeof(ename), name));

    if (mysql_query_con(&mysql, buf)) {
        elog("Failed to lookup name: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if ((row = mysql_fetch_row(result)) && row[0] && row[1]) {

        ID = strtoul(row[0], (char **)NULL, 10);
        strncpy(realname, row[1], 40);
        realname[39] = 0;

        mysql_free_result_cnt(result);

        lookup_add_cache(ID, realname);

        return;
    }

    mysql_free_result_cnt(result);

    lookup_add_cache(-1, name);

    return;
}

void check_task(void) {
    char buf[256];
    MYSQL_RES *result;
    MYSQL_ROW row;
    int del, ID;

    // get a write lock on task and chars table
    if (mysql_query_con(&mysql, "lock tables task write, chars write")) {
        elog("Failed to lock task table: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    snprintf(buf, sizeof(buf), "select ID,content from task");

    if (mysql_query_con(&mysql, buf)) {
        elog("Failed to get content from task: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    while ((row = mysql_fetch_row(result)) && row[0] && row[1]) {
        ID = atoi(row[0]);

        xlog("processing task %d", ID);
        del = process_task(row[1]);
        if (del) {
            snprintf(buf, sizeof(buf), "delete from task where ID=%d", ID);

            if (mysql_query_con(&mysql, buf)) {
                elog("Failed to delete task from task: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
            } else xlog("deleted task %d, done", ID);
        }
    }

    mysql_free_result_cnt(result);

    mysql_query_con(&mysql, "unlock tables");
}

void db_lastseen(char *suID, char *srID) {
    char buf[256];
    MYSQL_RES *result;
    MYSQL_ROW row;
    int t, uID, rID, cl;

    uID = atoi(suID);
    rID = atoi(srID);

    snprintf(buf, sizeof(buf), "select name,login_time,logout_time,class,creation_time from chars where ID=%d", uID);

    if (mysql_query_con(&mysql, buf)) {
        elog("Failed to get times from chars: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if ((row = mysql_fetch_row(result)) && row[0] && row[1] && row[2] && row[3] && row[4]) {
        cl = atoi(row[3]);
        if (cl & CF_GOD) {
            tell_chat(0, rID, 1, "%s was seen quite recently.", row[0]);
        } else {
            t = time_now - max(max(atoi(row[1]), atoi(row[2])), atoi(row[4]));
            tell_chat(0, rID, 1, "%s was last seen %d days, %d hours, %d minutes ago.", row[0], t / (60 * 60 * 24), (t / (60 * 60)) % 24, (t / 60) % 60);
        }
    }

    mysql_free_result_cnt(result);
}

void db_read_clanlog(char *query) {
    char clan_name[80];
    MYSQL_RES *result;
    MYSQL_ROW row;
    int cnID, date, cnr, serial, cnt = 0;
    struct tm *tm;

    if (mysql_query_con(&mysql, query)) {
        elog("Failed to read clanlog: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    // 0    1      2    3	 4
    //%d,clan,serial,time,text
    while ((row = mysql_fetch_row(result)) && row[0] && row[1] && row[2] && row[3] && row[4]) {
        cnID = atoi(row[0]);
        date = atoi(row[3]);

        cnr = atoi(row[1]);
        serial = atoi(row[2]);
        if (clan_serial(cnr) == serial && get_clan_name(cnr)) strcpy(clan_name, get_clan_name(cnr));
        else snprintf(clan_name, sizeof(clan_name), "Former clan %d", cnr);

        tm = localtime((time_t *)&date);

        cnt++;
        if (cnt > 50) {
            tell_chat(0, cnID, 1, "Not all entries displayed. Use the same query with -s %d to continue the listing.", (time_now - date + 60 * 60 - 1) / (60 * 60));
            break;
        }

        tell_chat(0, cnID, 1, "At %02d:%02d on %02d/%02d/%02d, %s: %s",
                  tm->tm_hour,
                  tm->tm_min,
                  tm->tm_mon + 1,
                  tm->tm_mday,
                  tm->tm_year % 100,
                  clan_name,
                  row[4]);
    }
    mysql_free_result_cnt(result);

    if (cnt == 0) {
        cnID = atoi(query + 6);
        tell_chat(0, cnID, 1, "No matching records.");
    }
}

void db_exterminate(char *who, char *desc) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    char buf[512], buf2[256];
    int sID, masterID, victimID, nrc, nrb;

    masterID = atoi(who);
    victimID = atoi(who + 11);

    snprintf(buf, sizeof(buf), "select sID from chars where ID=%d", victimID);
    if (mysql_query(&mysql, buf)) {
        elog("db_exterm6: select: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result(&mysql))) {
        elog("db_exterm7: store: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(row = mysql_fetch_row(result))) { // found suitable entry
        elog("db_exterm8: fetch row returned NULL!");
        mysql_free_result(result);
        return;
    }
    if (!row[0]) {
        elog("db_exterm8: row[0] is NULL!");
        mysql_free_result(result);
        return;
    }
    sID = atoi(row[0]);
    mysql_free_result(result);

    snprintf(buf, sizeof(buf), "update account set banned='Y' where ID=%d", sID);
    if (mysql_query_con(&mysql, buf)) {
        elog("exterminate: Failed to lock account: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
    }
    nrc = mysql_affected_rows(&mysql);

    snprintf(buf, sizeof(buf), "insert ipban select 0,ip,%d,%d,%d from iplog where iplog.sID=%d",
             time_now,
             time_now + 60 * 60 * 24 * 7 * 4,
             sID,
             sID);
    if (mysql_query_con(&mysql, buf)) {
        elog("exterminate: Failed to insert bans: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
    }
    nrb = mysql_affected_rows(&mysql);

    db_escape(buf2, desc, strlen(desc));
    snprintf(buf, sizeof(buf), "insert sub_note values(0,%d,%d,%d,'%s')", sID, NOTE_WARN, time_now, buf2);
    if (mysql_query(&mysql, buf)) {
        elog("db_punish5: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    tell_chat(0, masterID, 1, "Locked %d account and %d IP addresses.", nrc, nrb);

    snprintf(buf, sizeof(buf), "%10d", sID);
    server_chat(1037, buf);
}

void db_rename(char *name, char *master_to) {
    int masterID, nr, len;
    char query[256], to[256], *ptr;

    masterID = atoi(master_to);
    strcpy(to, master_to + 11);

    for (ptr = to, len = 0; *ptr; ptr++, len++) {
        if (len == 0) *ptr = toupper(*ptr);
        else *ptr = tolower(*ptr);
        if (!isalpha(*ptr)) {
            tell_chat(0, masterID, 1, "Illegal name.");
            return;
        }
    }
    if (len < 3 || len > 35) {
        tell_chat(0, masterID, 1, "Name too long or too short.");
        return;
    }

    char eto[2 * 40 + 1], ename[2 * 40 + 1];
    snprintf(query, sizeof(query), "update chars set name='%s' where name='%s'", sql_esc(eto, sizeof(eto), to), sql_esc(ename, sizeof(ename), name));
    if (mysql_query_con(&mysql, query)) {
        tell_chat(0, masterID, 1, "Failed to change name: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    nr = mysql_affected_rows(&mysql);

    if (nr) tell_chat(0, masterID, 1, "Changed %s to %s. The change will be visible after the next login.", name, to);
    else tell_chat(0, masterID, 1, "Didn't work, most probable cause: %s not found.", name);
}

void db_rescue_char(char *IDstring) {
    int ID;
    MYSQL_RES *result;
    MYSQL_ROW row;
    unsigned char cbuf[sizeof(struct character) * 2];
    char buf[256 + sizeof(cbuf)];
    int current_area, allowed_area, mirror, current_mirror, sID, time_dead, was_in, was_in_mirror;
    struct character *tmp;
    unsigned long *len;

    ID = atoi(IDstring);
    elog("db_rescue_char %d", ID);

    // lock character table to avoid misshap
    if (mysql_query_con(&mysql, "lock tables chars write, depot write, area read")) {
        elog("Failed to lock chars: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    // read the data we need
    //                  0   1            2            3      4		5
    snprintf(buf, sizeof(buf), "select chr,current_area,allowed_area,mirror,current_mirror,sID from chars where ID=%d", ID);
    if (mysql_query_con(&mysql, buf)) {
        elog("Failed to select char ID=%d: Error: %s (%d)", ID, mysql_error(&mysql), mysql_errno(&mysql));
        mysql_query_con(&mysql, "unlock tables");
        return;
    }
    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        mysql_query_con(&mysql, "unlock tables");
        return;
    }
    if (mysql_num_rows(result) == 0) {
        elog("char to rescue not found");
        mysql_free_result_cnt(result);
        mysql_query_con(&mysql, "unlock tables");
        return;
    }
    if (!(row = mysql_fetch_row(result))) {
        elog("rescue_char: fetch_row returned NULL");
        mysql_free_result_cnt(result);
        mysql_query_con(&mysql, "unlock tables");
        return;
    }
    if (!row[0] || !row[1] || !row[2] || !row[3] || !row[4]) {
        elog("rescue_char: one of the values NULL");
        mysql_free_result_cnt(result);
        mysql_query_con(&mysql, "unlock tables");
        return;
    }

    len = mysql_fetch_lengths(result);

    if (len[0] != sizeof(struct character)) {
        mysql_free_result_cnt(result);
        mysql_query_con(&mysql, "unlock tables");
        xlog("rescue: char size wrong");
        return;
    }

    current_area = atoi(row[1]);
    allowed_area = atoi(row[2]);
    mirror = atoi(row[3]);
    current_mirror = atoi(row[4]);
    sID = atoi(row[5]);
    was_in = current_area;
    was_in_mirror = current_mirror;
    tmp = (void *)(row[0]);

    if (current_area) {
        snprintf(buf, sizeof(buf), "select alive_time from area where ID=%d and mirror=%d", current_area, current_mirror);
        if (mysql_query_con(&mysql, buf)) {
            elog("Failed to area ID=%d: Error: %s (%d)", current_area, mysql_error(&mysql), mysql_errno(&mysql));
            mysql_query_con(&mysql, "unlock tables");
            return;
        }
        if (!(result = mysql_store_result_cnt(&mysql))) {
            elog("Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
            mysql_query_con(&mysql, "unlock tables");
            return;
        }
        if (!(row = mysql_fetch_row(result))) {
            elog("rescue_char: fetch_row returned NULL");
            mysql_free_result_cnt(result);
            mysql_query_con(&mysql, "unlock tables");
            return;
        }
        if (!row[0]) {
            elog("rescue_char: one of the values NULL");
            mysql_free_result_cnt(result);
            mysql_query_con(&mysql, "unlock tables");
            return;
        }
        time_dead = time_now - atoi(row[0]);
        mysql_free_result_cnt(result);

        if (time_dead < 60 * 5) { // is the area alive? then don't rescue.
            elog("trying to rescue char to alive area: %s from %d (%d)", tmp->name, allowed_area, time_dead);
            mysql_query_con(&mysql, "unlock tables");
            return;
        }
    }

    mysql_free_result_cnt(result);

    if (get_area(3, mirror, NULL, NULL)) {
        current_area = 0;
        current_mirror = 0;
        tmp->restx = tmp->tmpx = 167;
        tmp->resty = tmp->tmpy = 188;
        tmp->resta = tmp->tmpa = allowed_area = 3;
    } else if (get_area(1, mirror, NULL, NULL)) {
        current_area = 0;
        current_mirror = 0;
        tmp->restx = tmp->tmpx = 126;
        tmp->resty = tmp->tmpy = 179;
        tmp->resta = tmp->tmpa = allowed_area = 1;
    } else {
        mysql_query_con(&mysql, "unlock tables");
        xlog("cannot rescue, area 1 and 3 are down too");
        return;
    }

    db_escape(cbuf, (void *)tmp, sizeof(struct character));
    snprintf(buf, sizeof(buf), "update chars set current_area=%d,allowed_area=%d,current_mirror=%d,chr='%s' where ID=%d",
             current_area,
             allowed_area,
             current_mirror,
             cbuf,
             ID);

    if (mysql_query_con(&mysql, buf)) {
        elog("rescue_char: Could not write char: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        mysql_query_con(&mysql, "unlock tables");
        return;
    }

    // the stash of the account only if the area that is gone had it
    snprintf(buf, sizeof(buf), "update depot set area=-1,mirror=-1,cID=-1 where ID=%d and area=%d and mirror=%d", sID, was_in, was_in_mirror);
    if (mysql_query_con(&mysql, buf)) {
        elog("rescue_char: Could not write depot: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        mysql_query_con(&mysql, "unlock tables");
        return;
    }
    elog("rescued %d to %d", ID, allowed_area);
    mysql_query_con(&mysql, "unlock tables");
}

int db_set_stat(char *name, int mod, int value) {
    char query[256];

    snprintf(query, sizeof(query), "replace stats set name='%s%03d', value=%d", name, mod, value);
    if (mysql_query_con(&mysql, query)) {
        elog("set_stat: Could not replace: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    return 1;
}

int db_add_stat(char *name, int mod, int value) {
    char query[256];

    // try update first (ie real add)
    snprintf(query, sizeof(query), "update stats set value=value+%d where name='%s%03d'", value, name, mod);
    if (mysql_query_con(&mysql, query)) {
        elog("add_stat: Could not update1: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    if (mysql_affected_rows(&mysql)) return 1;

    // try create next
    snprintf(query, sizeof(query), "insert stats set name='%s%03d',value=%d", name, mod, value);
    if (!mysql_query_con(&mysql, query)) return 1;

    // try update again, we assume sombody created the name in the meantime
    snprintf(query, sizeof(query), "update stats set value=value+%d where name='%s%03d'", value, name, mod);
    if (mysql_query_con(&mysql, query)) {
        elog("add_stat: Could not update2: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    return 1;
}

int db_max_stat(char *name, int mod, int value) {
    char query[256];

    // try update first (ie real add)
    snprintf(query, sizeof(query), "update stats set value=greatest(value,%d) where name='%s%03d'", value, name, mod);
    if (mysql_query_con(&mysql, query)) {
        elog("add_stat: Could not update1: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    if (mysql_affected_rows(&mysql)) return 1;

    // try create next
    snprintf(query, sizeof(query), "insert stats set name='%s%03d',value=%d", name, mod, value);
    if (!mysql_query_con(&mysql, query)) return 1;

    // try update again, we assume sombody created the name in the meantime
    snprintf(query, sizeof(query), "update stats set value=greatest(value,%d) where name='%s%03d'", value, name, mod);
    if (mysql_query_con(&mysql, query)) {
        elog("add_stat: Could not update2: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    return 1;
}

int db_reset_stat(char *name, int mod) {
    char query[256];

    snprintf(query, sizeof(query), "update stats set value=0 where name='%s%03d'", name, mod);
    if (mysql_query_con(&mysql, query)) {
        elog("set_stat: Could not replace: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }
    return 1;
}

void db_stat_update(void) {
    int diff, now, reset;
    static int lastticker = 0;
    static int lastreseth = 0;
    static int lastresetd = 0;
    static int lastresetw = 0;
    struct tm tm;
    char date[20], buf[256];

    diff = ticker - lastticker;
    now = time_now;

    db_add_stat("PLRONH", (now / 60 / 60) % (24 * 7), online * diff / TICKS);
    reset = ((now / 60 / 60) + 2) % (24 * 7);
    if (reset != lastreseth) {
        db_reset_stat("PLRONH", reset);
        lastreseth = reset;
    }

    db_add_stat("PLROND", (now / 60 / 60 / 24) % (365), online * diff / TICKS);
    reset = ((now / 60 / 60 / 24) + 2) % (365);
    if (reset != lastresetd) {
        db_reset_stat("PLROND", reset);
        lastresetd = reset;
    }

    db_add_stat("PLRONW", (now / 60 / 60 / 24 / 7) % (52 * 4), online * diff / TICKS);
    reset = ((now / 60 / 60 / 24 / 7) + 2) % (52 * 4);
    if (reset != lastresetw) {
        db_reset_stat("PLRONW", reset);
        lastresetw = reset;
    }

    lastticker = ticker;

    tm = *localtime((time_t *)&time_now);

    if (summary_query_hour != tm.tm_hour) {
        summary_query_hour = tm.tm_hour;

        snprintf(date, sizeof(date), "D%02d%02d%02d", tm.tm_year % 100, tm.tm_mon + 1, tm.tm_mday);

        snprintf(buf, sizeof(buf), "insert ignore summary set name='%s'", date);
        add_query(DT_QUERY, buf, "create new summary entry", 0);

        snprintf(buf, sizeof(buf), "update summary set db_query_cnt=db_query_cnt+%d, db_query_time=db_query_time+%d, db_query_long=greatest(db_query_long,%d) where name='%s'",
                 summary_query_cnt,
                 (int)(summary_query_time / (1000 * 100ll)),
                 (int)(summary_query_long / (10ll)),
                 date);
        add_query(DT_QUERY, buf, "update summary with database stats", 0);

        summary_query_cnt = 0;
        summary_query_time = 0;
        summary_query_long = 0;
    }
}

void db_lockname(char *name, char *master) {
    int masterID, nr, len;
    char query[256], *ptr;

    masterID = atoi(master);

    for (ptr = name, len = 0; *ptr; ptr++, len++) {
        *ptr = tolower(*ptr);
        if (!isalpha(*ptr)) {
            tell_chat(0, masterID, 1, "Illegal name.");
            return;
        }
    }
    if (len < 3 || len > 35) {
        tell_chat(0, masterID, 1, "Name too long or too short.");
        return;
    }

    char ename[2 * 40 + 1];
    snprintf(query, sizeof(query), "insert badname values(0,'%s')", sql_esc(ename, sizeof(ename), name));
    if (mysql_query_con(&mysql, query)) {
        tell_chat(0, masterID, 1, "Failed to insert name: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    nr = mysql_affected_rows(&mysql);

    if (nr) tell_chat(0, masterID, 1, "Added %s to bad name database.", name);
    else tell_chat(0, masterID, 1, "Didn't work, most probable cause: %s already in bad name database.", name);
}

void db_unlockname(char *name, char *master) {
    int masterID, nr, len;
    char query[256], *ptr;

    masterID = atoi(master);

    for (ptr = name, len = 0; *ptr; ptr++, len++) {
        *ptr = tolower(*ptr);
        if (!isalpha(*ptr)) {
            tell_chat(0, masterID, 1, "Illegal name.");
            return;
        }
    }
    if (len < 3 || len > 35) {
        tell_chat(0, masterID, 1, "Name too long or too short.");
        return;
    }

    char ename[2 * 40 + 1];
    snprintf(query, sizeof(query), "delete from badname where badname.bad='%s'", sql_esc(ename, sizeof(ename), name));
    if (mysql_query_con(&mysql, query)) {
        tell_chat(0, masterID, 1, "Failed to delete name: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    nr = mysql_affected_rows(&mysql);

    if (nr) tell_chat(0, masterID, 1, "Deleted %s from bad name database.", name);
    else tell_chat(0, masterID, 1, "Didn't work, most probable cause: %s not in bad name database.", name);
}

//--------- clubs -----------

struct club club[MAXCLUB];

int db_create_club(int cnr) {
    char buf[512];

    char ename[2 * sizeof(club[0].name) + 1];
    snprintf(buf, sizeof(buf), "insert clubs values(%d,'%s',%d,%d,%d)", cnr, sql_esc(ename, sizeof(ename), club[cnr].name), club[cnr].paid, club[cnr].money, club[cnr].serial);
    add_query(DT_QUERY, buf, "create club", 0);

    return 0;
}

void db_read_clubs(void) {
    char name[80];
    int ID, money, paid, serial;
    MYSQL_RES *result;
    MYSQL_ROW row;
    extern int club_update_done;

    if (mysql_query_con(&mysql, "select * from clubs")) {
        elog("read_clubs: Could not read clubs table: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("read_clubs: Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    while ((row = mysql_fetch_row(result))) {
        if (!row[0] || !row[1] || !row[2] || !row[3] || !row[4]) {
            elog("read_clubs: Incomplete row: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
            continue;
        }

        ID = atoi(row[0]);
        strncpy(name, row[1], 75);
        name[75] = 0;
        paid = atoi(row[2]);
        money = atoi(row[3]);
        serial = atoi(row[4]);

        if (ID < 1 || ID >= MAXCLUB) {
            elog("read_clubs: got weird ID %d, ignoring", ID);
            continue;
        }
        strcpy(club[ID].name, name);
        club[ID].money = money;
        club[ID].paid = paid;
        club[ID].serial = serial;
    }

    mysql_free_result_cnt(result);

    club_update_done = 1;
}

void db_update_club(int cnr) { exchange_save_club(cnr); }

void schedule_clubs(void) {
    add_query(DT_CLUBS, NULL, "read club", 0);
}

// clans

extern struct clan clan[];

void db_read_clans(void) {
    int ID;
    MYSQL_RES *result;
    MYSQL_ROW row;
    extern int clan_update_done;

    if (mysql_query_con(&mysql, "select ID,data from clans")) {
        elog("read_clans: Could not read table: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("read_clans: Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    while ((row = mysql_fetch_row(result))) {
        if (!row[0]) {
            elog("read_clans: Incomplete row: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
            continue;
        }

        ID = atoi(row[0]);

        if (ID < 1 || ID >= MAXCLAN) {
            elog("read_clans: got weird ID %d, ignoring", ID);
            continue;
        }

        bzero(&clan[ID], sizeof(struct clan));
        if (row[1]) {
            memcpy(&clan[ID], row[1], sizeof(struct clan));
        }
    }

    mysql_free_result_cnt(result);

    clan_update_done = 1;
}

void db_read_clan_membercount(int cnr) {
    int cnt;
    MYSQL_RES *result;
    MYSQL_ROW row;
    char buf[256];
    extern int this_clan_changed[MAXCLAN];

    if (cnr < 1 || cnr >= MAXCLAN) return;

    snprintf(buf, sizeof(buf), "select count(*) from chars where clan=%d and clan_serial=%d", cnr, clan_serial(cnr));

    if (mysql_query_con(&mysql, buf)) {
        elog("read_clan_membercount: Could not read table: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result_cnt(&mysql))) {
        elog("read_clan_membercount: Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if ((row = mysql_fetch_row(result))) {
        if (!row[0]) {
            elog("read_clan_membercount: Incomplete row: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        } else {
            cnt = atoi(row[0]);
            if (clan[cnr].status.members != cnt) {
                xlog("clan %s now has %d members (was %d).", clan[cnr].name, cnt, clan[cnr].status.members);
                clan[cnr].status.members = cnt;
                this_clan_changed[cnr] = 1;
            }
        }
    } else elog("read_clan_membercount did not return a row");

    mysql_free_result_cnt(result);
}

void db_update_clan(int cnr) { exchange_save_clan(cnr); }

void schedule_clans(void) {
    add_query(DT_CLANS, NULL, "read clans", 0);
}

void schedule_clan_membercount(int cnr) {
    char buf[80];

    snprintf(buf, sizeof(buf), "%d", cnr);
    add_query(DT_CLANMEMBERS, buf, "read clan membercount", 0);
}

void add_iplog(int ID, unsigned int ip) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    char buf[256];

    snprintf(buf, sizeof(buf), "select ID,use_count from iplog where ip=%u and sID=%u", ip & 0xffffff00, ID);

    if (mysql_query(&mysql, buf)) {
        elog("insert iplog: select: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result(&mysql))) {
        elog("insert iplog: store: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if ((row = mysql_fetch_row(result))) { // found suitable entry
        int use_count, logID;

        // read the row before freeing the result it lives in
        use_count = atoi(row[1]);
        logID = atoi(row[0]);
        mysql_free_result(result);

        snprintf(buf, sizeof(buf), "update iplog set use_time=%d,use_count=%d where ID=%d", (int)time(NULL), use_count + 1, logID);
    } else { // no suitable entry found
        mysql_free_result(result);

        snprintf(buf, sizeof(buf), "insert into iplog values(0,%u,%d,1,%d)", ip & 0xffffff00, (int)time(NULL), ID);
    }

    if (mysql_query(&mysql, buf)) {
        elog("insert/update: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }
}

int isbanned_iplog(int ip) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    int flag = 0;
    char buf[256];

    snprintf(buf, sizeof(buf), "select ID from ipban where ip=%u and valid>%d limit 1", ip & 0xffffff00, time_now);

    if (mysql_query(&mysql, buf)) {
        elog("<p>select: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 1;
    }

    if (!(result = mysql_store_result(&mysql))) {
        elog("store: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return 1;
    }

    if ((row = mysql_fetch_row(result))) {
        flag = 1;
    }
    mysql_free_result(result);

    return flag;
}

void db_punish(char *who, char *desc) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    char buf[512], buf2[256];
    int karma, bantime, sID, masterID, victimID;

    masterID = atoi(who);
    victimID = atoi(who + 11);

    snprintf(buf, sizeof(buf), "select sID from chars where ID=%d", victimID);
    if (mysql_query(&mysql, buf)) {
        elog("db_punish6: select: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result(&mysql))) {
        elog("db_punish7: store: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(row = mysql_fetch_row(result))) { // found suitable entry
        elog("db_punish8: fetch row returned NULL!");
        mysql_free_result(result);
        return;
    }
    if (!row[0]) {
        elog("db_punish8: row[0] is NULL!");
        mysql_free_result(result);
        return;
    }
    sID = atoi(row[0]);
    mysql_free_result(result);

    if (mysql_query(&mysql, "lock tables account write")) {
        elog("db_punish1: lock: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    snprintf(buf, sizeof(buf), "select karma from account where ID=%d", sID);
    if (mysql_query(&mysql, buf)) {
        elog("db_punish2: select: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        mysql_query(&mysql, "unlock tables");
        return;
    }

    if (!(result = mysql_store_result(&mysql))) {
        elog("db_punish3: store: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        mysql_query(&mysql, "unlock tables");
        return;
    }

    if (!(row = mysql_fetch_row(result))) { // found suitable entry
        elog("db_punish4: fetch row returned NULL!");
        mysql_free_result(result);
        mysql_query(&mysql, "unlock tables");
        return;
    }

    if (row[0]) karma = atoi(row[0]);
    else karma = 0;
    mysql_free_result(result);

    switch (karma) {
    case 0:
        bantime = 60 * 60;
        break; // 1h
    case 1:
        bantime = 60 * 60 * 2;
        break; // 2h
    case 2:
        bantime = 60 * 60 * 4;
        break; // 4h
    case 3:
        bantime = 60 * 60 * 8;
        break; // 8h
    case 4:
        bantime = 60 * 60 * 12;
        break; // 12h
    case 5:
        bantime = 60 * 60 * 24;
        break; // 1d
    case 6:
        bantime = 60 * 60 * 24 * 2;
        break; // 2d
    case 7:
        bantime = 60 * 60 * 24 * 4;
        break; // 4d
    case 8:
        bantime = 60 * 60 * 24 * 8;
        break; // 8d
    default:
        bantime = 60 * 60 * 24 * 14;
        break; // 14d
    }

    snprintf(buf, sizeof(buf), "update account set karma=%d, banned_till=%d where ID=%d", karma + 1, time_now + bantime, sID);
    if (mysql_query(&mysql, buf)) {
        elog("db_punish5: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        mysql_query(&mysql, "unlock tables");
        return;
    }
    mysql_query(&mysql, "unlock tables");

    db_escape(buf2, desc, strlen(desc));
    snprintf(buf, sizeof(buf), "insert sub_note values(0,%d,%d,%d,'%s')", sID, NOTE_PUNISH, time_now, buf2);
    if (mysql_query(&mysql, buf)) {
        elog("db_punish5: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    tell_chat(0, masterID, 1, "Punishment executed: %s, banned for %d hours.", desc, bantime / 60 / 60);

    snprintf(buf, sizeof(buf), "%10d", sID);
    server_chat(1037, buf);
}

void db_warn(char *who, char *desc) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    char buf[512], buf2[256];
    int sID, masterID, victimID;

    masterID = atoi(who);
    victimID = atoi(who + 11);

    snprintf(buf, sizeof(buf), "select sID from chars where ID=%d", victimID);
    if (mysql_query(&mysql, buf)) {
        elog("db_warn6: select: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result(&mysql))) {
        elog("db_warn7: store: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(row = mysql_fetch_row(result))) { // found suitable entry
        elog("db_warn8: fetch row returned NULL!");
        mysql_free_result(result);
        return;
    }
    if (!row[0]) {
        elog("db_warn8: row[0] is NULL!");
        mysql_free_result(result);
        return;
    }
    sID = atoi(row[0]);
    mysql_free_result(result);

    db_escape(buf2, desc, strlen(desc));

    snprintf(buf, sizeof(buf), "insert sub_note values(0,%d,%d,%d,'%s')", sID, NOTE_WARN, time_now, buf2);
    if (mysql_query(&mysql, buf)) {
        elog("db_warn5: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    tell_chat(0, masterID, 1, "Warning executed: %s.", desc);
}

void db_readnotes(int masterID, int victimID) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    struct tm *tm;
    char buf[256];
    int sID, kind, date, flag = 1;

    snprintf(buf, sizeof(buf), "select sID from chars where ID=%d", victimID);
    if (mysql_query(&mysql, buf)) {
        elog("db_readnotes6: select: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result(&mysql))) {
        elog("db_readnotes7: store: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(row = mysql_fetch_row(result))) { // found suitable entry
        elog("db_readnotes8: fetch row returned NULL!");
        mysql_free_result(result);
        return;
    }
    if (!row[0]) {
        elog("db_readnotes8: row[0] is NULL!");
        mysql_free_result(result);
        return;
    }
    sID = atoi(row[0]);
    mysql_free_result(result);

    snprintf(buf, sizeof(buf), "select kind,date,note from sub_note where sID=%d order by date", sID);
    if (mysql_query(&mysql, buf)) {
        elog("db_readnotes1: select: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result(&mysql))) {
        elog("db_readnotes2: store: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    while ((row = mysql_fetch_row(result))) { // found suitable entry

        if (row[0]) kind = atoi(row[0]);
        else continue;
        if (row[1]) date = atoi(row[1]);
        else date = 0;

        tm = localtime((time_t *)&date);

        switch (kind) {
        case NOTE_WARN:
        case NOTE_PUNISH:
            break;
        default:
            continue;
        }

        tell_chat(0, masterID, 1, "%s on %02d.%02d.%02d %02d:%02d:%02d",
                  row[2],
                  tm->tm_mday,
                  tm->tm_mon + 1,
                  tm->tm_year % 100,
                  tm->tm_hour,
                  tm->tm_min,
                  tm->tm_sec);
        flag = 0;
    }
    mysql_free_result(result);

    if (flag) {
        tell_chat(0, masterID, 1, "No criminal record.");
    }
}

void db_karmalog(int masterID) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    struct tm *tm;
    char buf[256];
    int kind, date, flag = 1;

    snprintf(buf, sizeof(buf), "select kind,date,note from sub_note where date>%d and kind>=2 and kind<=3 order by date desc limit 50", time_now - 60 * 60 * 12);
    if (mysql_query(&mysql, buf)) {
        elog("db_readnotes1: select: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result(&mysql))) {
        elog("db_readnotes2: store: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    tell_chat(0, masterID, 1, "Criminal activity in the last 12 hours:");
    while ((row = mysql_fetch_row(result))) { // found suitable entry

        if (row[0]) kind = atoi(row[0]);
        else continue;
        if (row[1]) date = atoi(row[1]);
        else date = 0;

        tm = localtime((time_t *)&date);

        switch (kind) {
        case NOTE_WARN:
        case NOTE_PUNISH:
            break;
        default:
            continue;
        }

        tell_chat(0, masterID, 1, "%s on %02d.%02d.%02d %02d:%02d:%02d",
                  row[2],
                  tm->tm_mday,
                  tm->tm_mon + 1,
                  tm->tm_year % 100,
                  tm->tm_hour,
                  tm->tm_min,
                  tm->tm_sec);
        flag = 0;
    }
    mysql_free_result(result);

    if (flag) {
        tell_chat(0, masterID, 1, "No offenses.");
    }
}

void db_plr_notes(int victimID, int sID) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    struct tm *tm;
    char buf[256];
    int kind, date, flag = 1;

    snprintf(buf, sizeof(buf), "select kind,date,note from sub_note where sID=%d and date>%d order by date", sID, time_now - 60 * 60 * 24 * 28);
    if (mysql_query(&mysql, buf)) {
        elog("db_plr_notes1: select: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result(&mysql))) {
        elog("db_plr_notes2: store: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    while ((row = mysql_fetch_row(result))) { // found suitable entry

        if (row[0]) kind = atoi(row[0]);
        else continue;
        if (row[1]) date = atoi(row[1]);
        else date = 0;

        tm = localtime((time_t *)&date);

        switch (kind) {
        case NOTE_WARN:
        case NOTE_PUNISH:
        case NOTE_TOUSER:
            break;
        default:
            continue;
        }

        if (flag) tell_chat(0, victimID, 1, "\260c3Notes, warnings and punishments in the last 28 days:\260c0");

        tell_chat(0, victimID, 1, "%s on %02d.%02d.%02d %02d:%02d:%02d",
                  row[2],
                  tm->tm_mday,
                  tm->tm_mon + 1,
                  tm->tm_year % 100,
                  tm->tm_hour,
                  tm->tm_min,
                  tm->tm_sec);
        flag = 0;
    }
    mysql_free_result(result);
}

void db_showalts(int masterID, int victimID) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    char buf[256];
    int val, sID, t, a;

    snprintf(buf, sizeof(buf), "select sID from chars where ID=%d", victimID);
    if (mysql_query(&mysql, buf)) {
        elog("db_showalts6: select: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result(&mysql))) {
        elog("db_showalts7: store: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(row = mysql_fetch_row(result))) { // found suitable entry
        elog("db_showalts8: fetch row returned NULL!");
        mysql_free_result(result);
        return;
    }
    if (!row[0]) {
        elog("db_showalts8: row[0] is NULL!");
        mysql_free_result(result);
        return;
    }
    sID = atoi(row[0]);
    mysql_free_result(result);

    snprintf(buf, sizeof(buf), "select name,experience,login_time,logout_time,current_area from chars where sID=%d order by experience desc", sID);
    if (mysql_query(&mysql, buf)) {
        elog("db_showalts1: select: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    if (!(result = mysql_store_result(&mysql))) {
        elog("db_showalts2: store: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
        return;
    }

    tell_chat(0, masterID, 1, "Alt Listing");

    while ((row = mysql_fetch_row(result))) { // found suitable entry

        if (row[1]) val = atoi(row[1]);
        else val = 0;
        if (row[2]) t = atoi(row[2]);
        else t = 0;
        if (row[3]) t = max(t, atoi(row[3]));
        if (row[4]) a = atoi(row[4]);
        else a = 0;

        tell_chat(0, masterID, 1, "%s, level %d, was on %d hours ago, area %d",
                  row[0],
                  (int)(sqrt(sqrt(val))),
                  t > 10000 ? (time_now - t) / (60 * 60) : -1,
                  a);
    }
    mysql_free_result(result);
}

void db_summary(char *key, int sID) {
    MYSQL_RES *result;
    MYSQL_ROW row;
    char buf[80], date[20], buf2[80];
    struct tm tm;
    int lvl, oldlvl;

    if (!strncmp(key, "accounts_level_", 15) && sID) {
        lvl = atoi(key + 15);
        if (lvl != (lvl / 10) * 10) return;
        if (lvl < 10) return;
        if (lvl > 80) return;

        snprintf(buf, sizeof(buf), "select stat_state from account where ID=%d", sID);
        if (mysql_query_con(&mysql, buf)) {
            elog("summary: Failed to select account ID=%d: Error: %s (%d)", sID, mysql_error(&mysql), mysql_errno(&mysql));
            return;
        }
        if (!(result = mysql_store_result_cnt(&mysql))) {
            elog("summary: Failed to store result: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
            return;
        }
        if (mysql_num_rows(result) == 0) {
            elog("summary: account %d not found?", sID);
            mysql_free_result_cnt(result);
            return;
        }
        if (!(row = mysql_fetch_row(result))) {
            elog("summary: row for account %d empty?", sID);
            mysql_free_result_cnt(result);
            return;
        }
        if (row[0]) {
            if (!strncmp(row[0], "Lvl", 3)) oldlvl = atoi(row[0] + 3);
            else oldlvl = 0;
        } else oldlvl = 0;
        mysql_free_result_cnt(result);
        if (oldlvl >= lvl) return;

        snprintf(buf, sizeof(buf), "update account set stat_state='LvL%d' where ID=%d", lvl, sID);
        if (mysql_query_con(&mysql, buf)) {
            elog("summary: Failed to update account ID=%d: Error: %s (%d)", sID, mysql_error(&mysql), mysql_errno(&mysql));
            return;
        }
    }

    tm = *localtime((time_t *)&time_now);

    snprintf(date, sizeof(date), "D%02d%02d%02d", tm.tm_year % 100, tm.tm_mon + 1, tm.tm_mday);

    snprintf(buf, sizeof(buf), "update summary set %s=%s+1 where name='%s'", key, key, date);
    if (mysql_query(&mysql, buf)) {
        elog("update summary: Error: %s (%d)", mysql_error(&mysql), mysql_errno(&mysql));
    }
    if (!mysql_affected_rows(&mysql)) {
        snprintf(buf2, sizeof(buf2), "insert summary set name='%s'", date);
        mysql_query(&mysql, buf2);
        mysql_query(&mysql, buf);
    }
}

void db_update_global(void) {
    update_global_online();
}
