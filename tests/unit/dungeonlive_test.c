/*
 * Random dungeons in the real server: everything the Makefile links, except
 * the network and the database, on the map of area 14 with its monsters and
 * the Apprentice. Who may open and enter, what is paid and when, coming back,
 * both ways of collapsing, what the client is sent and in which tick, and 49
 * dungeons at once. Built by tests/unit/dungeonlive_test.sh, needs a finished
 * `make`. The layouts themselves: dungeon_test.c.
 */

#include <execinfo.h>
#include <signal.h>
#include <stdarg.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

// this program has its own copy of random.dll, and looks into this part of it
#include "../../src/dungeonlive.c"

#include "direction.h"
#include "item_id.h"
#include "mem.h"
#include "path.h"
#include "sector.h"
#include "timer.h"
#include "exchange.h"

extern int maxchars, maxitem, maxeffect, used_chars, used_items;
extern int dlight;
void tick_char(void);
int driver(int type, int nr, int obj, int ret, int lastact); // random.c
int analyse_text_driver(int cn, int type, char *text, int co);
void shrine_set(int nr, struct shrine_ppd *ppd);
int init_container(void);
int init_prof(void);
struct player;
extern struct player **player;

static int failures, checks;
static const char *where = "";

#define CHECK(ok, ...)                                     \
    do {                                                   \
        checks++;                                          \
        if (!(ok)) {                                       \
            failures++;                                    \
            printf("FAIL %s, line %d: ", where, __LINE__); \
            printf(__VA_ARGS__);                           \
            printf("\n");                                  \
        }                                                  \
    } while (0)

// ----- what the server around it would do -----

static int group_cnt, group[PARTY_MAX]; // everybody's party

int __wrap_party_members(int cn, int cID[PARTY_MAX]) {
    int n, k;

    for (n = 0; n < group_cnt; n++) {
        if (group[n] != ch[cn].ID) continue;
        for (k = 0; k < group_cnt; k++) cID[k] = group[k];
        return group_cnt;
    }
    return 0;
}

static struct {
    int cn, kind, len, tick;
    unsigned char b[2000];
} sent[4000];
static int sents;

int __wrap_ext_send(int nr, int sub, const void *data, int len) {
    if (sub != EXT_SV_DUNGEON) return 1;
    CHECK(len > 0 && len <= DUNMSG_MAX, "message of %d bytes", len);
    if (sents == ARRAYSIZE(sent)) return 1;
    sent[sents].cn = nr;
    sent[sents].kind = *(const unsigned char *)data;
    sent[sents].len = len;
    sent[sents].tick = ticker;
    memcpy(sent[sents++].b, data, min(len, 2000));
    return 1;
}

int __wrap_log_player(int nr, int color, char *format, ...) { // what the players read: in the log of this test
    va_list args;

    printf("to %d: ", nr);
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
    return 1;
}

static int buried;
void __wrap_exchange_bury(int ct) {
    if (it[con[ct].in].flags & IF_PLAYERBODY) buried += container_count(ct);
}

static void connected(void);

int __real_char_driver(int nr, int type, int cn, int ret, int lastact);
int __wrap_char_driver(int nr, int type, int cn, int ret, int lastact) {
    if (type == CDT_DRIVER && (ch[cn].flags & CF_PLAYER)) return do_idle(cn, 4);
    if (nr == CDR_RANDOMMASTER) connected();
    if (nr == CDR_RANDOMMASTER || nr == CDR_DUNGEONMOB || nr == CDR_DUNGEONBOSS) return driver(type, nr, cn, ret, lastact);
    return __real_char_driver(nr, type, cn, ret, lastact);
}

int __real_item_driver(int nr, int in, int cn);
int __wrap_item_driver(int nr, int in, int cn) {
    if (nr == IDR_DUNGEON || nr == IDR_RANDOMSHRINE) return driver(CDT_ITEM, nr, in, cn, 0);
    return __real_item_driver(nr, in, cn);
}

