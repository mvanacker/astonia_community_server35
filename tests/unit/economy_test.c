/*
 * Places where gold or items were doubled or lost (docs/economy.md), in the
 * real server: everything the Makefile links, on an empty map, with the real
 * drivers. The database is a list of the queries that were sent and a few
 * canned answers. Built by tests/unit/economy_test.sh, needs a finished `make`.
 */

#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>
#include <mysql/mysql.h>

#include "server.h"
#include "act.h"
#include "clan.h"
#include "command.h"
#include "container.h"
#include "create.h"
#include "database.h"
#include "date.h"
#include "death.h"
#include "direction.h"
#include "do.h"
#include "drdata.h"
#include "drvlib.h"
#include "econ.h"
#include "effect.h"
#include "hardcore.h"
#include "item_id.h"
#include "libload.h"
#include "log.h"
#include "los.h"
#include "map.h"
#include "mem.h"
#include "misc_ppd.h"
#include "nomad_ppd.h"
#include "notify.h"
#include "path.h"
#include "player.h"
#include "regen.h"
#include "save.h"
#include "sector.h"
#include "store.h"
#include "timer.h"
#include "tool.h"
#include "gearrule.h"
#include "nolimit.h"

extern int maxchars, maxitem, maxeffect;
extern struct clan clan[];
extern struct player **player;
extern int this_clan_changed[];
int init_container(void);
int init_prof(void);
int init_store(void);
int die_char(int cn, int co, int ispk);
void cmd_logout(int cn);
void shutdown_save(void);

static int failures, checks;
static const char *where = "";

static void check(int ok, const char *what) {
    checks++;
    if (ok) return;
    failures++;
    printf("FAIL %s: %s\n", where, what);
}

// ----- the database -----

#define MAXSENT 256
static char *sent[MAXSENT]; // the start of every query
static int sent_cnt;

struct answer { // to a query: one row or none
    int rows;
    char *data[16];
    unsigned long len[16];
    char number[2][16];
};
static struct answer now;

static struct character db_chr; // the row of table chars
static int db_current; // its current_area
static struct item db_grave; // the row of table graves
static int db_has_grave;

static int asked(const char *start) {
    int n, cnt = 0;

    for (n = 0; n < sent_cnt; n++) cnt += !strncmp(sent[n], start, strlen(start));
    return cnt;
}

static void col(int n, const char *text) {
    now.data[n] = (char *)text;
    now.len[n] = text ? strlen(text) : 0;
}

int __wrap_mysql_query(MYSQL *my, const char *q) {
    if (sent_cnt < MAXSENT) sent[sent_cnt++] = strndup(q, 300);
    memset(&now, 0, sizeof(now));

    if (!strncmp(q, "select count(*)", 15)) {
        col(0, db_has_grave && strstr(q, "from graves") ? "1" : "0");
        now.rows = 1;
    } else if (!strncmp(q, "select ID,server,port", 21)) { // the areas: this one, mirror 1
        snprintf(now.number[0], sizeof(now.number[0]), "%d", areaID);
        snprintf(now.number[1], sizeof(now.number[1]), "%d", time_now);
        col(0, now.number[0]), col(1, "1"), col(2, "1"), col(3, now.number[1]), col(4, "1"), col(5, "0");
        now.rows = 1;
    } else if (!strncmp(q, "select sID,chr", 14)) {
        snprintf(now.number[0], sizeof(now.number[0]), "%d", areaID);
        snprintf(now.number[1], sizeof(now.number[1]), "%d", SAVE_VERSION);
        col(0, "77"), col(2, "none"), col(3, "Testman"), col(4, db_current ? now.number[0] : "0"), col(5, now.number[0]), col(6, "4711"), col(7, "none");
        col(8, "1"), col(9, "1"), col(10, "0"), col(11, "0"), col(12, now.number[1]);
        now.data[1] = (char *)&db_chr;
        now.len[1] = sizeof(db_chr);
        now.rows = 1;
    } else if (!strncmp(q, "select ID from", 14)) { // before a save: they are all ours
        const char *p;

        for (now.rows = 1, p = strstr(q, " in ("); p && *p && *p != ')'; p++) now.rows += *p == ',';
    } else if (!strncmp(q, "select password", 15)) {
        col(0, "x"), col(1, "N"), col(2, "0"), col(3, "0"), col(4, "Logged"), col(5, "0");
        now.rows = 1;
    } else if (!strncmp(q, "select ID,item", 14) && db_has_grave) {
        snprintf(now.number[0], sizeof(now.number[0]), "%d", SAVE_VERSION);
        col(0, "1"), col(2, now.number[0]);
        now.data[1] = (char *)&db_grave;
        now.len[1] = sizeof(db_grave);
        now.rows = 1;
    }
    return 0;
}
MYSQL_RES *__wrap_mysql_store_result(MYSQL *my) {
    static struct answer answers[64]; // more than are read at the same time
    static int next;
    struct answer *a = answers + next++ % 64;
    int n;

    *a = now;
    for (n = 0; n < 16; n++) // the numbers live in the answer itself
        if (a->data[n] == now.number[0] || a->data[n] == now.number[1]) a->data[n] += (char *)a - (char *)&now;
    return (MYSQL_RES *)a;
}
void __wrap_mysql_free_result(MYSQL_RES *res) {}
MYSQL_ROW __wrap_mysql_fetch_row(MYSQL_RES *res) {
    struct answer *a = (struct answer *)res;

    return a->rows > 0 && a->rows-- ? a->data : NULL;
}
unsigned long *__wrap_mysql_fetch_lengths(MYSQL_RES *res) { return ((struct answer *)res)->len; }
my_ulonglong __wrap_mysql_num_rows(MYSQL_RES *res) { return ((struct answer *)res)->rows; }
my_ulonglong __wrap_mysql_affected_rows(MYSQL *my) { return 1; }
unsigned int __wrap_mysql_errno(MYSQL *my) { return 0; }
const char *__wrap_mysql_error(MYSQL *my) { return ""; }
unsigned long __wrap_mysql_real_escape_string(MYSQL *my, char *to, const char *from, unsigned long len) {
    strcpy(to, "data");
    return 4;
}
int __wrap_argon2id_verify_password(const char *stored, const char *pass, const char *pepper) { return 1; }