static int numbers_of[2048]; // the connection of each character

static void connected(void) { // the server forgets it, since nothing is behind it
    int cn;

    for (cn = getfirst_char(); cn; cn = getnext_char(cn))
        if (ch[cn].flags & CF_PLAYER) ch[cn].player = numbers_of[cn];
}

static int master;
static struct player *nobody[256]; // no connections

static void tick(int n) {
    int cn;

    while (n-- > 0) {
        ticker++;
        dlight = 255;
        tick_timer();
        tick_char();
        connected();
        tick_effect();
        for (cn = getfirst_char(); cn; cn = getnext_char(cn)) // player.c tick_player()
            if (ch[cn].flags & CF_PLAYER) driver(CDT_PLAYER, CDR_RANDOMMASTER, cn, 0, 0);
    }
}

static int player_new(const char *name, int level) {
    static int ID = 1000;
    int cn = alloc_char(), v;

    ch[cn].flags = CF_USED | CF_ALIVE | CF_PLAYER | CF_WARRIOR;
    ch[cn].serial = ID * 7;
    ch[cn].ID = ID++;
    ch[cn].player = numbers_of[cn] = ch[cn].ID % 200 + 1; // the number of nobody's connection, caught in ext_send()
    ch[cn].group = ch[cn].ID;
    ch[cn].level = level;
    ch[cn].exp = ch[cn].exp_used = level * level * level * level;
    ch[cn].speed_mode = SM_NORMAL;
    ch[cn].resta = 14;
    ch[cn].restx = ch[cn].resty = 250;
    snprintf(ch[cn].name, sizeof(ch[cn].name), "%s", name);
    ch[cn].dir = DX_RIGHTDOWN;
    for (v = V_WIS; v <= V_STR; v++) ch[cn].value[1][v] = 20;
    ch[cn].value[1][V_HP] = 30000;
    ch[cn].value[1][V_MANA] = ch[cn].value[1][V_ENDURANCE] = 100;
    update_char(cn);
    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
    if (!drop_char_extended(cn, 249, 249, 6) && !drop_char_extended(cn, 249, 235, 8)) CHECK(0, "no room in the lobby");
    return cn;
}

static void gone(int cn) { // logs out
    remove_destroy_char(cn);
}

static void say_to(int cn, const char *text) {
    char buf[200];

    snprintf(buf, sizeof(buf), "%s says: \"%s\"", ch[cn].name, text);
    dungeon_talk(master, cn, analyse_text_driver(master, LOG_TALK, buf, cn), buf);
}

static struct dungeon *mine(int cn) { return open_of(ch[cn].ID); }

static int in_it(int cn, const struct dungeon *d) { return d && slot_at(ch[cn].x, ch[cn].y) == d->slot; }

static struct dungeon *open_it(int cn, int level) {
    char buf[40];

    snprintf(buf, sizeof(buf), "create %d", level);
    say_to(cn, buf);
    tick(1);
    return mine(cn);
}

// Visit every room so that all monsters are made, and slay so many of them.
static int slay(struct dungeon *d, int cn, int many) {
    int n, k, done = 0;

    for (n = 0; n < d->l.packs && done < many; n++) {
        d->near[n] = d->near[n] ? ticker : 0;
        teleport_char_driver_extended(cn, edge_x(d->slot) + d->l.pack[n].m[0].x, edge_y(d->slot) + d->l.pack[n].m[0].y, 5);
        look_around(d, member_of(d, ch[cn].ID));
        for (k = 0; k < d->l.pack[n].cnt && done < many; k++) {
            if (d->dead[n] >> k & 1) continue;
            CHECK(lives(d->cn[n][k], d->serial[n][k]), "monster %d of group %d is not there", k, n);
            if (!lives(d->cn[n][k], d->serial[n][k])) continue;
            CHECK(ch[d->cn[n][k]].level == d->depth, "level %d", ch[d->cn[n][k]].level);
            kill_char(d->cn[n][k], cn);
            done++;
        }
        tick(1);
    }
    return done;
}

static void slay_boss(struct dungeon *d, int cn) {
    teleport_char_driver_extended(cn, edge_x(d->slot) + d->l.mark[1].x + 1, edge_y(d->slot) + d->l.mark[1].y, 3);
    look_around(d, member_of(d, ch[cn].ID));
    CHECK(lives(d->boss, d->boss_serial), "no boss");
    if (lives(d->boss, d->boss_serial)) kill_char(d->boss, cn);
    tick(1);
}

static int mark_nr(const struct dungeon *d, int what) {
    int n;

    for (n = 0; n < d->l.marks && d->l.mark[n].what != what; n++);
    return n < d->l.marks ? n : -1;
}

static void touch(struct dungeon *d, int cn, int what) {
    int n = mark_nr(d, what);

    CHECK(n >= 0 && d->item[n], "no shrine %d", what);
    if (n >= 0 && d->item[n]) dungeon_item(d->item[n], cn);
}

// ----- the checks -----

static void opening(void) {
    int a, b, n, kinds[6], cnt, slot;
    struct dungeon *d;
    struct shrine_ppd *s;

    where = "opening";
    a = player_new("Anna", 20);
    b = player_new("Bert", 20);

    say_to(a, "create 11");
    CHECK(!mine(a), "level 11 before 10");
    say_to(a, "create 9");
    say_to(a, "create 100");
    say_to(a, "enter");
    CHECK(!mine(a) && slot_at(ch[a].x, ch[a].y) < 0, "nothing to enter");
    say_to(a, "create 10");
    sents = 0;
    d = mine(a);
    CHECK(d && in_it(a, d), "level 10 opens");
    if (!d) return;
    tick(1);
    for (n = cnt = 0; n < sents && cnt < 6; n++)
        if (sent[n].cn == ch[a].player) kinds[cnt++] = sent[n].kind;
    CHECK(cnt == 4 && kinds[0] == 1 && kinds[1] == 2 && kinds[2] == 3 && kinds[3] == 4, "%d messages on the way in, the first is %d", cnt, cnt ? kinds[0] : 0);
    CHECK(sent[0].tick == ticker && sent[0].b[5] == 1 && sent[0].b[6] == 10 && sent[0].b[7] == edge_x(d->slot) && sent[0].b[13] == 1, "start message");
    CHECK(d->members == 1 && used_chars < 60, "%d members, %d characters", d->members, used_chars);

    say_to(a, "create 10");
    for (n = cnt = 0; n < DUN_SLOTS; n++) cnt += dungeon[n].number != 0;
    CHECK(cnt == 1, "a second one: %d", cnt);

    // somebody else
    say_to(b, "enter");
    CHECK(slot_at(ch[b].x, ch[b].y) < 0, "Bert is in Anna's dungeon");
    teleport_char_driver_extended(b, edge_x(d->slot) + d->l.start_x, edge_y(d->slot) + d->l.start_y, 3);
    tick(1);
    CHECK(slot_at(ch[b].x, ch[b].y) < 0, "Bert got in another way and was not put out");

    // Anna's group: nobody of it may open another
    group_cnt = 2;
    group[0] = ch[a].ID;
    group[1] = ch[b].ID;
    say_to(b, "create 10");
    CHECK(!mine(b), "Bert's group has one open");
    say_to(b, "enter");
    CHECK(slot_at(ch[b].x, ch[b].y) < 0, "joined the group after it was opened");
    group_cnt = 0;

    // out by the door, and the message in the same tick
    sents = 0;
    dungeon_item(d->item[0], a);
    CHECK(slot_at(ch[a].x, ch[a].y) < 0, "the door leads out");
    tick(1);
    CHECK(sents == 1 && sent[0].kind == 5 && sent[0].b[1] == 0 && sent[0].tick == ticker, "%d messages on the way out", sents);
    say_to(a, "create 10");
    CHECK(d->number && mine(a) == d, "no new one while the boss lives");
    say_to(a, "enter");
    tick(1);
    CHECK(in_it(a, d), "back in");

    // the connection is lost and a new one takes the character over, which never left
    sents = 0;
    driver(CDT_PLAYER, CDR_RANDOMMASTER, a, 1, 0);
    CHECK(in_it(a, d) && sents >= 4 && sent[0].kind == 1 && sent[1].kind == 2, "a new connection inside, %d messages", sents);

    // logging out and in inside
    slot = d->slot;
    n = ch[a].ID;
    remove_destroy_char(a);
    tick(TICKS * 3);
    CHECK(!d->m[0].cn && d->clock.empty_since, "she logged out");
    a = player_new("Anna", 20);
    ch[a].ID = n;
    teleport_char_driver_extended(a, edge_x(slot) + d->l.start_x, edge_y(slot) + d->l.start_y, 3);
    sents = 0;
    driver(CDT_PLAYER, CDR_RANDOMMASTER, a, 0, 0);
    CHECK(in_it(a, d) && sents >= 4 && sent[0].kind == 1 && sent[1].kind == 2, "a login inside, %d messages", sents);

    // nobody inside: open for ten minutes
    dungeon_item(d->item[0], a);
    n = d->number;
    tick(TICKS * (DUN_EMPTY_TIME - 20));
    CHECK(d->number == n, "closed too early");
    tick(TICKS * 30);
    CHECK(!d->number, "still open after %d s without anybody", DUN_EMPTY_TIME);
    CHECK(!mine(a), "she may open another");
    CHECK(map[edge_x(slot) + 5 + (edge_y(slot) + 5) * MAXMAP].flags & MF_MOVEBLOCK, "the place is not walled up");

    // old characters keep what they reached
    s = shrines(a);
    s->continuity = 40;
    say_to(a, "create 41");
    CHECK(!mine(a), "41 is not open yet");
    d = open_it(a, 40);
    CHECK(d && d->depth == 40, "level 40 with the progress of the old dungeons");
    CHECK(d && !d->m[0].is_first && !dun_is_paid(paid(a), 40) && dun_is_paid(paid(a), 39), "39 was paid by the old shrine, 40 not");
    close_dungeon(d, "test");
    CHECK(slot_at(ch[a].x, ch[a].y) < 0, "put out");
    tick(1);
    gone(a);
    gone(b);
}