// everything that waits for the database thread, there is none here
static void db_run(void) { tick_login(); }

// ----- who left, and with what -----

static int left_cnt, left_items, left_gold;

static int carries(int cn) {
    int n, cnt = ch[cn].citem != 0;

    for (n = 0; n < INVENTORYSIZE; n++) cnt += ch[cn].item[n] != 0;
    return cnt;
}

void __wrap_tel_leave(int cn) {
    left_cnt++;
    left_gold = ch[cn].gold;
    left_items = carries(cn);
}

// ----- what the telemetry and the players are told -----

static char told[32][300];
static int told_cnt;

static void tell(const char *start, const char *format, va_list args) {
    int len;

    if (told_cnt == ARRAYSIZE(told)) return;
    len = snprintf(told[told_cnt], sizeof(told[0]), "%s ", start);
    vsnprintf(told[told_cnt++] + len, sizeof(told[0]) - len, format, args);
}

void __wrap_tel(const char *event, const char *format, ...) {
    va_list args;

    va_start(args, format);
    tell(event, format, args);
    va_end(args);
}

int __wrap_log_char(int cn, int type, int dat, const char *format, ...) {
    va_list args;

    va_start(args, format);
    tell("log", format, args);
    va_end(args);
    return 1;
}

static int was_told(const char *text) {
    int n;

    for (n = 0; n < told_cnt; n++)
        if (strstr(told[n], text)) return 1;
    return 0;
}

// ----- the world -----

static int player_at(int x, int y) {
    static int ID = 5000;
    int cn = create_char("new_warrior_m", 0);

    if (!cn) {
        printf("FAIL no template for a player\n");
        exit(1);
    }
    ch[cn].flags |= CF_USED | CF_ALIVE | CF_PLAYER;
    ch[cn].ID = ch[cn].sID = ID++;
    snprintf(ch[cn].name, sizeof(ch[cn].name), "Player");
    ch[cn].level = 20;
    ch[cn].exp = ch[cn].exp_used = 200000;
    ch[cn].resta = areaID + 1; // dying and leaving send him away from here
    ch[cn].restx = ch[cn].resty = 10;
    ch[cn].mirror = 1;
    set_data(cn, DRD_MISC_PPD, sizeof(struct misc_ppd)); // nobody is saved without data of his own
    update_char(cn);
    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
    if (!drop_char(cn, x, y, 0)) {
        printf("FAIL no room for a player at %d,%d\n", x, y);
        exit(1);
    }
    return cn;
}

static int npc_at(int x, int y, int driver) {
    int cn = player_at(x, y);

    ch[cn].flags &= ~CF_PLAYER;
    ch[cn].driver = driver;
    return cn;
}

static int give(int cn, const char *item) {
    int in = create_item((char *)item);

    if (!in || !give_char_item(cn, in)) {
        printf("FAIL could not give %s\n", item);
        exit(1);
    }
    return in;
}

static void fill(int cn) {
    int n;

    for (n = 30; n < INVENTORYSIZE; n++) {
        if (ch[cn].item[n]) continue;
        it[ch[cn].item[n] = create_item("torch")].carried = cn;
    }
    if (!ch[cn].citem) it[ch[cn].citem = create_item("torch")].carried = cn;
}