static void rewards(void) {
    int a, n, exp, pts, in, ID, body, k;
    struct dungeon *d;
    struct military_ppd *mil;
    struct dun_clock *c;

    where = "rewards";
    a = player_new("Carl", 30);
    shrines(a)->continuity = 30;
    d = open_it(a, 30);
    CHECK(d != NULL, "opens");
    if (!d) return;
    mil = set_data(a, DRD_MILITARY_PPD, sizeof(struct military_ppd));
    c = &d->clock;

    // one monster is not enough for the shrines
    exp = ch[a].exp;
    touch(d, a, DUNM_EXP);
    CHECK(ch[a].exp == exp && !d->m[0].taken, "a shrine without a fight");
    slay(d, a, 1);
    exp = ch[a].exp;
    touch(d, a, DUNM_EXP);
    CHECK(ch[a].exp == exp && !d->m[0].taken, "the first touch only asks");

    // all monsters near the entrance come out of the layout, sleep and come back
    k = d->l.monsters;
    slay(d, a, k / 2);
    CHECK(d->slain == 1 + k / 2 && percent_of(d, d->m) < 100, "%d slain", d->slain);
    teleport_char_driver_extended(a, edge_x(d->slot) + d->l.start_x, edge_y(d->slot) + d->l.start_y, 3);
    tick(SLEEP_TIME * 2 + TICKS * 2);
    for (n = k = 0; n < d->l.packs; n++) k += d->near[n] != 0;
    CHECK(k < d->l.packs, "nobody sleeps");

    exp = ch[a].exp;
    slay(d, a, 1000);
    CHECK(d->slain == d->l.monsters, "%d of %d slain", d->slain, d->l.monsters);
    CHECK(ch[a].exp > exp, "no exp for monsters");
    CHECK(percent_of(d, d->m) == 100, "%d percent", percent_of(d, d->m));
    CHECK(!d->state && !dun_closes_at(c), "open while the boss lives");

    exp = ch[a].exp;
    pts = mil->military_pts;
    slay_boss(d, a);
    CHECK(d->state == 1 && d->m[0].credited && d->m[0].is_first, "boss");
    CHECK(shrines(a)->continuity == 31, "next level: %d", shrines(a)->continuity);
    CHECK(ch[a].exp - exp >= dun_first_exp(30, 30), "first time: %d exp, not %d", ch[a].exp - exp, dun_first_exp(30, 30));
    CHECK(mil->military_pts - pts == dun_first_military(30, 30), "%d points", mil->military_pts - pts);

    // each shrine once
    exp = ch[a].exp;
    touch(d, a, DUNM_EXP);
    n = ch[a].exp - exp;
    CHECK(n == dun_shrine_exp(30, 30, total(d)) || n > dun_shrine_exp(30, 30, total(d)) * 9 / 10, "shrine of experience: %d", n);
    exp = ch[a].exp;
    touch(d, a, DUNM_EXP);
    CHECK(ch[a].exp == exp, "it paid twice");
    pts = mil->military_pts;
    touch(d, a, DUNM_MILITARY);
    touch(d, a, DUNM_MILITARY);
    CHECK(mil->military_pts - pts >= dun_military(30, 30) / 100 && mil->military_pts - pts <= dun_military(30, 30) / 100 + 1, "shrine of the army: %d", mil->military_pts - pts);
    CHECK(waits_for(d, d->m, 0) == 1, "one left");
    tick(TICKS * 90);
    CHECK(d->number && d->state == 1, "a shrine is left, it stays open");

    in = create_item("treasure_64"); // an Orb of Enhancement
    CHECK(give_char_item(a, in), "no room for an orb");
    n = it[in].quality;
    touch(d, a, DUNM_ORB);
    CHECK(it[in].quality - n == dun_orb_strength(30, 30), "orb: %d stronger", it[in].quality - n);
    n = it[in].quality;
    touch(d, a, DUNM_ORB);
    CHECK(it[in].quality == n, "orb twice");
    CHECK(!waits_for(d, d->m, 0), "all taken");

    // the body of a player in there goes to the grave keeper
    buried = 0;
    body = create_item("dead_body");
    it[body].flags |= IF_PLAYERBODY;
    create_item_container(body);
    add_item_container(it[body].content, create_item("steelbar"), -1);
    CHECK(drop_item_extended(body, ch[a].x, ch[a].y, 4), "no room for the body");

    ID = d->number;
    sents = 0;
    if (waits_for(d, d->m, 1)) d->m[0].passed = ~0u;
    tick(TICKS * (DUN_DONE_TIME - 5));
    CHECK(d->number == ID && d->state == 2, "closing, state %d", d->state);
    tick(TICKS * 8);
    CHECK(!d->number, "still there after all rewards are taken");
    CHECK(slot_at(ch[a].x, ch[a].y) < 0 && ch[a].x, "he is safe outside");
    CHECK(buried == 1, "%d things for the grave keeper", buried);
    for (n = k = 0; n < sents; n++) k += sent[n].kind == 5 && sent[n].b[1] == 1;
    CHECK(k == 1 && sent[sents - 1].kind == 5, "%d times told that it is closed", k);

    // again at the same level: no first time
    d = open_it(a, 30);
    CHECK(d != NULL, "again");
    exp = ch[a].exp;
    slay(d, a, 1000);
    exp = ch[a].exp;
    slay_boss(d, a);
    CHECK(!d->m[0].is_first && ch[a].exp - exp < 200, "the second time the boss pays %d", ch[a].exp - exp);
    CHECK(shrines(a)->continuity == 31, "31 stays");
    close_dungeon(d, "test");

    // running past everything: a small share, the rest when he slays them after all
    d = open_it(a, 31);
    exp = ch[a].exp;
    slay_boss(d, a);
    n = ch[a].exp - exp;
    CHECK(d->m[0].credited && n < dun_first_exp(31, 31) / 10, "only the boss slain pays %d", n);
    CHECK(shrines(a)->continuity == 32, "but the level is open");
    slay(d, a, 1000);
    n = ch[a].exp - exp;
    CHECK(n >= dun_first_exp(31, 31) && d->m[0].first_paid == 100, "with the others: %d", n);
    close_dungeon(d, "test");
    tick(1);
    gone(a);
}

static void together(void) {
    int a, b, c, ID, exp;
    struct dungeon *d;

    where = "together";
    a = player_new("Dora", 20);
    b = player_new("Emil", 20);
    c = player_new("Fred", 20);
    group_cnt = 3;
    group[0] = ch[a].ID;
    group[1] = ch[b].ID;
    group[2] = ch[c].ID;
    shrines(a)->continuity = 20;
    shrines(b)->continuity = 19; // the boss is one above his own
    shrines(c)->continuity = 12;
    d = open_it(a, 20);
    CHECK(d && d->members == 3 && d->l.size == 3, "all three who stand there are in");
    if (!d) return;
    CHECK(d->l.monsters >= 60 * dun_size_count[3] / 100, "%d monsters for three", d->l.monsters);
    say_to(b, "enter");
    say_to(c, "enter");
    tick(1);
    CHECK(in_it(b, d) && in_it(c, d), "they enter");
    group_cnt = 0; // leaving the group changes nothing

    slay(d, a, 1000);
    // Emil dies shortly before the end and comes back
    ID = ch[b].ID;
    teleport_char_driver_extended(b, 245, 250, 6);
    tick(1);
    slay_boss(d, a);
    CHECK(d->m[0].credited && d->m[2].credited && !d->m[1].credited, "those inside");
    CHECK(shrines(a)->continuity == 21 && shrines(c)->continuity == 12, "Dora 21, and Fred is two below: %d", shrines(c)->continuity);
    exp = ch[b].exp;
    say_to(b, "enter");
    tick(1);
    CHECK(in_it(b, d) && member_of(d, ID)->credited && shrines(b)->continuity == 21, "Emil comes back for his part");
    CHECK(ch[b].exp > exp, "and is paid");
    CHECK(!dun_is_paid(paid(b), 19) && dun_is_paid(paid(b), 20), "19, which he skipped, can still be paid");

    // one takes everything, the others still have theirs
    touch(d, a, DUNM_EXP);
    touch(d, a, DUNM_EXP);
    CHECK(waits_for(d, member_of(d, ch[b].ID), 0) == 3, "Emil's shrines");
    close_dungeon(d, "test");
    tick(1);
    gone(a);
    gone(b);
    gone(c);
}