static int items(void) {
    int n, cnt = 0;

    for (n = 1; n < MAXITEM; n++) cnt += it[n].flags != 0;
    return cnt;
}

static void begin(const char *name) {
    int n, next;

    where = name;
    for (n = getfirst_char(); n; n = next) {
        next = getnext_char(n);
        remove_destroy_char(n);
    }
    for (n = 1; n < MAXITEM; n++) {
        if (!it[n].flags) continue;
        remove_item(n);
        destroy_item(n);
    }
    for (n = 0; n < MAXMAP * MAXMAP; n++) map[n].flags = 0;
    db_run();
    sent_cnt = left_cnt = told_cnt = 0;
    ticker += 100;
}

// ----- the tests -----

// Gold out of the clan bank and into a purse, and the server goes down right after.
static void clan_bank(void) {
    begin("clan bank at a shutdown");
    areaID = 13;
    found_clan("Testers", 0, 3);
    this_clan_changed[3] = 0;
    clan[3].depot.money = 1000;

    clan_money_change(3, -400, 0);
    shutdown_save();
    db_run();
    check(asked("update clans set") == 1, "the clan is saved too");
    areaID = 40;
}

static void body_at_shutdown(void) {
    int cn, in;

    begin("body at a shutdown");
    cn = player_at(30, 30);
    in = give(cn, "torch");
    ch[cn].gold = 12345;
    die_char(cn, 0, 0);
    check(it[in].flags && it[in].contained, "his things lie in the body");
    shutdown_save();
    db_run();
    check(asked("insert into graves") >= 2, "the grave keeper has the torch and the gold");
}

static void clubmaster(void) {
    int cn, co, other, in, theirs, n;

    begin("a gift to the clubmaster");
    cn = npc_at(30, 30, CDR_CLUBMASTER);
    co = player_at(31, 30);
    other = player_at(33, 33);

    // an item of somebody else whose number is that of the player
    it[co] = it[theirs = create_item("torch")];
    free_item(theirs);
    theirs = co;
    ch[other].item[40] = theirs;
    it[theirs].carried = other;

    in = create_item("torch");
    ch[cn].citem = in;
    it[in].carried = cn;
    notify_char(cn, NT_GIVE, co, 0, 0);
    for (n = 0; n < 3; n++) char_driver(CDR_CLUBMASTER, CDT_DRIVER, cn, 0, 0);

    check(it[in].flags && it[in].carried == co && !ch[cn].citem, "he gives it back");
    check(it[theirs].carried == other, "and leaves the things of others alone");
}

static void clan_vault(void) {
    int cn, co, theirs, other;

    begin("a jewel for a full backpack");
    cn = npc_at(5, 5, CDR_CLANVAULT);
    co = player_at(31, 30);
    other = player_at(33, 33);
    found_clan("Raided", 0, 1);
    found_clan("Raiders", 0, 2);
    clan[1].treasure.jewels = clan[2].treasure.jewels = 500;
    ch[co].clan = 2;
    ch[co].clan_serial = clan_serial(2);
    fill(co);

    it[co] = it[theirs = create_item("torch")];
    free_item(theirs);
    ch[other].item[40] = co;
    it[co].carried = other;

    char_driver(CDR_CLANVAULT, CDT_DEAD, cn, co, 0);
    check(clan[1].treasure.jewels < 500, "the vault was robbed");
    check(it[co].flags != 0, "the things of others stay in the world");
}

static void shop(void) {
    int cn, co, before;

    begin("a shop and a player who can't carry");
    cn = npc_at(30, 30, 0);
    co = player_at(31, 30);
    give(cn, "torch");
    check(create_store(cn, 0), "it opens");
    ch[co].gold = 100000;
    store[ch[cn].store]->ware[0].item.flags |= IF_BONDTAKE; // for somebody else
    before = items();
    check(!sell(cn, co, 0), "no deal");
    check(items() == before, "nothing left over");
    check(ch[co].gold == 100000, "nothing paid");
}

static void no_room_for_a_body(void) {
    int cn, before, n, x, y;

    begin("no room for a body");
    cn = player_at(30, 30);
    give(cn, "torch");
    for (n = 0; n < 12 && ch[cn].item[n]; n++);
    it[ch[cn].item[n] = create_item("torch")].carried = cn;
    ch[cn].gold = 12345;
    before = carries(cn);
    for (y = 20; y < 41; y++)
        for (x = 20; x < 41; x++) map[x + y * MAXMAP].flags |= MF_MOVEBLOCK;
    die_char(cn, 0, 0);
    check(left_cnt == 1, "he is saved and leaves for his rest point");
    check(left_items == before && left_gold == 12345, "with his things and his gold");
}