static void rare(void) {
    struct dungeon *d;
    struct shrine_ppd *s;
    int a, n, saves;

    where = "rare shrines";
    a = player_new("Gina", 99);
    s = shrines(a);
    s->continuity = 99;
    d = open_it(a, 99);
    CHECK(d && mark_nr(d, DUNM_GATE) >= 0 && !d->item[mark_nr(d, DUNM_GATE)], "the gate is not there yet");
    if (!d) return;
    slay(d, a, 1000);
    slay_boss(d, a);
    CHECK(d->item[mark_nr(d, DUNM_GATE)], "the gate");
    dungeon_item(d->item[mark_nr(d, DUNM_GATE)], a);
    tick(1);
    CHECK(ch[a].x < 60 && ch[a].y > 244, "the hall of the Wizard: %d,%d", ch[a].x, ch[a].y);
    CHECK(s->continuity == 100, "all levels");
    close_dungeon(d, "test");

    // one of 3.5's shrines, put into a dungeon by hand
    teleport_char_driver_extended(a, 249, 249, 6);
    d = open_it(a, 20);
    n = mark_nr(d, DUNM_EXP);
    d->old = dun_old; // Security
    d->l.mark[n].what = DUNM_OLD;
    it[d->item[n]].drdata[0] = d->old->nr;
    it[d->item[n]].drdata[1] = d->old->depth;
    ch[a].saves = saves = 1;
    touch(d, a, DUNM_OLD);
    CHECK(ch[a].saves == saves, "not without a fight");
    d->m[0].slain = 1000;
    touch(d, a, DUNM_OLD);
    CHECK(ch[a].saves == saves + 1 && (d->m[0].taken >> n & 1) && (s->used[54 / 32] >> (54 & 31) & 1), "a save, %d", ch[a].saves);

    // welding: used up by /weld, and there again in the next dungeon
    n = mark_nr(d, DUNM_MILITARY);
    d->l.mark[n].what = DUNM_WELD;
    touch(d, a, DUNM_WELD);
    tick(TICKS * 2);
    CHECK(!(d->m[0].taken >> n & 1), "looking is free");
    shrine_set(WELD_NR, s);
    tick(TICKS * 2);
    CHECK(d->m[0].taken >> n & 1, "used up");
    close_dungeon(d, "test");
    d = open_it(a, 10);
    CHECK(!(s->used[WELD_NR / 32] >> (WELD_NR & 31) & 1), "the next one works again");
    close_dungeon(d, "test");
    tick(1);
    gone(a);
}