// A character without a single item: packing nothing wrote over the stack and took the area server down.
static void naked(void) {
    int cn, n;

    begin("a character who carries nothing");
    cn = player_at(30, 30);
    for (n = 0; n < INVENTORYSIZE; n++) {
        if (!ch[cn].item[n]) continue;
        destroy_item(ch[cn].item[n]);
        ch[cn].item[n] = 0;
    }
    check(save_char(cn, 0), "he can be saved");
    db_run();
    check(asked("update chars set chr=") == 1, "and is");
}

static void logout_dying(void) {
    int cn;

    begin("/logout while dying");
    cn = player_at(30, 30);
    map[30 + 30 * MAXMAP].flags |= MF_RESTAREA;
    ch[cn].flags |= CF_DEAD;
    cmd_logout(cn);
    check(ch[cn].flags & CF_DEAD, "he stays to die");
    ch[cn].flags &= ~CF_DEAD;
    cmd_logout(cn);
    check(!ch[cn].flags, "the living may go");
}

static void login(void) {
    memset(&db_chr, 0, sizeof(db_chr));
    db_chr.flags = CF_PLAYER | CF_WARRIOR | CF_MALE;
    call_area_load();
    db_run();
    sent_cnt = 0;
}

static void reconnect(void) {
    int cn, got, area, mirror, ID;

    begin("back after a lost connection");
    login();
    cn = player_at(30, 30);
    ch[cn].ID = 4711;
    ch[cn].driver = CDR_LOSTCON;
    db_current = 1;
    db_has_grave = 1;
    db_grave.flags = IF_USED | IF_TAKE;

    check(!find_login("Testman", "secret", &area, &got, &mirror, &ID, 1, NULL), "wait");
    db_run();
    check(find_login("Testman", "secret", &area, &got, &mirror, &ID, 1, NULL) == 1 && got == cn, "he gets his character");
    check(!asked("update depot set area=40"), "the depot isn't taken for a character that doesn't get it");
    check(!asked("delete from graves"), "the grave keeper keeps his things");
    db_current = db_has_grave = 0;
}

static void login_nobody_waits_for(void) {
    int cn, area, mirror, ID;

    begin("gone before the login is done");
    login();
    db_has_grave = 1;
    db_grave.flags = IF_USED | IF_TAKE;
    check(!find_login("Testman", "secret", &area, &cn, &mirror, &ID, 1, NULL), "wait");
    db_run();
    check(!asked("update depot") && !asked("delete from graves"), "the depot and what lay in the grave stay where they are until he is in the game");
    sent_cnt = 0;

    ticker += 10;
    find_login("Somebody", "secret", &area, &cn, &mirror, &ID, 1, NULL);
    db_run();
    check(asked("update chars set chr=") == 1, "the character is free again");
    db_has_grave = 0;
}

// The nomad remembers a high throw when the player walks away from it.
static void dice(void) {
    struct {
        int nr, dice_skill, min_bet, max_bet, lasttalk, play_with, play_timer, bet, my_throw, max_loss;
    } dat = {1, 5, 25, 200, 0, 0, 0, 0, 0, 2000}; // struct nomad_data
    void (*bet)(int, void *, int, int, struct nomad_ppd *, int);
    struct nomad_ppd ppd;
    int cn, co, in, n, sum, wrong = 0, seen = 0;
    void *lib;

    begin("dice with a nomad");
    lib = dlopen("runtime/19/nomad.dll", RTLD_NOW);
    if (!lib || !(bet = (void (*)(int, void *, int, int, struct nomad_ppd *, int))dlsym(lib, "nomad_bet"))) {
        check(0, "no nomad.dll");
        return;
    }
    cn = npc_at(30, 30, 0);
    co = player_at(31, 30);
    in = ch[co].item[40] = create_item("salt");
    it[in].carried = co;
    *(unsigned int *)it[in].drdata = 1000;

    for (n = 0; n < 200; n++) {
        memset(&ppd, 0, sizeof(ppd));
        dat.play_with = 0;
        bet(cn, &dat, co, 100, &ppd, 1);
        if (!ppd.open_bet) continue;
        seen++;
        sum = dat.my_throw;
        dat.play_with = 0; // the player walks away and comes back
        bet(cn, &dat, co, 200, &ppd, 1);
        wrong += dat.my_throw != sum;
    }
    check(seen > 20, "he throws high now and then");
    check(!wrong, "the throw is the one the player walked away from");
}