// The boss fights, marks the ground and calls help.
static void boss_fight(void) {
    int a, n, hurt_at, low, helpers = 0;
    struct dungeon *d;
    struct dungeon_mob_data *dat;

    where = "boss";
    a = player_new("Hans", 50);
    shrines(a)->continuity = 50;
    d = open_it(a, 50);
    teleport_char_driver_extended(a, edge_x(d->slot) + d->l.mark[1].x + 2, edge_y(d->slot) + d->l.mark[1].y, 3);
    look_around(d, d->m);
    dat = get_data(d->boss, DRD_DUNGEONMOB, sizeof(*dat));
    hurt_at = ch[a].hp;
    for (n = 0; n < 40 && !dat->marked; n++) tick(TICKS);
    CHECK(dat->marked, "marks no ground");
    tick(TICKS * 6);
    CHECK(ch[a].hp < hurt_at, "does not hurt");
    low = ch[d->boss].value[0][V_HP] * POWERSCALE;
    hurt(d->boss, low / 2 + POWERSCALE, a, 1, 0, 0);
    tick(TICKS * 10);
    for (n = getfirst_char(); n; n = getnext_char(n)) helpers += ch[n].driver == CDR_DUNGEONMOB && ch[n].class == 0;
    CHECK(helpers >= 2, "%d helpers", helpers);
    close_dungeon(d, "test");
    for (n = getfirst_char(), helpers = 0; n; n = getnext_char(n)) helpers += ch[n].driver == CDR_DUNGEONMOB || ch[n].driver == CDR_DUNGEONBOSS;
    CHECK(!helpers, "%d monsters left", helpers);
    tick(1);
    gone(a);
}

// Ordinary monsters find a player who runs, and block him.
static void hunted(void) {
    int a, n, hp;
    struct dungeon *d;

    where = "hunted";
    a = player_new("Ines", 30);
    shrines(a)->continuity = 30;
    d = open_it(a, 30);
    n = 0;
    teleport_char_driver_extended(a, edge_x(d->slot) + d->l.pack[n].m[0].x, edge_y(d->slot) + d->l.pack[n].m[0].y, 5);
    tick(1);
    hp = ch[a].hp;
    tick(TICKS * 8);
    CHECK(ch[a].hp < hp, "a group beside him did nothing");
    close_dungeon(d, "test");
    tick(1);
    gone(a);
}