static void econ(void) {
    int cn, body, in, money;

    begin("economy telemetry");
    econ_flush(); // what the other tests moved
    told_cnt = 0;

    cn = player_at(30, 30);
    ch[cn].level = 25;
    ch[cn].gold = 0;
    give_money(cn, 5000, "a quest");
    give_money(cn, 700, "a quest");
    take_money(cn, 1700);
    check(!told_cnt || !was_told("gold "), "nothing is written while it happens");
    econ_flush();
    check(was_told("gold src=quest lvl=20 n=2 in=5700 out=0"), "rewards by level");
    check(was_told("gold src=fee lvl=20 n=1 in=0 out=1700"), "fees");
    told_cnt = 0;
    econ_flush();
    check(!told_cnt, "a quiet time writes nothing");

    give_money(cn, ECON_BIG, "a quest");
    check(was_told("biggold id=") && was_told("src=quest amount=100000"), "a big sum has its own line");
    econ_flush();
    told_cnt = 0;

    // out of a monster's body, back into it, and out again
    in = create_item("torch");
    it[in].value = ECON_ITEM;
    money = create_money_item(300);
    body = create_item("dead_body");
    check(set_item_map(body, 31, 30) && create_item_container(body), "a body");
    add_item_container(it[body].content, money, 0);
    add_item_container(it[body].content, in, 1);
    ch[cn].con_in = body;
    ch[cn].dir = DX_RIGHT;
    container(cn, 0, 1, 0);
    container(cn, 0, 1, 0);
    container(cn, 0, 1, 0);
    econ_flush();
    check(was_told("gold src=loot lvl=20 n=3 in=600 out=300"), "loot, and what is put back");
    ch[cn].citem = 0;
    destroy_item(money);
    told_cnt = 0;
    container(cn, 1, 1, 0);
    check(was_told("src=loot act=new value=10000"), "a valuable item");

    it[money = create_money_item(300)].flags |= IF_USED;
    ch[cn].citem = 0;
    told_cnt = 0;
    it[body].flags |= IF_PLAYERBODY;
    add_item_container(it[body].content, money, 0);
    container(cn, 0, 1, 0);
    econ_flush();
    check(!was_told("gold "), "a player's own things in his grave are nothing new");

    ch[cn].flags &= ~CF_PLAYER;
    give_money(cn, 5000, "an NPC");
    ch[cn].flags |= CF_PLAYER | CF_GOD;
    give_money(cn, 5000, "a god");
    econ_flush();
    check(!was_told("src=quest") && was_told("src=god lvl=20 n=1 in=5000"), "NPCs don't count, staff apart");
}

static void deaths_are_private(void) {
    int cn, co;

    begin("who sees how often somebody died");
    cn = player_at(30, 30);
    co = player_at(31, 30);
    ch[co].deaths = 17;

    look_char(cn, co);
    check(was_told("Player (20)") && !was_told("17"), "not another player");
    check(!was_told("saves") && !was_told("was saved"), "nor how often he was saved");
    look_char(co, co);
    check(was_told("died 17 times"), "he himself");
    told_cnt = 0;
    ch[cn].flags |= CF_STAFF;
    look_char(cn, co);
    check(was_told("died 17 times"), "staff");
}

static int hardcore_at(int level) {
    int cn = player_at(30, 30);

    ch[cn].flags |= CF_HARDCORE;
    ch[cn].level = level;
    ch[cn].exp = ch[cn].exp_used = level * level * level * level;
    ch[cn].saves = 2; // from before, they don't help him
    ch[cn].lifeshield = 0;
    return cn;
}

static void hardcore_deaths(void) {
    extern int shutdown_at;
    int cn, co, on;

    for (on = 1; on >= 0; on--) {
        begin(on ? "hardcore: killed by a monster" : "hardcore with the switch off: killed by a monster");
        hardcore_on = on;
        cn = hardcore_at(50);
        co = npc_at(31, 30, 0);
        hurt(cn, 10000 * POWERSCALE, co, 1, 0, 0);
        check((on == 0) == was_told("Ishtar's hand"), on ? "no save for him" : "a save like everybody");
        if (!on) continue;
        check(ch[cn].flags & CF_DEAD, "he dies");
        check(ch[cn].exp == 6250000, "the loss comes when the body falls");
        ch[cn].player = 1;
        command(cn, "/hardcore leave");
        command(cn, "/hardcore yes");
        command(cn, "/hardcore sure");
        ch[cn].player = 0;
        check(is_hardcore(cn), "too late to leave");
        die_char(cn, co, 0);
        check(was_told("lost some experience") && ch[cn].exp == 6250000 - 500000, "25 times the loss");
    }
    hardcore_on = 1;

    begin("hardcore: killed by a player");
    cn = hardcore_at(50);
    co = player_at(31, 30);
    hurt(cn, 10000 * POWERSCALE, co, 1, 0, 0);
    check(ch[cn].act2 == 1, "counts as such");
    die_char(cn, co, 1);
    check(was_told("did not lose any experience") && ch[cn].exp == 6250000, "costs nothing");

    begin("hardcore: arena");
    cn = hardcore_at(50);
    co = player_at(31, 30);
    map[30 + 30 * MAXMAP].flags |= MF_ARENA;
    hurt(cn, 10000 * POWERSCALE, co, 1, 0, 0);
    check(was_told("arena") && ch[cn].exp == 6250000, "costs nothing");

    begin("hardcore: a shutdown was announced");
    cn = hardcore_at(50);
    co = npc_at(31, 30, 0);
    shutdown_at = realtime + 100;
    hurt(cn, 10000 * POWERSCALE, co, 1, 0, 0);
    shutdown_at = 0;
    check(ch[cn].exp == 6250000 - 500000 && was_told("did not lose your items"), "the loss, and his things stay with him");
    hardcore_on = 0;
}

static void hardcore_life(void) {
    int cn, co, in;

    begin("hardcore: the choice");
    hardcore_on = 1;
    cn = player_at(30, 30);
    co = player_at(31, 30);
    ch[cn].player = 1; // the command wants to know whose question it is
    ch[cn].level = 1;
    ch[cn].exp = ch[cn].exp_used = 0;
    ch[cn].saves = 1;
    hardcore_enter(cn);
    check(was_told("New characters may choose it"), "a new one hears of it");
    command(cn, "/hardcore");
    check(was_told("35% more experience") && was_told("25 times as much") && was_told("3 hours of play at level 25, 5 at level 50, 4 at level 75 and 2 at level 100"), "what it means");
    command(cn, "/hardcore join");
    check(!is_hardcore(cn) && was_told("/hardcore yes"), "asked once");
    command(cn, "/hardcore yes");
    check(!is_hardcore(cn) && was_told("/hardcore sure"), "asked twice");
    command(cn, "/hardcore sure");
    check(is_hardcore(cn) && !ch[cn].saves && was_told("what=join"), "he is one, without saves");

    told_cnt = 0;
    give_exp(cn, 700);
    check(ch[cn].level == 5 && !ch[cn].saves && was_told("get no saves") && !was_told("Ishtar"), "a new level brings no save");
    told_cnt = 0;
    ch[cn].level = 50; // the potion has a level of its own
    in = give(cn, "security_potion");
    item_driver(it[in].driver, in, cn);
    check(!ch[cn].saves && it[in].flags && was_told("get no saves"), "nor does a potion, and he keeps it");
    ch[cn].level = 5;

    told_cnt = 0;
    look_char(co, cn);
    check(was_told("He is a hardcore character") && !was_told("died"), "others see the mark");
    told_cnt = 0;
    command(co, "/who");
    check(was_told("Player (5, hardcore)") && was_told("Player (20)"), "and in /who");

    told_cnt = 0;
    ticker += REGEN_TIME_PVP + 1;
    command(cn, "/hardcore leave");
    check(was_told("only on a blue square") && !was_told("/hardcore yes"), "leaving: not just anywhere");

    told_cnt = 0;
    map[30 + 30 * MAXMAP].flags |= MF_RESTAREA;
    command(cn, "/hardcore leave");
    command(cn, "/hardcore yes");
    check(is_hardcore(cn) && was_told("/hardcore sure"), "asked twice here, too");
    told_cnt = 0;
    regen_chase(co, cn); // somebody comes after him, without a blow
    command(cn, "/hardcore sure");
    check(is_hardcore(cn) && was_told("in combat"), "not with something after him, though he was asked before");
    command(cn, "/hardcore sure");
    check(is_hardcore(cn), "and he has to be asked again");
    ticker += REGEN_TIME;
    told_cnt = 0;
    command(cn, "/hardcore leave");
    check(was_told("in combat"), "nor in the seconds after");
    ticker += 2;
    regen_fight(0, cn);
    told_cnt = 0;
    command(cn, "/hardcore leave");
    check(was_told("in combat"), "poison counts, too");
    ticker += REGEN_TIME + 1;
    command(cn, "/hardcore leave");
    command(cn, "/hardcore yes");
    command(cn, "/hardcore sure");
    check(!is_hardcore(cn) && was_told("what=leave"), "he left");
    ch[cn].level = 1;
    told_cnt = 0;
    command(cn, "/hardcore join");
    check(was_told("no way back") && !was_told("/hardcore yes"), "and can't come back");

    ch[co].player = 2;
    told_cnt = 0;
    command(co, "/hardcore join");
    check(was_told("below level 5"), "nobody at level 20");
    hardcore_on = 0;
    ch[co].level = 1;
    told_cnt = 0;
    command(co, "/hardcore join");
    check(was_told("no hardcore characters on this server"), "nobody with the switch off");
    ch[cn].player = ch[co].player = 0;
}