static double ms(void) {
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

// All places taken, with a player fighting in each.
static void crowd(void) {
    static int p[DUN_SLOTS + 1];
    int n, chars = used_chars, items = used_items, most = 0, left;
    double t, open_most = 0, idle, busy;
    char name[20];

    where = "crowd";
    t = ms();
    tick(TICKS * 10);
    idle = (ms() - t) / (TICKS * 10);
    for (n = 0; n <= DUN_SLOTS; n++) {
        snprintf(name, sizeof(name), "Crowd%c%c", 'a' + n / 26, 'a' + n % 26);
        p[n] = player_new(name, 50);
        shrines(p[n])->continuity = 50;
        t = ms();
        say_to(p[n], "create 50");
        open_most = max(open_most, ms() - t);
        if (n < DUN_SLOTS) CHECK(mine(p[n]), "dungeon %d", n);
        else CHECK(!mine(p[n]), "one more than there is room for");
        tick(1);
    }
    for (n = 0; n < DUN_SLOTS; n++) { // into the middle of it
        struct dungeon *d = mine(p[n]);

        teleport_char_driver_extended(p[n], edge_x(d->slot) + d->l.pack[d->l.packs / 2].m[0].x, edge_y(d->slot) + d->l.pack[d->l.packs / 2].m[0].y, 5);
        CHECK(gearcap(p[n]) >= 0, "gear cap");
    }
    t = ms();
    tick(TICKS * 20);
    busy = (ms() - t) / (TICKS * 20);
    most = used_chars;
    printf("%d dungeons at once: %.2f ms a tick with a fight in each (%.3f ms with none), %d characters, %d items more, opening takes at most %.0f ms, %.1f MB for the state\n", DUN_SLOTS, busy, idle, most, used_items - items, open_most, sizeof(dungeon) / 1e6);
    CHECK(most < maxchars * 4 / 5, "%d characters of %d", most, maxchars);
    for (n = 0; n < DUN_SLOTS; n++)
        if (dungeon[n].number) close_dungeon(dungeon + n, "test");
    for (n = 0; n <= DUN_SLOTS; n++) gone(p[n]);
    tick(TICKS * 2);
    for (n = 0, left = 0; n < DUN_COLS * DUN_SIZE * DUN_COLS * DUN_SIZE; n++) left += map[DUN_EDGE + n % (DUN_COLS * DUN_SIZE) + (DUN_EDGE + n / (DUN_COLS * DUN_SIZE)) * MAXMAP].it != 0;
    CHECK(!left, "%d things left on the ground", left);
    CHECK(used_chars == chars, "%d characters left", used_chars - chars);
    CHECK(used_items == items, "%d items left", used_items - items);
}

static void crashed(int nr) {
    void *at[30];

    printf("FAIL crash (signal %d) in %s\n", nr, where);
    fflush(stdout);
    backtrace_symbols_fd(at, backtrace(at, ARRAYSIZE(at)), 1);
    _exit(1);
}

int main(void) {
    int cn;

    signal(SIGSEGV, crashed);
    setvbuf(stdout, NULL, _IOLBF, 0);

    maxchars = 2048; // server.c
    maxitem = 2048 * 12 + 10240;
    maxeffect = 2048;
    areaID = 14;
    areaM = 1;
    new_dungeons = 1;
    srand(getenv("SEED") ? atoi(getenv("SEED")) : 1); // SEED=7: another run of the dice
    ticker = 100000;
    player = nobody;

    if (!init_mem() || !init_prof() || !init_log() || !init_sector() || !init_los() || !init_timer() || !init_notify() || !init_create() || !init_lib() || !init_path() || !init_effect() || !init_container()) {
        printf("FAIL the world didn't start\n");
        return 1;
    }
    for (cn = getfirst_char(); cn; cn = getnext_char(cn))
        if (ch[cn].driver == CDR_RANDOMMASTER) master = cn;
    tick(TICKS * 2);
    where = "start";
    CHECK(master && ready, "no Apprentice");

    opening();
    rewards();
    together();
    rare();
    boss_fight();
    hunted();
    crowd();

    printf("random dungeons in the game: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