static void old_key_parts(void) {
    static const struct {
        int saved, driver, now;
        char *name;
    } old[] = {
        {IID_CALIGARHOMDENRING, IDR_CALIGAR, IID_CALIGARPALACEKEYPART, "a part of the palace chest's key"},
        {IID_CALIGARHOMDENRING, 0, IID_CALIGARHOMDENRING, "Homden's ring"},
        {IID_ARKHATA_DICTIONARY, IDR_ARKHATA, IID_ARKHATA_AKEY1, "a part of the golems' key"},
        {IID_ARKHATA_DICTIONARY, 0, IID_ARKHATA_DICTIONARY, "the dictionary"},
        {IID_ARKHATA_AKEY2, IDR_ARKHATA, IID_ARKHATA_AKEY2, "another part of the golems' key"},
    };
    int n, k, in;

    begin("quest items from old saves");
    in = create_item("torch");
    for (n = 0; n < (int)(sizeof(old) / sizeof(old[0])); n++) {
        it[in].ID = old[n].saved;
        it[in].driver = old[n].driver;
        for (k = 0; k < 2; k++) {
            update_fix_item(in, 0);
            check(it[in].ID == old[n].now, old[n].name);
        }
    }
}

static int pack(int cn, const char *item) {
    int in = create_item((char *)item), n;

    for (n = 30; ch[cn].item[n]; n++);
    ch[cn].item[n] = in;
    it[in].carried = cn;
    return in;
}

// An item as an orb wants it, with two stats at +plus
static int ring(int cn, int plus, int strength, int complexity) {
    int in = pack(cn, "torch"), n;

    for (n = 0; n < MAXMOD; n++) it[in].mod_value[n] = 0;
    it[in].mod_index[0] = V_WIS;
    it[in].mod_index[1] = V_INT;
    it[in].mod_value[0] = it[in].mod_value[1] = plus;
    it[in].flags = (it[in].flags | IF_WEAR) & ~(IF_NOENHANCE | IF_WNLHAND);
    it[in].driver = it[in].ID = 0;
    it[in].quality = strength;
    it[in].complexity = complexity;
    return in;
}

static void exp_from_everything(void) {
    int cn, co;

    begin("35% more exp for hardcore");
    hardcore_on = 1;
    cn = player_at(30, 30);
    co = player_at(31, 30);
    ch[cn].flags |= CF_HARDCORE;
    give_exp(cn, 10000);
    give_exp(co, 10000);
    check(ch[cn].exp == 213500 && ch[co].exp == 210000, "13,500 instead of 10,000");
    give_exp_back(cn, 10000);
    check(ch[cn].exp == 223500, "not for what he had before");
    give_exp(cn, -1000);
    check(ch[cn].exp == 222500, "nor does he lose more");
    hardcore_on = 0;
    give_exp(cn, 1000);
    check(ch[cn].exp == 223500, "with the switch off he is like all others");
}

// Silver and gold count more, found gear suits the monster's level, and
// neither is money
static void metal_and_drops(void) {
    int cn, in, in2, n, k, stats, has[MAXMOD], bad[2] = {0, 0};

    begin("metal and found gear without the limits");
    cn = player_at(30, 30);
    for (k = 0; k < 2; k++) {
        nolimit_on = k;
        in = ring(cn, 10, 55000, 55000);
        remove_item_char(in);
        ch[cn].citem = in;
        it[in].carried = cn;
        in2 = pack(cn, "silver10000");
        item_driver(IDR_ENHANCE, in2, cn);
        check(it[in].quality == 57750, "silver to 105%");
        check(*(unsigned int *)(it[in2].drdata + 1) == (k ? 10000 - 1100 : 10000 - 2750), "and how much it takes");
        check(it[in].value == (k ? 2750 + 5747 : 577500), "what a merchant sees in it");
        ch[cn].citem = 0;

        for (n = 0; n < 2000; n++) {
            if (!(in = create_special_item(1, 1, 10000, 100))) continue;
            stats = gear_stats(it + in, has);
            if (gear_plus(it + in) != (k ? drop_plus(100, stats) : 1)) bad[k]++;
            if (it[in].min_level > (k ? 100 : 63) || it[in].value != gear_value(it[in].quality, k)) bad[k]++;
            if (bad[k] == 1) printf("%s: +%d, %d stats, level %d, quality %d, value %d\n", it[in].name, gear_plus(it + in), stats, it[in].min_level, it[in].quality, it[in].value);
            free_item(in);
        }
        check(!bad[k], k ? "found at level 100" : "+1 in 3.5");
    }
    nolimit_on = 0;
}

// Without the limit on skills: stones, orbs and items have a strength only
static void strength_only(void) {
    int cn, in, in2, orb, worn;

    begin("stones and orbs without complexity");
    cn = player_at(30, 30);
    nolimit_on = 0;
    in = pack(cn, "alc_stone1"); // what 3.5 makes
    check(it[in].quality < 75 && it[in].complexity < 75, "3.5's stone");
    it[in].quality = 40;
    it[in].complexity = 60;
    update_fix_item(in, cn);
    check(it[in].quality == 40 && it[in].complexity == 60, "nothing changes with the switch off");
    nolimit_on = 1;
    update_fix_item(in, cn);
    update_fix_item(in, cn);
    check(it[in].quality == 100 && it[in].complexity == 100, "an old stone is like a new one of its kind");
    it[in].quality = it[in].complexity = 120;
    update_fix_item(in, cn);
    check(it[in].quality == 120, "and never gets weaker");
    in2 = pack(cn, "alc_stone3");
    check(it[in2].quality == 500, "an ice stone of no demon");
    stone_from(in2, 91);
    check(it[in2].quality == 600 && it[in2].complexity == 600, "and of one of level 91");

    told_cnt = 0;
    look_item(cn, it + in2, 30);
    check(was_told("Strength: 600") && !was_told("Complexity"), "what one sees");

    worn = ring(cn, 10, 55000, 400000); // from before, when it got complexity on top
    it[worn].quality = item_full(it + worn) * 9 / 10;
    check(item_full(it + worn) < 400000 && item_effect(it + worn, 0) == 9, "the text of old gear says what it gives, not what its complexity hides");
    it[worn].quality = item_full(it + worn) * 2;
    check(item_effect(it + worn, 0) == 12, "and never more than 120%");
    remove_item_char(worn);
    free_item(worn);

    orb = pack(cn, "orb1000");
    it[orb].quality = 800;
    it[orb].complexity = 1000;
    update_fix_item(orb, cn);
    check(it[orb].quality == 1000, "the better reading of an old orb");
    ch[cn].player = 1;
    ch[cn].citem = 0;
    told_cnt = 0;
    item_driver(IDR_ENCHANTITEM, orb, cn);
    check(it[orb].quality == 1000 && it[in].flags && it[in2].flags, "an empty hand: asked first");
    item_driver(IDR_ENCHANTITEM, orb, cn);
    check(it[orb].quality == 1720 && it[orb].complexity == 1720 && !it[in].flags && !it[in2].flags, "then all stones go in");
    item_driver(IDR_ENCHANTITEM, orb, cn);
    check(it[orb].quality == 1720, "nothing twice");

    in = ring(cn, 1, 900, 1000);
    remove_item_char(in);
    ch[cn].citem = in;
    it[in].carried = cn;
    it[orb].quality = it[orb].complexity = 3000;
    item_driver(IDR_ENCHANTITEM, orb, cn); // asks first, it will be bound
    item_driver(IDR_ENCHANTITEM, orb, cn);
    check(it[in].mod_value[0] == 2 && it[in].quality == 2900 && it[in].complexity == 3000 && it[orb].quality == 1000 && it[orb].complexity == 1000, "an orb costs what it did and adds its strength");
    told_cnt = 0;
    look_item(cn, it + in, 30);
    check(!was_told("Complexity"), "no complexity on an item");

    in = ring(cn, 2, 3000, 4000); // its bonuses cost 3000
    check(item_full(it + in) == 3000, "too much complexity doesn't count");
    in = ring(cn, 2, 900, 1000);
    check(item_full(it + in) == 1000, "little is kept, from a weld or a good old orb");
    nolimit_on = 0;
    check(item_full(it + in) == 1000, "3.5");
    in = ring(cn, 2, 3000, 4000);
    check(item_full(it + in) == 4000, "3.5, much complexity");

    // a stone from then is no money in 3.5, nor in an old orb, nor is its strength in gear
    orb = pack(cn, "orb1000");
    nolimit_on = 1;
    in2 = pack(cn, "alc_stone4");
    nolimit_on = 0;
    check(it[orb].value == 10000, "3.5's orb");
    remove_item_char(in2);
    ch[cn].citem = in2;
    it[in2].carried = cn;
    item_driver(IDR_ENCHANTITEM, orb, cn);
    check(it[orb].quality == 2000 && it[orb].value == 2000, "a Hell stone in an old orb");
    in = ring(cn, 1, 900, 1000);
    remove_item_char(in);
    ch[cn].citem = in;
    it[in].carried = cn;
    item_driver(IDR_ENCHANTITEM, orb, cn);
    item_driver(IDR_ENCHANTITEM, orb, cn);
    check(it[in].quality == 2900 && it[in].value == 2750 + 262, "and what it has put into a ring");
    ch[cn].citem = 0;
    ch[cn].player = 0;
}

int main(void) {
    maxchars = 384;
    maxitem = 20480;
    maxeffect = 1024;
    areaID = 40;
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

    clan_bank();
    body_at_shutdown();
    clubmaster();
    clan_vault();
    shop();
    no_room_for_a_body();
    naked();
    logout_dying();
    reconnect();
    login_nobody_waits_for();
    dice();
    econ();
    deaths_are_private();
    hardcore_deaths();
    hardcore_life();
    old_key_parts();
    exp_from_everything();
    strength_only();
    metal_and_drops();

    printf("economy: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
