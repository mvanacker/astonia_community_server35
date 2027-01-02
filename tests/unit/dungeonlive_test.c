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
#include "../../src/dungeonlive.h"
static int wanted = -1; // the shrine of the next dungeon, -1: by chance
static int test_shrine(int depth, int worth, int old, int roll) { return wanted >= 0 ? wanted : dun_shrine(depth, worth, old, roll); }
#define dun_shrine test_shrine
static int only = -1; // TYPE=1: only this type of dungeon, -1: by chance
static int test_type(int roll) { return only >= 0 ? only : dun_draw_type(roll); }
#define dun_draw_type test_type
#include "../../src/dungeonlive.c"

#include "direction.h"
#include "error.h"
#include "item_id.h"
#include "mem.h"
#include "path.h"
#include "sector.h"
#include "essence.h"
#include "exchange.h"
#include "lordattack.h"
#include "intent.h"
#include "do.h"
#include "act.h"
#include "tool.h"

extern int maxchars, maxitem, maxeffect, used_chars, used_items;
extern int dlight;
void tick_char(void);
int driver(int type, int nr, int obj, int ret, int lastact); // random.c
int analyse_text_driver(int cn, int type, char *text, int co);
void turn_seyan(int cn); // gatekeeper.c
int check_first_kill(int cn, int nr);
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

int __wrap_party_id(int cn) {
    int cID[PARTY_MAX];

    return __wrap_party_members(cn, cID) > 0;
}

int __wrap_party_near(int ID, int co, int who[PARTY_MAX]) { // all of them help
    int cn, cnt = 0;

    for (cn = getfirst_char(); ID && cn; cn = getnext_char(cn))
        if (cn != co && (ch[cn].flags & CF_PLAYER) && __wrap_party_id(cn) && killshare_party_near(co, cn)) who[cnt++] = cn;
    return cnt;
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

static struct {
    int ID;
    char name[40];
} kept[300]; // what the grave keeper got for whom
static int kept_cnt;
void __wrap_exchange_grave(int cID, const int *item, int cnt) {
    for (; cnt-- && kept_cnt < ARRAYSIZE(kept); item++) {
        kept[kept_cnt].ID = cID;
        strcpy(kept[kept_cnt++].name, it[*item].name);
    }
}

static int risen;
int __wrap_save_char(int cn, int area) { // after his death, on the way to where he rests: there is no database here
    risen++;
    return 1;
}

static int kept_for(int ID, const char *name) { // NULL: any
    int n, cnt = 0;

    for (n = 0; n < kept_cnt; n++) cnt += kept[n].ID == ID && (!name || !strcmp(kept[n].name, name));
    return cnt;
}

static void connected(void);

// A player who strikes at his foe and leaves marked ground, half a second after he could see the marks.
static int fighter, foe, saw;

// The marks that will still hit, as the players are told of them.
static struct {
    struct lord_mark m; // ticks: when it hits
    int cn, serial;
} marks[256];
static int mark_cnt;

static int pending(int n) { return ticker < marks[n].m.ticks && ch[marks[n].cn].flags && ch[marks[n].cn].serial == marks[n].serial && !(ch[marks[n].cn].flags & CF_DEAD); }

static void mark(int cn, const struct lord_mark *m, int cnt) {
    int n, k;

    for (n = k = 0; n < mark_cnt; n++)
        if (pending(n)) marks[k++] = marks[n];
    for (n = 0; n < cnt && k < ARRAYSIZE(marks); n++) {
        if (m[n].kind == INTENT_CALL) continue; // hurts nobody
        marks[k].m = m[n];
        marks[k].m.ticks += ticker;
        marks[k].cn = cn;
        marks[k++].serial = ch[cn].serial;
    }
    mark_cnt = k;
}

static int marked(int x, int y) {
    int n;

    for (n = 0; n < mark_cnt; n++)
        if (pending(n) && lord_mark_hits(&marks[n].m, x, y)) return 1;
    return 0;
}

void __real_intent_send_marks(int cn, int co, int x, int y, const struct lord_mark *m, int cnt);
void __wrap_intent_send_marks(int cn, int co, int x, int y, const struct lord_mark *m, int cnt) {
    mark(cn, m, cnt);
    __real_intent_send_marks(cn, co, x, y, m, cnt);
}

void __real_intent_check(int cn);
void __wrap_intent_check(int cn) { // the heavy blow of a big one
    if (intent_kind(ch[cn].action) == INTENT_SMASH) {
        struct lord_mark m = {.x1 = ch[cn].act1 % MAXMAP, .y1 = ch[cn].act1 / MAXMAP, .x2 = ch[cn].act1 % MAXMAP, .y2 = ch[cn].act1 / MAXMAP, .radius = intent_radius(INTENT_SMASH), .ticks = intent_ticks_left(ch[cn].duration, ch[cn].step), .kind = INTENT_SMASH};

        mark(cn, &m, 1);
    }
    __real_intent_check(cn);
}

static int way_out(int cn) { // the first step of the shortest way to a tile without a mark, 0: none
    static const int dirs[8] = {DX_RIGHT, DX_LEFT, DX_DOWN, DX_UP, DX_RIGHTDOWN, DX_LEFTUP, DX_RIGHTUP, DX_LEFTDOWN};
    int list[17 * 17], first[17 * 17] = {0}, cnt = 1, n, k, x, y, dx, dy, diag, m;

#define FREE(x, y) (!(map[(x) + (y) * MAXMAP].flags & (MF_MOVEBLOCK | MF_TMOVEBLOCK)))
    list[0] = 8 + 8 * 17;
    first[list[0]] = -1;
    for (n = 0; n < cnt; n++) {
        x = ch[cn].x + list[n] % 17 - 8;
        y = ch[cn].y + list[n] / 17 - 8;
        if (n && !marked(x, y)) return first[list[n]];
        for (k = 0; k < 8; k++) {
            dx2offset(dirs[k], &dx, &dy, &diag);
            m = list[n] + dx + dy * 17;
            if (list[n] % 17 + dx < 0 || list[n] % 17 + dx > 16 || list[n] / 17 + dy < 0 || list[n] / 17 + dy > 16 || first[m]) continue;
            if (!FREE(x + dx, y + dy) || (diag && (!FREE(x + dx, y) || !FREE(x, y + dy)))) continue;
            first[m] = n ? first[list[n]] : dirs[k];
            list[cnt++] = m;
        }
    }
    return 0;
}

static int fights(int cn) {
    const struct dungeon_mob_data *dat = get_data(foe, DRD_DUNGEONMOB, sizeof(*dat));
    int dir;

    ch[cn].speed_mode = SM_NORMAL;
    if (saw && ticker - saw >= TICKS / 2 && (dir = way_out(cn)) && do_walk(cn, dir)) return 1;
    if (!saw && tile_char_dist(cn, foe) < 2 && do_attack(cn, offset2dx(ch[cn].x, ch[cn].y, ch[foe].x, ch[foe].y), foe)) return 1;
    ch[cn].endurance = ch[cn].value[0][V_ENDURANCE] * POWERSCALE;
    ch[cn].speed_mode = SM_FAST;
    if (!saw && ticker >= dat->over && move_driver(cn, ch[foe].x, ch[foe].y, 1)) return 1;
    return do_idle(cn, 2);
}

static int element = -1; // of the marked attacks, -1: the boss's own
int __real_lord_pattern(int el, int nr, int lx, int ly, int px, int py, int (*wall)(int x, int y), struct lord_mark *m);
int __wrap_lord_pattern(int el, int nr, int lx, int ly, int px, int py, int (*wall)(int x, int y), struct lord_mark *m) {
    return __real_lord_pattern(element < 0 ? el : element, element < 0 ? nr : RANDOM(LORD_PATTERNS), lx, ly, px, py, wall, m);
}

int __real_char_driver(int nr, int type, int cn, int ret, int lastact);
int __wrap_char_driver(int nr, int type, int cn, int ret, int lastact) {
    if (type == CDT_DRIVER && cn == fighter) return fights(cn);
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
        if (fighter && !marked(ch[fighter].x, ch[fighter].y)) saw = 0;
        else if (fighter && !saw) saw = ticker;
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

static double ms(void) {
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static int make_ticks; // the longest anybody waited
static double make_most; // ms, the longest of one tick's tries

static void say_to(int cn, const char *text) {
    char buf[200];
    int n, k;
    double t;

    snprintf(buf, sizeof(buf), "%s says: \"%s\"", ch[cn].name, text);
    dungeon_talk(master, cn, analyse_text_driver(master, LOG_TALK, buf, cn), buf);
    for (k = 0; k < DUN_TRIES; k++) { // a layout is made in several ticks
        for (n = 0; n < DUN_SLOTS && !(dungeon[n].number && dungeon[n].making.on); n++);
        if (n == DUN_SLOTS) break;
        t = ms();
        tick(1);
        make_most = max(make_most, ms() - t);
    }
    make_ticks = max(make_ticks, k);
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

static int mate[PARTY_MAX], mates; // those who walk with him

// Visit every room so that all monsters are made, and slay so many of them, an elite counts as several.
static int who_falls; // 0 all, 1 elites only, 2 all but elites

static int slay(struct dungeon *d, int cn, int many) {
    int n, k, done = 0;

    for (n = 0; n < d->l.packs && done < many; n++) {
        d->near[n] = d->near[n] ? ticker : 0;
        teleport_char_driver_extended(cn, edge_x(d->slot) + d->l.pack[n].m[0].x, edge_y(d->slot) + d->l.pack[n].m[0].y, 5);
        look_around(d, member_of(d, ch[cn].ID));
        for (k = 0; k < mates; k++) teleport_char_driver_extended(mate[k], ch[cn].x, ch[cn].y, 3);
        for (k = 0; k < d->l.pack[n].cnt && done < many; k++) {
            int elite = dun_is_elite(d->l.pack[n].m[k].kind);

            if ((d->dead[n] >> k & 1) || dun_weight(d->l.pack[n].m[k].kind) > many - done || (who_falls && elite != (who_falls == 1))) continue;
            if (!lives(d->cn[n][k], d->serial[n][k])) { // they stand in his place
                int x = ch[cn].x, y = ch[cn].y;

                teleport_char_driver_extended(cn, edge_x(d->slot) + d->l.start_x, edge_y(d->slot) + d->l.start_y, 4);
                for (int i = 0; i < mates; i++) teleport_char_driver_extended(mate[i], ch[cn].x, ch[cn].y, 5);
                for (int i = 0; i < 20 && !lives(d->cn[n][k], d->serial[n][k]); i++) { // or the others of his group do
                    mend_packs(d);
                    d->near[n] = ticker;
                    if (i) tick(TICKS);
                }
                teleport_char_driver_extended(cn, x, y, 5);
                for (int i = 0; i < mates; i++) teleport_char_driver_extended(mate[i], x, y, 3);
            }
            CHECK(lives(d->cn[n][k], d->serial[n][k]), "monster %d of group %d is not there", k, n);
            if (!lives(d->cn[n][k], d->serial[n][k])) continue;
            CHECK(ch[d->cn[n][k]].level == d->depth, "level %d", ch[d->cn[n][k]].level);
            kill_char(d->cn[n][k], cn);
            done += dun_weight(d->l.pack[n].m[k].kind);
        }
        tick(1);
    }
    return done;
}

static int to_go(const struct dungeon *d) { return dun_need(d->l.units) - d->slain; } // until the boss's door opens

static void slay_boss(struct dungeon *d, int cn) {
    int k;

    if (!d->open) open_door(d); // by hand
    teleport_char_driver_extended(cn, edge_x(d->slot) + d->l.mark[1].x + 1, edge_y(d->slot) + d->l.mark[1].y, 3);
    look_around(d, member_of(d, ch[cn].ID));
    for (k = 0; k < mates; k++) teleport_char_driver_extended(mate[k], ch[cn].x, ch[cn].y, 3);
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

static void stand_at(struct dungeon *d, int cn, int what);
static void empty(int cn);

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
    say_to(a, "create 250");
    say_to(a, "create 100");
    say_to(a, "enter");
    CHECK(!mine(a) && slot_at(ch[a].x, ch[a].y) < 0, "nothing to enter");
    sents = 0;
    say_to(a, "create 10");
    d = mine(a);
    CHECK(d && in_it(a, d), "level 10 opens");
    if (!d) return;
    tick(1);
    for (n = cnt = 0; n < sents && cnt < 6; n++)
        if (sent[n].cn == ch[a].player) kinds[cnt++] = sent[n].kind;
    CHECK(cnt == 4 && kinds[0] == 1 && kinds[1] == 2 && kinds[2] == 3 && kinds[3] == 4, "%d messages on the way in, the first is %d", cnt, cnt ? kinds[0] : 0);
    CHECK(sent[0].tick == d->opened && sent[0].b[5] == 1 && sent[0].b[6] == 10 && sent[0].b[7] == edge_x(d->slot) && sent[0].b[13] == 1, "start message");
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

// The last message of this kind he was sent, NULL: none
static const unsigned char *last(int cn, int kind) {
    int n;

    for (n = sents - 1; n >= 0; n--)
        if (sent[n].cn == ch[cn].player && sent[n].kind == kind) return sent[n].b;
    return NULL;
}

static int shows(int cn, int what) { // is such a mark on his map? 2: and dimmed
    const unsigned char *b = last(cn, 3);
    int n, at = 2;

    for (n = 0; b && n < b[1]; n++, at += 6 + b[at + 5])
        if (b[at + 3] == what) return b[at + 4] & 2 ? 2 : 1;
    return 0;
}

static int bar(int cn) { return last(cn, 4) ? last(cn, 4)[10] : -1; }

static void before_door(struct dungeon *d, int cn) { // on the side where one comes from
    static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    int n, k, i, x = 0, y = 0;

    for (k = 0; !d->l.room[k].boss; k++);
    for (n = 0; n < d->l.seals * 4; n++) { // beside one of the door's own tiles
        x = d->l.seal_x[n / 4] + dx[n % 4];
        y = d->l.seal_y[n / 4] + dy[n % 4];
        for (i = 0; i < d->l.seals && (d->l.seal_x[i] != x || d->l.seal_y[i] != y); i++);
        if (i == d->l.seals && d->l.tile[y][x] == DUN_FLOOR && dun_room_at(&d->l, x, y) != k) break;
    }
    CHECK(n < d->l.seals * 4, "no place before the door");
    x += edge_x(d->slot);
    y += edge_y(d->slot);
    CHECK(teleport_char_driver_extended(cn, x, y, 3) || abs(ch[cn].x - x) + abs(ch[cn].y - y) < 2, "he doesn't get to the door"); // 0: there already
    look_around(d, member_of(d, ch[cn].ID));
}

// Nobody gets to the boss before the bar is full, and it always can be.
static void sealed(void) {
    int a, n, k, x, y, before;
    struct dungeon *d;
    unsigned char b[DUNMSG_MAX];
    unsigned long long row[DUN_SIZE] = {0};

    where = "the sealed door";
    a = player_new("Sela", 30);
    shrines(a)->continuity = 30;
    sents = 0;
    wanted = DUNM_MILITARY;
    d = open_it(a, 30);
    x = edge_x(d->slot) + d->l.seal_x[0];
    y = edge_y(d->slot) + d->l.seal_y[0];
    tick(TICKS * 2);
    CHECK(bar(a) == 0 && last(a, 4)[11] == 0, "the bar starts at %d", bar(a));
    CHECK((map[x + y * MAXMAP].flags & MF_TMOVEBLOCK) && (map[x + y * MAXMAP].flags & MF_TSIGHTBLOCK), "the door is open");

    // right before the door, and in the very room as a god might: nobody there
    before_door(d, a);
    tick(TICKS * 2);
    CHECK(!lives(d->boss, d->boss_serial) && !shows(a, DUNM_BOSS), "the boss is there, or on the map");
    dungeon_item(d->seal[0], a); // says what to do
    teleport_char_driver_extended(a, edge_x(d->slot) + d->l.mark[1].x, edge_y(d->slot) + d->l.mark[1].y, 3);
    look_around(d, d->m);
    tick(1);
    CHECK(!lives(d->boss, d->boss_serial), "the boss can be met before his door opens");

    // the shrine sleeps, and is on nobody's map though he stands before it
    stand_at(d, a, DUNM_MILITARY);
    look_around(d, d->m);
    tick(TICKS * 2);
    touch(d, a, DUNM_MILITARY);
    CHECK(!d->m[0].taken && !shows(a, DUNM_MILITARY) && !waits_for(d, d->m, 0), "the shrine is awake or on the map");

    // some get lost: removed by a god, carried away, or there is no place for them
    for (n = k = 0; n < d->l.packs && k < 3; n++) {
        if (!d->near[n] || !d->l.pack[n].cnt) continue;
        if (!k) remove_destroy_char(d->cn[n][0]);
        else teleport_char_driver_extended(d->cn[n][0], 245, 240, 5);
        k++;
        tick(TICKS * 2);
        CHECK(lives(d->cn[n][0], d->serial[n][0]) && slot_at(ch[d->cn[n][0]].x, ch[d->cn[n][0]].y) == d->slot, "one that got lost is not there again");
        before = used_chars;
        d->near[n] = ticker;
        mend_packs(d);
        CHECK(used_chars == before, "twice the same monsters");
    }
    for (n = 0; n < d->l.packs && d->near[n]; n++);
    before = d->slain;
    for (y = 0; y < DUN_SIZE; y++)
        for (x = 0; x < DUN_SIZE; x++) row[y] |= (unsigned long long)(map[edge_x(d->slot) + x + (edge_y(d->slot) + y) * MAXMAP].flags & MF_TMOVEBLOCK ? 1 : 0) << x, map[edge_x(d->slot) + x + (edge_y(d->slot) + y) * MAXMAP].flags |= MF_TMOVEBLOCK;
    d->near[n] = ticker;
    for (k = 0; k < (DUN_LOST_TIME + 3) * TICKS; k++) {
        d->near[n] = ticker;
        tick(1);
    }
    for (y = 0; y < DUN_SIZE; y++)
        for (x = 0; x < DUN_SIZE; x++)
            if (!(row[y] >> x & 1) && !map[edge_x(d->slot) + x + (edge_y(d->slot) + y) * MAXMAP].ch) map[edge_x(d->slot) + x + (edge_y(d->slot) + y) * MAXMAP].flags &= ~MF_TMOVEBLOCK;
    for (k = x = 0; k < d->l.pack[n].cnt; k++) // a monster that walks away makes room for one
        if (!lives(d->cn[n][k], d->serial[n][k])) x += dun_weight(d->l.pack[n].m[k].kind);
    CHECK(x && d->slain == before + x && d->m[0].slain == d->slain, "%d of %d that have no place count as slain", d->slain - before, x);

    // the last but one, and the last
    slay(d, a, to_go(d) - 1);
    tick(TICKS * 2);
    CHECK(!d->open && d->seal[0] && bar(a) > 200 && bar(a) < 255, "open too early, bar %d", bar(a));
    before_door(d, a);
    tick(TICKS * 2);
    CHECK(known(d, d->l.seal_x[0], d->l.seal_y[0]) && d->l.tile[d->l.seal_y[0]][d->l.seal_x[0]] == DUN_DOOR, "he has not seen the door");
    before = sents;
    slay(d, a, 1);
    tick(TICKS * 2);
    CHECK(d->open && !d->seal[0] && bar(a) == 255 && last(a, 4)[11] == 1 && shows(a, DUNM_BOSS) == 1, "still closed, bar %d", bar(a));
    row[d->l.seal_y[0]] = 1ull << d->l.seal_x[0];
    for (n = d->l.seal_y[0] + 1; n < DUN_SIZE; n++) row[n] = 0;
    for (n = 0; n < d->l.seal_y[0]; n++) row[n] = 0;
    CHECK(dun_msg_tiles(b, &d->l, row) == 6 && b[5] == 1, "the door is still on the map");
    for (n = before, k = 0; n < sents; n++) k += sent[n].kind == 2;
    CHECK(k, "nobody is told that the door is open");
    slay_boss(d, a);
    tick(TICKS * 2);
    CHECK(d->state == 1 && last(a, 4)[11] == 2 && shows(a, DUNM_BOSS) == 2 && shows(a, DUNM_MILITARY) == 1, "the boss's death shows the shrine");
    close_dungeon(d, "test");
    wanted = -1;
    tick(1);
    gone(a);
}

static void rewards(void) {
    int a, n, exp, pts, in, ID, body, k, pot;
    struct dungeon *d;
    struct military_ppd *mil;

    where = "rewards";
    a = player_new("Carl", 30);
    shrines(a)->continuity = 30;
    wanted = DUNM_MILITARY;
    d = open_it(a, 30);
    CHECK(d != NULL, "opens");
    if (!d) return;
    mil = set_data(a, DRD_MILITARY_PPD, sizeof(struct military_ppd));
    pot = dun_boss_exp(pot_of(d, a), 100);

    // all monsters near the entrance come out of the layout, sleep and come back
    k = to_go(d) / 2;
    slay(d, a, k);
    CHECK(d->slain == k && percent_of(d, d->m) < 100, "%d slain", d->slain);
    teleport_char_driver_extended(a, edge_x(d->slot) + d->l.start_x, edge_y(d->slot) + d->l.start_y, 3);
    tick(SLEEP_TIME * 2 + TICKS * 2);
    for (n = k = 0; n < d->l.packs; n++) k += d->near[n] != 0;
    CHECK(k < d->l.packs, "nobody sleeps");

    exp = ch[a].exp;
    slay(d, a, to_go(d));
    CHECK(ch[a].exp > exp, "no exp for monsters");
    CHECK(d->open && !d->state && !dun_closes_at(&d->clock), "open while the boss lives");

    exp = ch[a].exp;
    pts = mil->military_pts;
    slay_boss(d, a);
    CHECK(d->state == 1 && d->m[0].credited && d->m[0].is_first && percent_of(d, d->m) == 100, "boss, at %d percent", percent_of(d, d->m));
    CHECK(shrines(a)->continuity == 31, "next level: %d", shrines(a)->continuity);
    n = ch[a].exp - exp;
    CHECK(n >= dun_first_exp(30, 30, 0) + pot && n < dun_first_exp(30, 30, 0) + pot + 300, "first time: %d exp, not %d", n, dun_first_exp(30, 30, 0) + pot);
    CHECK(mil->military_pts - pts == dun_first_military(30, 30), "%d points", mil->military_pts - pts);

    // the shrine, once
    CHECK(waits_for(d, d->m, 0) == 1, "one left");
    tick(TICKS * 90);
    CHECK(d->number && d->state == 1, "a shrine is left, it stays open");
    pts = mil->military_pts;
    touch(d, a, DUNM_MILITARY);
    touch(d, a, DUNM_MILITARY);
    n = mil->military_pts - pts;
    CHECK(n >= dun_shrine_military(30, 30, 1) / 100 && n <= dun_shrine_military(30, 30, 1) / 100 + 1, "shrine of the army: %d", n);
    CHECK(!waits_for(d, d->m, 0), "taken");

    // the body of a player in there goes to the grave keeper
    buried = 0;
    body = create_item("dead_body");
    it[body].flags |= IF_PLAYERBODY;
    create_item_container(body);
    add_item_container(it[body].content, create_item("steelbar"), -1);
    CHECK(drop_item_extended(body, ch[a].x, ch[a].y, 4), "no room for the body");

    ID = d->number;
    sents = 0;
    tick(TICKS * (DUN_DONE_TIME - 5));
    CHECK(d->number == ID && d->state == 2, "closing, state %d", d->state);
    tick(TICKS * 8);
    CHECK(!d->number, "still there after all rewards are taken");
    CHECK(slot_at(ch[a].x, ch[a].y) < 0 && ch[a].x, "he is safe outside");
    CHECK(buried == 1, "%d things for the grave keeper", buried);
    for (n = k = 0; n < sents; n++) k += sent[n].kind == 5 && sent[n].b[1] == 1;
    CHECK(k == 1 && sent[sents - 1].kind == 5, "%d times told that it is closed", k);

    // again at the same level, with a shrine for an orb he has not with him
    wanted = DUNM_ORB;
    d = open_it(a, 30);
    CHECK(d != NULL, "again");
    slay(d, a, to_go(d));
    exp = ch[a].exp;
    slay_boss(d, a);
    n = ch[a].exp - exp;
    k = dun_boss_exp(pot_of(d, a), 100);
    CHECK(!d->m[0].is_first && n >= k && n < k + 300, "the second time the boss pays %d, not %d", n, k);
    CHECK(shrines(a)->continuity == 31, "31 stays");
    empty(a);
    touch(d, a, DUNM_ORB);
    tick(TICKS * 90);
    CHECK(d->number && !d->m[0].taken && waits_for(d, d->m, 1) == 1 && d->closes, "no time to fetch an orb");
    in = create_item("treasure_64"); // an Orb of Enhancement
    CHECK(give_char_item(a, in), "no room for an orb");
    n = it[in].quality;
    touch(d, a, DUNM_ORB);
    CHECK(it[in].quality - n == dun_shrine_orb(30, 30), "orb: %d stronger", it[in].quality - n);
    n = it[in].quality;
    touch(d, a, DUNM_ORB);
    CHECK(it[in].quality == n, "orb twice");
    tick(TICKS * (DUN_DONE_TIME + 3));
    CHECK(!d->number, "open after the shrine was used");

    // none at all: closing at once
    wanted = 0;
    d = open_it(a, 31);
    slay(d, a, to_go(d));
    slay_boss(d, a);
    tick(TICKS * 2);
    CHECK(d->state == 2 && d->closes, "no shrine, and it waits for what?");
    tick(TICKS * (DUN_DONE_TIME + 2));
    CHECK(!d->number, "still there");
    wanted = -1;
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
    wanted = DUNM_MILITARY;
    d = open_it(a, 20);
    wanted = -1;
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

    // one has used the shrine, the others still can
    touch(d, a, DUNM_MILITARY);
    CHECK(!waits_for(d, member_of(d, ch[a].ID), 0) && waits_for(d, member_of(d, ch[b].ID), 0) == 1, "Emil's turn at the shrine");
    close_dungeon(d, "test");
    tick(1);
    gone(a);
    gone(b);
    gone(c);
}

// Each elite pays those who helped to slay him, the first three more, and the boss does not pay it again.
static void elites(void) {
    int a, b, n, k, cn, exp, other, nth = 0, own, near, nears = 0;
    struct dungeon *d;

    where = "elites";
    a = player_new("Olga", 40);
    b = player_new("Paul", 40);
    shrines(a)->continuity = 40;
    group_cnt = 2;
    group[0] = ch[a].ID;
    group[1] = ch[b].ID;
    d = open_it(a, 40);
    say_to(b, "enter");
    tick(1);
    for (n = 0; n < d->l.packs; n++) {
        if (!dun_is_elite(d->l.pack[n].m[0].kind)) continue;
        teleport_char_driver_extended(a, edge_x(d->slot) + d->l.pack[n].m[0].x, edge_y(d->slot) + d->l.pack[n].m[0].y, 5);
        look_around(d, d->m);
        cn = d->cn[n][0];
        k = d->l.pack[n].m[0].kind;
        CHECK(lives(cn, d->serial[n][0]) && ch[cn].sprite >= ELITE_SPRITE && ch[cn].sprite < ELITE_SPRITE + ELITE_SPRITES && ch[cn].hp > 10 * POWERSCALE, "elite %d is %s, sprite %d", k, ch[cn].name, ch[cn].sprite);
        CHECK((ch[cn].value[1][V_FIRE] > 1) == (k == DUNK_FIRE) && (ch[cn].value[1][V_FLASH] > 1) == (k == DUNK_STORM) && (ch[cn].value[1][V_FREEZE] > 1) == (k == DUNK_FROST), "%s casts something else", ch[cn].name);
        exp = ch[a].exp;
        other = ch[b].exp;
        own = d->slain;
        near = killshare_party_near(cn, b) ? 1 : 0;
        nth++;
        kill_char(cn, a);
        tick(1);
        k = dun_elite_exp(pot_of(d, a), nth);
        CHECK(ch[a].exp - exp >= k && ch[a].exp - exp < k + 300, "elite %d pays %d, not %d", nth, ch[a].exp - exp, k);
        nears += near;
        CHECK((ch[b].exp - other > 300) == near && d->slain == own + DUN_ELITE_WEIGHT, "Paul, %s, has %d, and %d slain", near ? "near" : "not near", ch[b].exp - other, d->slain - own);
        CHECK(a == d->m[0].cn && d->m[0].elites == nth && d->m[1].elites == nears, "%d and %d counted", d->m[0].elites, d->m[1].elites);
    }
    CHECK(nth == DUNG_ELITES, "%d elites", nth);
    close_dungeon(d, "test");
    group_cnt = 0;
    tick(1);
    gone(a);
    gone(b);
}

// Who is paid for an elite does not hang on the party, nor on a level far above the dungeon.
static void elites_shared(void) {
    int far = 0;
    int p[3], other, n, k, cn, was[4], level, x, y;
    struct dungeon *d;
    struct dun_pack *pack;

    where = "elites shared";
    for (level = 40; level <= 60; level += 20) {
        p[0] = player_new("Quin", level);
        p[1] = player_new("Rita", level);
        p[2] = player_new("Sven", level);
        other = player_new("Theo", level);
        shrines(p[0])->continuity = 40;
        group_cnt = 3;
        for (n = 0; n < 3; n++) group[n] = ch[p[n]].ID;
        d = open_it(p[0], 40);
        say_to(p[1], "enter");
        say_to(p[2], "enter");
        tick(1);
        CHECK(in_it(p[1], d) && in_it(p[2], d), "they enter");
        if (level == 40) group_cnt = 0; // the group breaks up
        for (n = k = 0; n < d->l.packs; n++) { // the elite farthest from the entrance, where Sven waits
            if (!dun_is_elite(d->l.pack[n].m[0].kind)) continue;
            x = abs(d->l.pack[n].m[0].x - d->l.start_x) + abs(d->l.pack[n].m[0].y - d->l.start_y);
            y = abs(d->l.pack[k].m[0].x - d->l.start_x) + abs(d->l.pack[k].m[0].y - d->l.start_y);
            if (!dun_is_elite(d->l.pack[k].m[0].kind) || x > y) k = n;
        }
        pack = d->l.pack + k;
        for (n = 0, x = -1; n < 49 && x < 0; n++) { // near him, but not on the place of one of them
            x = pack->m[0].x + n % 7 - 3;
            y = pack->m[0].y + n / 7 - 3;
            if (x < 1 || y < 1 || x > DUN_SIZE - 2 || y > DUN_SIZE - 2 || d->l.tile[y][x] != DUN_FLOOR) x = -1;
            for (cn = 0; cn < pack->cnt && x >= 0; cn++)
                if (abs(pack->m[cn].x - x) < 2 && abs(pack->m[cn].y - y) < 2) x = -1;
        }
        CHECK(x >= 0, "no place beside the elite");
        for (n = 0; n < 2; n++) teleport_char_driver_extended(p[n], edge_x(d->slot) + x, edge_y(d->slot) + y, 2);
        for (n = was[0] = 0; n < DUN_SIZE * DUN_SIZE; n++) { // and Sven as far away as he can be
            x = n % DUN_SIZE;
            y = n / DUN_SIZE;
            if (d->l.tile[y][x] != DUN_FLOOR || dun_room_at(&d->l, x, y) < 0 || d->l.room[dun_room_at(&d->l, x, y)].boss || max(abs(x - pack->m[0].x), abs(y - pack->m[0].y)) <= was[0]) continue;
            was[0] = max(abs(x - pack->m[0].x), abs(y - pack->m[0].y));
            far = n;
        }
        teleport_char_driver_extended(p[2], edge_x(d->slot) + far % DUN_SIZE, edge_y(d->slot) + far / DUN_SIZE, 1);
        look_around(d, d->m);
        mend_packs(d);
        cn = d->cn[k][0];
        CHECK(lives(cn, d->serial[k][0]), "no elite");
        CHECK(!killshare_party_near(cn, p[2]), "Sven stands near him"); // no test otherwise
        teleport_char_driver_extended(other, ch[cn].x, ch[cn].y, 5); // no member: whatever he does, nothing for him
        killshare_record(cn, p[0], 1000);
        killshare_record(cn, p[1], 1000);
        killshare_record(cn, other, 1000);
        for (n = 0; n < 3; n++) was[n] = ch[p[n]].exp;
        was[3] = ch[other].exp;
        kill_char(cn, p[0]);
        x = dun_elite_exp(pot_of(d, p[0]), 1);
        CHECK(ch[p[0]].exp - was[0] >= x && ch[p[1]].exp - was[1] >= x, "level %d: %d and %d, not %d", level, ch[p[0]].exp - was[0], ch[p[1]].exp - was[1], x);
        CHECK(ch[p[2]].exp == was[2] && !d->m[2].elites, "who waits at the entrance has %d", ch[p[2]].exp - was[2]);
        CHECK(ch[other].exp - was[3] < x / 2 && d->m[0].elites == 1 && d->m[1].elites == 1, "who is no member has %d", ch[other].exp - was[3]);
        close_dungeon(d, "test");
        group_cnt = 0;
        tick(1);
        for (n = 0; n < 3; n++) gone(p[n]);
        gone(other);
    }
}

// The few minutes for a rare shrine, or to fetch an orb, hold outside too.
static void comes_back(void) {
    static const int what[] = {DUNM_ORB, DUNM_WELD, DUNM_OLD};
    int a, n;
    struct dungeon *d;

    where = "comes back";
    a = player_new("Uwe", 50);
    shrines(a)->continuity = 50;
    empty(a);
    for (n = 0; n < 3; n++) {
        wanted = what[n];
        d = open_it(a, 50);
        slay(d, a, to_go(d));
        slay_boss(d, a);
        if (n == 0) touch(d, a, DUNM_ORB);
        tick(TICKS * 3);
        teleport_char_driver_extended(a, 249, 249, 6);
        tick(TICKS * 200);
        CHECK(d->number && any_of(ch[a].ID) == d, "shrine %d is gone while he fetches something", what[n]);
        say_to(a, "enter");
        tick(TICKS * 2);
        CHECK(in_it(a, d) && waits_for(d, d->m, 1) == 1, "shrine %d doesn't wait for him", what[n]);
        teleport_char_driver_extended(a, 249, 249, 6);
        tick(TICKS * 400);
        CHECK(!d->number, "shrine %d: open for ever", what[n]);
    }
    wanted = -1;
    gone(a);
}

static int carries(int cn, const char *name) { // NULL: anything
    int n, cnt = 0;

    for (n = 30; n < INVENTORYSIZE; n++) cnt += ch[cn].item[n] && (!name || !strcmp(it[ch[cn].item[n]].name, name));
    return cnt + (ch[cn].citem && (!name || !strcmp(it[ch[cn].citem].name, name)));
}

// A piece of gear with one stat
static int gear(const char *name, int stat) {
    int in = create_item("steelbar");

    strcpy(it[in].name, name);
    it[in].flags = IF_USED | IF_TAKE | IF_WNHEAD;
    it[in].driver = it[in].ID = 0;
    memset(it[in].mod_value, 0, sizeof(it[in].mod_value));
    it[in].mod_index[0] = stat;
    it[in].mod_value[0] = 10;
    return in;
}

static void empty(int cn) {
    int n, in;

    for (n = 30; n < INVENTORYSIZE; n++) {
        if (!(in = ch[cn].item[n])) continue;
        remove_item_char(in);
        destroy_item(in);
    }
    if ((in = ch[cn].citem)) {
        ch[cn].citem = 0;
        it[in].carried = 0;
        destroy_item(in);
    }
}

static void puts_in(int cn, int slot, int in) {
    ch[cn].item[slot] = in;
    it[in].carried = cn;
}

static void stand_at(struct dungeon *d, int cn, int what) {
    int n = mark_nr(d, what);

    teleport_char_driver_extended(cn, edge_x(d->slot) + d->l.mark[n].x, edge_y(d->slot) + d->l.mark[n].y, 2);
}

static void weld(int cn) { // at the shrine he has touched
    empty(cn);
    puts_in(cn, GEARSMITH_KEEP, gear("Cap", V_ATTACK));
    puts_in(cn, GEARSMITH_DONOR, gear("Hood", V_PARRY));
    puts_in(cn, 40, essence_create(100));
    gearsmith_command(cn, "parry");
    gearsmith_command(cn, "confirm");
    CHECK(!ch[cn].item[GEARSMITH_DONOR], "no weld");
}

static void party_of(const int *cn, int cnt) {
    for (group_cnt = 0; group_cnt < cnt; group_cnt++) group[group_cnt] = ch[cn[group_cnt]].ID;
}

// A weld, out at once, another dungeon, and back: the shrine must remember.
static void weld_twice(void) {
    int p[2], n, k;
    struct dungeon *d, *other;

    where = "one weld";
    p[0] = player_new("Weld", 50);
    p[1] = player_new("Held", 50);
    shrines(p[0])->continuity = 50;
    party_of(p, 2);
    wanted = DUNM_WELD;
    d = open_it(p[0], 50);
    wanted = -1;
    say_to(p[1], "enter");
    tick(1);
    n = mark_nr(d, DUNM_WELD);
    slay(d, p[0], 1000);
    slay_boss(d, p[0]);
    dungeon_item(d->item[n], p[0]);
    stand_at(d, p[0], DUNM_WELD);
    weld(p[0]);
    teleport_char_driver_extended(p[0], 250, 250, 6);
    group_cnt = 0;
    tick(1);
    other = open_it(p[0], 10);
    CHECK(other && in_it(p[0], other), "another dungeon");
    slay_boss(other, p[0]);
    teleport_char_driver_extended(p[0], 250, 250, 6);
    tick(1);
    other->number = 0; // so that "enter" means the first
    clear_slot(other->slot);
    say_to(p[0], "enter");
    tick(1);
    CHECK(in_it(p[0], d), "back in the first");
    gearsmith_command(p[0], ""); // whatever he was offered is over
    dungeon_item(d->item[n], p[0]);
    stand_at(d, p[0], DUNM_WELD);
    empty(p[0]);
    puts_in(p[0], GEARSMITH_KEEP, gear("Cap", V_ATTACK));
    puts_in(p[0], GEARSMITH_DONOR, gear("Hood", V_PARRY));
    puts_in(p[0], 40, essence_create(100));
    gearsmith_command(p[0], "parry");
    gearsmith_command(p[0], "confirm");
    CHECK(ch[p[0]].item[GEARSMITH_DONOR], "a second weld at the same shrine");
    dungeon_item(d->item[n], p[1]);
    stand_at(d, p[1], DUNM_WELD);
    weld(p[1]); // and the other has his
    CHECK(gearsmith_shrine_used(d->item[n], ch[p[1]].ID), "the other one's weld");
    close_dungeon(d, "test");
    tick(1);
    for (k = 0; k < 2; k++) gone(p[k]);
}

// Who did little or nothing: the next level, but neither pay nor the end of it.
static void small_part(void) {
    int p[3], n, exp, mine;
    struct dungeon *d;
    struct member *m;
    struct military_ppd *mil;

    where = "a small part";
    p[0] = player_new("Fast", 50);
    p[1] = player_new("Late", 50);
    p[2] = player_new("Dead", 50);
    for (n = 0; n < 3; n++) shrines(p[n])->continuity = 50;
    party_of(p, 3);
    d = open_it(p[0], 50);
    say_to(p[2], "enter");
    tick(1);
    slay(d, p[0], dun_need(d->l.units) / 3);
    teleport_char_driver_extended(p[2], 250, 250, 6); // he died early
    tick(1);
    slay(d, p[0], to_go(d));
    slay_boss(d, p[0]);
    CHECK(d->m[0].is_first && dun_is_paid(paid(p[0]), 50) && d->m[0].first_paid == 100 && carries(p[0], NULL), "who was always there: a first time");

    exp = ch[p[1]].exp;
    mil = set_data(p[1], DRD_MILITARY_PPD, sizeof(struct military_ppd));
    n = mil->military_pts;
    say_to(p[1], "enter");
    say_to(p[2], "enter");
    tick(TICKS * 2);
    CHECK(in_it(p[1], d) && shrines(p[1])->continuity == 51, "the next level, for who came late");
    CHECK(ch[p[1]].exp == exp && mil->military_pts == n && !carries(p[1], NULL), "he is paid for nothing: %d exp, %d things", ch[p[1]].exp - exp, carries(p[1], NULL));
    CHECK(!dun_is_paid(paid(p[1]), 50), "his first time is used up");
    m = member_of(d, ch[p[2]].ID);
    CHECK(m->credited && !m->is_first && !dun_is_paid(paid(p[2]), 50) && shrines(p[2])->continuity == 51, "a third, %d percent: no first time yet", percent_of(d, m));

    // one slays enough of what is left, the other comes for the end of it
    exp = ch[p[2]].exp;
    teleport_char_driver_extended(p[1], 250, 250, 6);
    tick(1);
    slay(d, p[0], dun_need(d->l.units) / 4);
    say_to(p[1], "enter");
    tick(1);
    slay(d, p[0], dun_need(d->l.units) / 4);
    mine = percent_of(d, m);
    CHECK(mine >= DUN_FIRST_SHARE && m->is_first && dun_is_paid(paid(p[2]), 50) && m->first_paid == mine, "now it counts, at %d percent", mine);
    CHECK(ch[p[2]].exp - exp >= (long long)dun_first_exp(50, 50, 0) * mine / 100 && carries(p[2], NULL), "and is paid: %d", ch[p[2]].exp - exp);
    m = member_of(d, ch[p[1]].ID);
    CHECK(percent_of(d, m) < DUN_FIRST_SHARE && !m->is_first && !dun_is_paid(paid(p[1]), 50), "%d percent are not enough", percent_of(d, m));
    close_dungeon(d, "test");
    group_cnt = 0;
    tick(1);

    // it can still be had
    d = open_it(p[1], 50);
    slay(d, p[1], 1000);
    slay_boss(d, p[1]);
    CHECK(d->m[0].is_first && d->m[0].first_paid == 100, "the next time it is his first");
    close_dungeon(d, "test");
    tick(1);
    for (n = 0; n < 3; n++) gone(p[n]);
}

// Somebody in a group earns as much more than somebody alone as a party does in the pentagrams.
static void fair_groups(void) {
    static const int level[] = {20, 50, 75, 99, 118};
    int p[PARTY_MAX], size, n, k, was[PARTY_MAX], got, points = 0, alone = 0, fair;
    struct military_ppd *army;
    struct dungeon *d;

    where = "pay in groups";
    for (k = 0; k < ARRAYSIZE(level); k++) {
        for (size = 1; size <= PARTY_MAX; size++) {
            for (n = 0; n < size; n++) {
                p[n] = player_new("Share", level[k]);
                shrines(p[n])->continuity = level[k];
                dun_set_paid(paid(p[n]), level[k]); // not the first time
                army = set_data(p[n], DRD_MILITARY_PPD, sizeof(struct military_ppd));
                army->military_pts = points = (level[k] - 5) * (level[k] - 5) / 25 * (level[k] - 5) / 5; // the rank that goes with the level
                check_first_kill(p[n], dun_class(level[k]));
                was[n] = ch[p[n]].exp;
            }
            party_of(p, size);
            d = open_it(p[0], level[k]);
            for (mates = 0; mates < size - 1; mates++) {
                say_to(mate[mates] = p[mates + 1], "enter");
                was[mates + 1] = ch[p[mates + 1]].exp;
            }
            tick(1);
            who_falls = 1;
            slay(d, p[0], DUN_ELITES_FULL * DUN_ELITE_WEIGHT);
            who_falls = 2;
            slay(d, p[0], total(d) * DUN_USUAL / 100 - d->slain);
            who_falls = 0;
            slay_boss(d, p[0]);
            for (n = 0; n < size; n++) {
                got = ch[p[n]].exp - was[n];
                if (size == 1) {
                    alone = got;
                    CHECK(got >= dun_run_exp(level[k], level[k], points, 1) * 95 / 100, "alone at %d: %d of %d", level[k], got, dun_run_exp(level[k], level[k], points, 1));
                }
                if (d->m[n].elites < DUN_ELITES_FULL) continue; // he stood behind a wall, where kill exp is not shared either
                fair = (long long)alone * dun_run_exp(level[k], level[k], points, size) / dun_run_exp(level[k], level[k], points, 1); // as much more as his party has in the pentagrams
                CHECK(got >= fair * 90 / 100 && got <= fair * 110 / 100, "level %d, member %d of %d: %d, not %d, alone %d", level[k], n + 1, size, got, fair, alone);
                if (n == size - 1) printf("pay: level %d, group of %d: %d percent of one alone\n", level[k], size, got * 100 / alone);
            }
            mates = 0;
            close_dungeon(d, "test");
            tick(1);
            for (n = 0; n < size; n++) gone(p[n]);
        }
    }
    group_cnt = 0;
}

// The gate behind the last boss comes, whoever stands on its place.
static void gate(void) {
    int a, n, x, y, x0, y0, m;
    struct dungeon *d;

    where = "gate";
    a = player_new("Gate", 99);
    for (n = 0; n < 3; n++) {
        shrines(a)->continuity = 99;
        d = open_it(a, 99);
        m = mark_nr(d, DUNM_GATE);
        open_door(d);
        x0 = d->l.mark[m].x;
        y0 = d->l.mark[m].y;
        teleport_char_driver_extended(a, edge_x(d->slot) + d->l.mark[1].x + 1, edge_y(d->slot) + d->l.mark[1].y, 3);
        look_around(d, d->m); // the boss comes
        teleport_char_driver_extended(a, edge_x(d->slot) + d->l.start_x, edge_y(d->slot) + d->l.start_y, 3);
        if (n == 1) CHECK(teleport_char_driver(a, edge_x(d->slot) + x0, edge_y(d->slot) + y0), "can't stand there");
        if (n == 2) // no room at all
            for (y = max(0, y0 - GATE_BESIDE); y <= min(DUN_SIZE - 1, y0 + GATE_BESIDE); y++)
                for (x = max(0, x0 - GATE_BESIDE); x <= min(DUN_SIZE - 1, x0 + GATE_BESIDE); x++) map[edge_x(d->slot) + x + (edge_y(d->slot) + y) * MAXMAP].flags |= MF_TMOVEBLOCK;
        CHECK(lives(d->boss, d->boss_serial), "no boss");
        kill_char(d->boss, a);
        if (n == 2) {
            CHECK(!d->item[m], "where?");
            tick(TICKS * 2);
            for (y = max(0, y0 - GATE_BESIDE); y <= min(DUN_SIZE - 1, y0 + GATE_BESIDE); y++)
                for (x = max(0, x0 - GATE_BESIDE); x <= min(DUN_SIZE - 1, x0 + GATE_BESIDE); x++)
                    if (!map[edge_x(d->slot) + x + (edge_y(d->slot) + y) * MAXMAP].ch) map[edge_x(d->slot) + x + (edge_y(d->slot) + y) * MAXMAP].flags &= ~MF_TMOVEBLOCK;
            tick(TICKS * 2);
        }
        CHECK(d->item[m], "no gate (%d)", n);
        x = d->l.mark[m].x;
        y = d->l.mark[m].y;
        CHECK(n == 1 ? x != x0 || y != y0 : n == 2 || (x == x0 && y == y0), "at %d,%d and its place is %d,%d", x, y, x0, y0);
        CHECK(d->item[m] && it[d->item[m]].x == edge_x(d->slot) + x && it[d->item[m]].y == edge_y(d->slot) + y, "the map shows it elsewhere");
        dungeon_item(d->item[m], a);
        CHECK(ch[a].x < 60 && ch[a].y > 244, "it leads nowhere");
        close_dungeon(d, "test");
        teleport_char_driver_extended(a, 249, 249, 6);
        tick(1);
    }
    gone(a);
}

// He dies in the moment of the collapse: it waits, and he gets up again.
static void dying(void) {
    int a, n, number, fell = 0;
    struct dungeon *d;

    where = "dying";
    a = player_new("Dyer", 30);
    shrines(a)->continuity = 30;
    d = open_it(a, 30);
    number = d->number;
    slay(d, a, 1000);
    slay_boss(d, a);
    d->m[0].passed = ~0u; // all taken
    risen = 0;
    for (n = 0; n < DUN_DONE_TIME * TICKS * 2 && d->number == number; n++) {
        if (!fell && d->closes && ticker >= d->closes - 3) { // it lasts half a second, over the next look at the clock
            fell = ticker;
            ch[a].saves = 0;
            kill_char(a, 0);
        }
        tick(1);
        if (fell && !risen) CHECK(d->number == number, "it collapsed on somebody who is dying");
    }
    CHECK(fell && d->number != number, "it never closed");
    tick(TICKS * 5);
    CHECK(risen == 1, "dead and stuck");
}

static int body_of(struct dungeon *d, int cn) { // of a monster he has slain
    int n, in;

    for (n = 0; n < DUN_SIZE * DUN_SIZE; n++) {
        in = map[edge_x(d->slot) + n % DUN_SIZE + (edge_y(d->slot) + n / DUN_SIZE) * MAXMAP].it;
        if (in && it[in].content && con[it[in].content].killer == charID(cn)) return in;
    }
    return 0;
}

// What is worth something and was left behind is kept for its owner.
static void left_behind(void) {
    int p[2], n, in, ID[2], all, thing = 0;
    struct dungeon *d;
    char name[40];

    where = "left behind";
    p[0] = player_new("Full", 50);
    p[1] = player_new("Near", 50);
    for (n = 0; n < 2; n++) {
        shrines(p[n])->continuity = 50;
        ID[n] = ch[p[n]].ID;
    }
    party_of(p, 2);
    wanted = DUNM_MILITARY; // it waits for somebody to use it
    d = open_it(p[0], 50);
    wanted = -1;
    say_to(p[1], "enter");
    tick(1);
    slay(d, p[0], 1000);
    for (n = 30; n < INVENTORYSIZE; n++)
        if (!ch[p[0]].item[n]) puts_in(p[0], n, create_item("steelbar"));
    if (!ch[p[0]].citem) {
        ch[p[0]].citem = create_item("steelbar");
        it[ch[p[0]].citem].carried = p[0];
    }
    slay_boss(d, p[0]);
    for (n = 0; n < LAID; n++)
        if (d->laid[n].in && d->laid[n].ID == ID[0]) thing = d->laid[n].in;
    CHECK(thing && it[thing].x, "the boss's item lies at his feet");
    snprintf(name, sizeof(name), "%s", it[thing].name);
    d->m[0].passed = d->m[1].passed = 0;
    tick(TICKS * 60 * 7);
    CHECK(it[thing].flags && it[thing].x, "and decays there");

    // put down by the other one, before the eyes of the area's clock
    for (n = 0; n < 2; n++) {
        in = n ? create_item("healing_potion3") : gear("Crown", V_PARRY);
        if (ch[p[1]].citem) destroy_item(ch[p[1]].citem);
        ch[p[1]].citem = in;
        it[in].carried = p[1];
        teleport_char_driver_extended(p[1], edge_x(d->slot) + d->l.start_x, edge_y(d->slot) + d->l.start_y, 4);
        ch[p[1]].action = 0;
        for (all = DX_RIGHT; all <= 8 && !do_drop(p[1], all); all++);
        tick(TICKS * 2);
        CHECK(it[in].x, "nothing dropped (%d)", n);
    }

    // in the body of a monster: one thing for each, and money
    n = dungeon_mob_create(d->l.type, DUNK_PLAIN, 50, 1, ch[p[0]].x + 1, ch[p[0]].y);
    CHECK(n, "no monster");
    kill_char(n, p[0]);
    for (n = 0; n < TICKS * 3 && !(in = body_of(d, p[0])); n++) tick(1);
    CHECK(in, "no body");
    add_item_container(it[in].content, gear("Ring of Full", V_ATTACK), -1);
    add_item_container(it[in].content, create_money_item(500), -1);

    add_item_container(add_item_share(in, charID(p[1])), gear("Ring of Near", V_ATTACK), -1);

    kept_cnt = 0;
    close_dungeon(d, "test");
    CHECK(kept_for(ID[0], name) == 1, "the boss's item (%s)", name);
    CHECK(kept_for(ID[0], "Ring of Full") == 1 && kept_for(ID[1], "Ring of Near") == 1 && kept_cnt - kept_for(ID[0], NULL) == kept_for(ID[1], NULL), "what lay in the body");
    CHECK(kept_for(ID[1], "Crown") == 1, "what she put down");
    for (n = all = 0; n < kept_cnt; n++) {
        printf("kept for %d: %s\n", kept[n].ID, kept[n].name);
        all += strstr(kept[n].name, "Potion") != NULL || strstr(kept[n].name, "oins") != NULL;
    }
    CHECK(!all && kept_cnt < 10, "%d potions, %d things in all", all, kept_cnt);
    group_cnt = 0;
    tick(1);

    // no room on the ground either: straight to the grave keeper
    d = open_it(p[0], 50);
    for (n = 0; n < DUN_SIZE * DUN_SIZE; n++) map[edge_x(d->slot) + n % DUN_SIZE + (edge_y(d->slot) + n / DUN_SIZE) * MAXMAP].flags |= MF_TMOVEBLOCK;
    kept_cnt = 0;
    give_thing(d, p[0], gear("Late Crown", V_PARRY));
    CHECK(kept_for(ID[0], "Late Crown") == 1, "no place for it, and lost");
    close_dungeon(d, "test");
    tick(1);
    for (n = 0; n < 2; n++) gone(p[n]);
}

// A new Seyan'Du starts from the beginning, here too.
static void new_seyan(void) {
    int a = player_new("Seyan", 60);
    struct dungeon *d;

    where = "new Seyan'Du";
    shrines(a)->continuity = 60;
    dun_set_paid(paid(a), 10);
    CHECK(dun_is_paid(paid(a), 59), "levels done before");
    turn_seyan(a);
    CHECK(shrines(a)->continuity == 0 && !dun_is_paid(paid(a), 10) && !dun_is_paid(paid(a), 59), "what he was paid as a warrior still counts");
    d = open_it(a, 10);
    CHECK(d != NULL, "level 10 is open to him");
    if (d) {
        slay(d, a, 1000);
        slay_boss(d, a);
        CHECK(d->m[0].is_first, "no first time for him");
        close_dungeon(d, "test");
    }
    tick(1);
    gone(a);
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
    CHECK(s->continuity == 100, "and on: %d", s->continuity);
    close_dungeon(d, "test");

    // one of 3.5's shrines, put into a dungeon by hand
    teleport_char_driver_extended(a, 249, 249, 6);
    wanted = DUNM_OLD;
    d = open_it(a, 20);
    n = mark_nr(d, DUNM_OLD);
    d->old = dun_old; // Security
    it[d->item[n]].drdata[0] = d->old->nr;
    it[d->item[n]].drdata[1] = d->old->depth;
    ch[a].saves = saves = 1;
    touch(d, a, DUNM_OLD);
    CHECK(ch[a].saves == saves, "it sleeps");
    d->m[0].slain = 1000;
    slay_boss(d, a);
    touch(d, a, DUNM_OLD);
    CHECK(ch[a].saves == saves + 1 && (d->m[0].taken >> n & 1) && (s->used[54 / 32] >> (54 & 31) & 1), "a save, %d", ch[a].saves);

    // welding: used up by /weld, and there again in the next dungeon
    close_dungeon(d, "test");
    wanted = DUNM_WELD;
    d = open_it(a, 20);
    d->m[0].slain = 1000;
    slay_boss(d, a);
    n = mark_nr(d, DUNM_WELD);
    stand_at(d, a, DUNM_WELD);
    touch(d, a, DUNM_WELD);
    tick(TICKS * 2);
    CHECK(!(d->m[0].taken >> n & 1), "looking is free");
    weld(a);
    CHECK(gearsmith_shrine_used(d->item[n], ch[a].ID), "not written down at once");
    tick(TICKS * 2);
    CHECK(d->m[0].taken >> n & 1, "used up");
    close_dungeon(d, "test");
    d = open_it(a, 10);
    wanted = -1;
    n = mark_nr(d, DUNM_WELD);
    d->m[0].slain = 1000;
    slay_boss(d, a);
    stand_at(d, a, DUNM_WELD);
    touch(d, a, DUNM_WELD);
    weld(a);
    CHECK(gearsmith_shrine_used(d->item[n], ch[a].ID), "the next one works again");
    close_dungeon(d, "test");
    tick(1);
    gone(a);
}

// The robber chief: two guards from the beginning, marked knives and bolts, sand at half his life and one run.
static void chief_fight(struct dungeon *d, int a, struct dungeon_mob_data *dat) {
    struct dungeon_mob_data *guard;
    int n, k, x, y, shots = 0, slowed = 0, far = 0, speed, full = ch[d->boss].value[0][V_HP] * POWERSCALE;

    for (n = getfirst_char(); n; n = k) { // the walk through the dungeon has brought everybody here
        k = getnext_char(n);
        if (ch[n].driver == CDR_DUNGEONMOB && n != dat->guard[0] && n != dat->guard[1]) remove_destroy_char(n);
    }
    memset(d->dead, 0xff, sizeof(d->dead));
    for (k = 0; k < 2; k++) {
        CHECK(dat->guard[k] && ch[dat->guard[k]].flags && ch[dat->guard[k]].serial == dat->guard_serial[k], "guard %d is missing", k);
        guard = get_data(dat->guard[k], DRD_DUNGEONMOB, sizeof(*guard));
        CHECK(guard->pack == DUNGEON_NOT_COUNTED && guard->kind == (k ? DUNK_ARCHER : DUNK_SHIELD) && !ch[dat->guard[k]].class, "guard %d pays or counts", k);
        for (n = 0; n < TICKS * 20 && k; n++) { // he shoots
            ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE;
            tick(1);
            shots += guard->marked == ticker;
        }
    }
    CHECK(shots >= 2 && shots <= 5, "%d bolts in 20 seconds", shots);
    CHECK(!dat->sand, "sand too early");
    speed = ch[a].value[0][V_SPEED]; // nothing of the others is left on him
    for (n = 0; n < TICKS * 10 && !dat->sand; n++) {
        ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE;
        ch[d->boss].hp = full * 45 / 100; // nobody hits him, so he regenerates
        tick(1);
    }
    CHECK(dat->sand, "no sand at half his life");
    x = ch[d->boss].x;
    y = ch[d->boss].y;
    for (n = 0; n < 9 && !slowed; n++) { // beside him when it flies
        remove_char(a);
        slowed = set_char(a, x + n % 3 - 1, y + n / 3 - 1, 0);
    }
    for (n = slowed = 0; n < TICKS * 8; n++) {
        ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE;
        ch[d->boss].hp = max(ch[d->boss].hp, full / 3);
        tick(1);
        slowed |= ch[a].value[0][V_SPEED] < speed;
        far = max(far, max(abs(ch[d->boss].x - x), abs(ch[d->boss].y - y)));
    }
    CHECK(slowed, "the sand does nothing");
    CHECK(far >= 3, "he runs %d tiles", far);
    CHECK(!dat->run_until, "he still runs");
    for (n = k = 0; n < TICKS * 10; n++) ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE, tick(1), k |= dat->run_until;
    CHECK(!k, "he runs twice");
    CHECK(ch[a].value[0][V_SPEED] == speed, "slow for ever");
    teleport_char_driver_extended(a, edge_x(d->slot) + d->l.start_x, edge_y(d->slot) + d->l.start_y, 3); // he runs, and slays the guard on the way
    remove_destroy_char(dat->guard[0]);
    for (n = 0; n < TICKS * 60 && dat->sand; n++) ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE, tick(1);
    CHECK(!dat->sand && ch[dat->guard[0]].flags && ch[dat->guard[0]].serial == dat->guard_serial[0], "not as new for the second fight");
}

// Nobody is held by blows: he walks off whoever strikes him, monster or player, and so do monsters. Only bodies are in the way.
static int walks(int cn, int dir) { // times of 200
    int n, yes = 0;

    for (n = 0; n < 200; n++) {
        if (!do_walk(cn, dir)) continue;
        yes++;
        ch[cn].action = ch[cn].duration = ch[cn].step = 0;
        map[ch[cn].tox + ch[cn].toy * MAXMAP].flags &= ~MF_TMOVEBLOCK;
        ch[cn].tox = ch[cn].toy = 0;
    }
    return yes;
}

static void held(void) {
    static const int side[4][3] = {{1, 0, DX_LEFT}, {0, 1, DX_UP}, {0, -1, DX_DOWN}, {-1, 0, DX_RIGHT}};
    struct dungeon *d;
    int a, b, n, x, y, by[4], at = 0;

    where = "held";
    a = player_new("Karl", 50);
    b = player_new("Lutz", 50);
    shrines(a)->continuity = 50;
    d = open_it(a, 50);
    for (y = edge_y(d->slot) + 3; y < edge_y(d->slot) + DUN_SIZE - 3 && !at; y++) // a place with room around it
        for (x = edge_x(d->slot) + 3; x < edge_x(d->slot) + DUN_SIZE - 3 && !at; x++) {
            for (n = 0; n < 25; n++) {
                int m = x + n % 5 - 2 + (y + n / 5 - 2) * MAXMAP;
                if ((map[m].flags & (MF_MOVEBLOCK | MF_TMOVEBLOCK)) || map[m].ch || map[m].it || !map[m].gsprite) break;
            }
            if (n == 25) at = x + y * MAXMAP;
        }
    CHECK(at, "no room in the whole dungeon");
    remove_char(a);
    drop_char(a, at % MAXMAP, at / MAXMAP, 0);
    CHECK(ch[a].x + ch[a].y * MAXMAP == at, "Karl isn't there");
    for (n = 0; n < 4; n++) by[n] = dungeon_mob_create(d->l.type, DUNK_PLAIN, 50, 1, ch[a].x + side[n][0], ch[a].y + side[n][1]);
    CHECK(by[0] && by[1] && by[2] && by[3], "no room for four");
    ch[a].value[0][V_STEALTH] = 0;
    for (n = 0; n < 4; n++) {
        ch[by[n]].value[0][V_PERCEPT] = 200;
        CHECK(do_attack(by[n], side[n][2], a), "no blow from %d, error %d", n, error);
    }
    CHECK(!walks(a, DX_LEFT) && error == ERR_BLOCKED, "walks through a body, error %d", error);
    remove_destroy_char(by[3]);
    CHECK((n = walks(a, DX_LEFT)) == 200, "held by three, walks %d of 200", n);
    CHECK(do_attack(a, DX_RIGHT, by[0]), "doesn't strike back, error %d", error);
    ch[a].action = ch[a].duration = ch[a].step = 0;
    ch[by[0]].action = ch[by[0]].duration = ch[by[0]].step = 0;
    ch[a].action = AC_ATTACK1;
    ch[a].act1 = by[0];
    CHECK((n = walks(by[0], DX_RIGHT)) == 200, "a monster is held, walks %d of 200", n);
    ch[a].action = ch[a].duration = ch[a].step = 0;
    remove_destroy_char(by[1]);
    remove_char(b);
    drop_char(b, ch[a].x, ch[a].y + 1, 0);
    CHECK(ch[b].x == ch[a].x && ch[b].y == ch[a].y + 1, "Lutz isn't beside him");
    ch[b].action = AC_ATTACK1;
    ch[b].act1 = a;
    ch[b].duration = 12;
    CHECK((n = walks(a, DX_LEFT)) == 200, "a player holds him, walks %d of 200", n);
    ch[b].action = ch[b].duration = 0;
    remove_destroy_char(by[0]);
    remove_destroy_char(by[2]);
    close_dungeon(d, "test");
    tick(1);
    gone(a);
    gone(b);
}

static int strikes(int cn, int n) { // does whoever stands on that side of him strike him now?
    static const int side[4] = {1, -1, MAXMAP, -MAXMAP};
    int co = map[ch[cn].x + ch[cn].y * MAXMAP + side[n]].ch;

    return co && ch[co].act1 == cn && (ch[co].action == AC_ATTACK1 || ch[co].action == AC_ATTACK2 || ch[co].action == AC_ATTACK3);
}

static int free_sides(int cn) {
    int x = ch[cn].x, y = ch[cn].y;

    return FREE(x + 1, y) + FREE(x - 1, y) + FREE(x, y + 1) + FREE(x, y - 1);
}

// With somebody on each side of his target the boss strikes and marks nothing, until one side is free.
static void ringed(void) {
    static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    struct dungeon_mob_data *dat;
    struct dungeon *d;
    int a, n, k, x, y, by[4], room = 0, blows = 0;

    where = "ringed";
    a = player_new("Otto", 50);
    shrines(a)->continuity = 50;
    d = open_it(a, 50);
    open_door(d);
    teleport_char_driver_extended(a, edge_x(d->slot) + d->l.mark[1].x + 1, edge_y(d->slot) + d->l.mark[1].y, 3);
    look_around(d, d->m);
    tick(1);
    dat = get_data(d->boss, DRD_DUNGEONMOB, sizeof(*dat));
    for (n = getfirst_char(); n; n = k) {
        k = getnext_char(n);
        if (ch[n].driver == CDR_DUNGEONMOB) remove_destroy_char(n);
    }
    memset(d->dead, 0xff, sizeof(d->dead));
    remove_char(a);
    remove_char(d->boss);
    ch[d->boss].action = ch[d->boss].step = ch[d->boss].duration = 0;
    for (k = 0; !d->l.room[k].boss; k++);
    for (n = 0; n < 2000; n++) { // in the open
        x = edge_x(d->slot) + d->l.room[k].x1 + RANDOM(d->l.room[k].x2 - d->l.room[k].x1 + 1);
        y = edge_y(d->slot) + d->l.room[k].y1 + RANDOM(d->l.room[k].y2 - d->l.room[k].y1 + 1);
        for (room = 0; room < 9 && FREE(x + room % 3 - 1, y + room / 3 - 1) && dun_room_at(&d->l, x + room % 3 - 1 - edge_x(d->slot), y + room / 3 - 1 - edge_y(d->slot)) == k; room++);
        if (room == 9) break;
    }
    CHECK(room == 9 && set_char(a, x, y, 0) && set_char(d->boss, x + 1, y, 0), "no room in his hall");
    for (n = 1; n < 4; n++) {
        CHECK((by[n] = dungeon_mob_create(d->l.type, DUNK_PLAIN, 50, 1, x + dx[n], y + dy[n])), "no room beside him");
        fight_driver_add_enemy(by[n], a, 1, 1);
    }
    fight_driver_add_enemy(d->boss, a, 1, 1);
    dat->fought = dat->rest = ticker;
    dat->marked = dat->over = 0;
    dat->next = ticker;
    dat->called = 9;
    dat->sand = 0;
    for (n = 0; n < TICKS * 20; n++) {
        ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE;
        ch[d->boss].hp = ch[d->boss].value[0][V_HP] * POWERSCALE * 4 / 10; // and he would like to throw sand
        ch[d->boss].regen_ticker = ticker; // somebody hits him, or he rests
        tick(1);
        blows += !ch[d->boss].step && ch[d->boss].action >= AC_ATTACK1 && ch[d->boss].action <= AC_ATTACK3;
    }
    CHECK(!free_sides(a), "the ring is open");
    CHECK(!dat->marked && !dat->sand, "marks the ground though nobody can leave it");
    CHECK(blows >= 10, "strikes %d times in 20 seconds", blows);
    remove_destroy_char(by[3]);
    for (n = 0; n < TICKS * 2 && !dat->marked && !dat->sand; n++) {
        ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE;
        tick(1);
    }
    CHECK(dat->marked || dat->sand, "marks nothing with a way out");
    close_dungeon(d, "test");
    tick(1);
    gone(a);
}

// A fighter struck by the boss and two more all the while gets out of the marked attacks. One strikes only straight, not
// diagonally, so a fourth closes his last way: then the boss waits with his marks.
static void surrounded(void) {
    enum { ROUNDS = 40 };
    static const int beside[8] = {1, 2, 5, 8, 7, 6, 3, 0};
    int a, n, k, c, x, y, round, by[3], away, closed, waits, struck, hit, with, run, all[2] = {0}, tries[2] = {0}, shut = 0, held_back = 0;
    struct dungeon *d;
    struct dungeon_mob_data *dat;

    where = "surrounded";
    a = player_new("Moritz", 50);
    shrines(a)->continuity = 50;
    d = open_it(a, 50);
    open_door(d);
    teleport_char_driver_extended(a, edge_x(d->slot) + d->l.mark[1].x + 1, edge_y(d->slot) + d->l.mark[1].y, 3);
    look_around(d, d->m);
    tick(1);
    dat = get_data(d->boss, DRD_DUNGEONMOB, sizeof(*dat));
    x = ch[d->boss].x;
    y = ch[d->boss].y;
    for (n = getfirst_char(); n; n = k) { // the others stay away
        k = getnext_char(n);
        if (ch[n].driver == CDR_DUNGEONMOB && n != dat->guard[0] && n != dat->guard[1]) remove_destroy_char(n);
    }
    memset(d->dead, 0xff, sizeof(d->dead));
    for (run = 0; run < LORD_ELEMENTS * 2; run++) {
        element = run % LORD_ELEMENTS;
        with = run < LORD_ELEMENTS; // and then the same with the boss alone
        for (k = 0; k < 2 && !with; k++)
            if (dat->guard[k]) {
                remove_destroy_char(dat->guard[k]);
                dat->guard[k] = 0;
            }
        for (round = away = closed = waits = struck = 0; round < ROUNDS; round++) {
            remove_char(a);
            remove_char(d->boss);
            for (k = 0; k < 2; k++)
                if (dat->guard[k]) remove_char(dat->guard[k]);
            ch[d->boss].action = ch[d->boss].step = ch[d->boss].duration = 0;
            ch[a].action = ch[a].step = ch[a].duration = 0;
            set_char(d->boss, x, y, 0);
            for (k = 0; k < 50; k++) {
                n = beside[RANDOM(8)];
                if (set_char(a, x + n % 3 - 1, y + n / 3 - 1, 0)) break;
            }
            CHECK(ch[a].x && ch[d->boss].x, "no room for them");
            for (k = 0; k < 2; k++) {
                if (!dat->guard[k]) continue;
                ch[dat->guard[k]].action = ch[dat->guard[k]].step = ch[dat->guard[k]].duration = 0;
                drop_char_extended(dat->guard[k], x - 4, y, 4);
            }
            for (n = k = 0; n < 40 && k < (!with ? 0 : dat->guard[0] ? 1
                                                                     : 2);
                 n++) {
                c = beside[RANDOM(8)];
                if (!(by[k] = dungeon_mob_create(d->l.type, DUNK_PLAIN, 50, 1, ch[a].x + c % 3 - 1, ch[a].y + c / 3 - 1))) continue;
                fight_driver_add_enemy(by[k++], a, 1, 1);
            }
            fight_driver_add_enemy(d->boss, a, 1, 1);
            for (; k < 3; k++) by[k] = 0;
            fighter = a;
            foe = d->boss;
            dat->marked = hit = c = 0;
            dat->next = ticker + TICKS * 2; // by then they strike him
            dat->over = 0;
            dat->fought = dat->rest = ticker;
            for (n = 0; n < TICKS * 10 && (!dat->marked || ticker <= dat->over + 2); n++) {
                ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE;
                ch[d->boss].hp = ch[d->boss].value[0][V_HP] * POWERSCALE;
                for (k = 0; k < 3; k++)
                    if (by[k]) ch[by[k]].hp = ch[by[k]].value[0][V_HP] * POWERSCALE;
                if (!element && dat->marked && ticker == dat->marked + LORD_WINDUP - 1) hit = marked(ch[a].x, ch[a].y); // rain, it falls on the ground
                k = dat->marked;
                tick(1);
                if (!k && dat->marked) { // they stand around him, and maybe in every way
                    for (k = c = 0; k < 4; k++) c += strikes(a, k);
                    struck += c > 1;
                    c = !way_out(a);
                }
            }
            CHECK(dat->marked || with, "marks nothing");
            if (!dat->marked) waits++; // ten seconds without a free side
            else if (c == 1) closed++;
            else away += dat->hit != dat->marked && !hit;
            fighter = 0;
            for (k = 0; k < 3; k++)
                if (by[k]) remove_destroy_char(by[k]);
        }
        printf("struck by %s: away from %d of %d attacks of kind %d, all ways blocked in %d more, none came in %d, %d times by several\n", with ? "three" : "the boss", away, ROUNDS - closed - waits, element, closed, waits, struck);
        CHECK(element != LORD_KNIVES || away * 100 >= (ROUNDS - closed - waits) * (with ? 75 : 90), "no way from the knives in %d cases", ROUNDS - closed - waits - away);
        all[with] += away;
        tries[with] += ROUNDS - closed - waits;
        shut += closed;
        held_back += waits;
    }
    printf("random dungeons: a fighter gets away from %d of %d marked attacks with others around him, from %d of %d without; %d more came with every way blocked, and %d not at all\n", all[1], tries[1], all[0], tries[0], shut, held_back);
    CHECK(all[1] * 100 >= tries[1] * 65 && all[0] * 100 >= tries[0] * 75, "marked attacks can't be avoided");
    CHECK(shut * 100 <= tries[1] * 3, "marks the ground around somebody who can't leave it, %d times", shut);
    element = -1;
    close_dungeon(d, "test");
    tick(1);
    gone(a);
}

// He runs from a fighter beside him whom he and his guard strike, and is caught again.
static void chief_runs(void) {
    struct dungeon_mob_data *dat;
    struct dungeon *d;
    int a, n, k, x, y, round, far, caught, in, den, sum = 0, late = 0;

    for (den = 0; !dun_type[den].sand; den++);
    if (only >= 0 && only != den) return;
    where = "chief runs";
    a = player_new("Nora", 50);
    shrines(a)->continuity = 50;
    k = only;
    only = den;
    d = open_it(a, 50);
    only = k;
    open_door(d);
    teleport_char_driver_extended(a, edge_x(d->slot) + d->l.mark[1].x + 1, edge_y(d->slot) + d->l.mark[1].y, 3);
    look_around(d, d->m);
    tick(1);
    dat = get_data(d->boss, DRD_DUNGEONMOB, sizeof(*dat));
    for (n = getfirst_char(); n; n = k) {
        k = getnext_char(n);
        if (ch[n].driver == CDR_DUNGEONMOB && n != dat->guard[0] && n != dat->guard[1]) remove_destroy_char(n);
    }
    memset(d->dead, 0xff, sizeof(d->dead));
    fighter = a;
    foe = d->boss;
    CHECK(kill_score(dat->guard[0], a) > 0 && kill_score(dat->guard[1], a) > 0, "the first guards pay nothing");
    for (round = 0; round < 12; round++) {
        if (round == 6) { // the one with the shield holds him up, so then without
            remove_destroy_char(dat->guard[0]);
            remove_destroy_char(dat->guard[1]);
        }
        remove_char(a); // from the middle again: in a corner he and his guard may leave no way out
        remove_char(d->boss);
        ch[a].action = ch[a].step = ch[a].duration = ch[d->boss].action = ch[d->boss].step = ch[d->boss].duration = 0;
        CHECK(drop_char_extended(d->boss, edge_x(d->slot) + d->l.mark[1].x, edge_y(d->slot) + d->l.mark[1].y, 3) && drop_char_extended(a, ch[d->boss].x, ch[d->boss].y, 3), "no room for them");
        dat->sand = 0;
        dat->next = ticker + TICKS * 60;
        for (n = 0; n < TICKS * 20 && !dat->run_until; n++) {
            ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE;
            ch[d->boss].hp = ch[d->boss].value[0][V_HP] * POWERSCALE * (n < TICKS * 4 ? 9 : 4) / 10;
            tick(1);
        }
        CHECK(dat->run_until, "he doesn't run");
        x = ch[d->boss].x;
        y = ch[d->boss].y;
        for (n = far = caught = 0; n < TICKS * 20 && (dat->run_until || !caught); n++) {
            ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE;
            tick(1);
            far = max(far, max(abs(ch[d->boss].x - x), abs(ch[d->boss].y - y)));
            if (!caught && far > 2 && tile_char_dist(a, d->boss) < 2) caught = n;
        }
        CHECK(caught || round < 6, "nobody catches him");
        sum += far;
        if (round >= 6) late = max(late, caught);
        printf("he runs %d tiles and is caught after %d ticks\n", far, caught);
    }
    printf("random dungeons: the Chief runs %d.%d tiles from a fighter and, without his guards, is caught after %d ticks at most\n", sum / round, sum * 10 / round % 10, late);
    CHECK(sum >= round * 3, "he hardly runs");
    fighter = 0;

    for (round = 0; round < 2; round++) { // who is frozen for longer stays so
        for (n = 12; n < 30; n++)
            if (ch[a].item[n]) destroy_item(ch[a].item[n]), ch[a].item[n] = 0;
        ch[a].item[29] = in = create_item("freeze_spell");
        it[in].driver = IDR_FREEZE;
        it[in].mod_value[0] = -30;
        it[in].carried = a;
        *(int *)(it[in].drdata) = far = ticker + TICKS * (round ? 2 : 30);
        dat->sand = 0;
        for (n = 0; n < TICKS * 20 && !dat->run_until; n++) {
            ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE;
            ch[d->boss].hp = ch[d->boss].value[0][V_HP] * POWERSCALE * 4 / 10;
            if (max(abs(ch[a].x - ch[d->boss].x), abs(ch[a].y - ch[d->boss].y)) > 1) {
                remove_char(a);
                for (k = 0; k < 9 && !set_char(a, ch[d->boss].x + k % 3 - 1, ch[d->boss].y + k / 3 - 1, 0); k++);
            }
            if (!round) CHECK(ch[a].item[29] == in && *(int *)(it[in].drdata) == far && it[in].mod_value[0] == -30, "the sand cuts a Freeze short");
            tick(1);
        }
        k = it[in].mod_value[0];
        CHECK(ch[a].item[29] == in && k == (round ? -80 : -30) && (*(int *)(it[in].drdata) == far) == !round, "Freeze %d after the sand", k);
        tick(TICKS * 5);
    }

    // his guards come back after a while, not at once, and pay only the first time
    teleport_char_driver_extended(a, edge_x(d->slot) + d->l.start_x, edge_y(d->slot) + d->l.start_y, 3);
    tick(TICKS * 20);
    CHECK(ch[dat->guard[0]].flags && ch[dat->guard[0]].serial == dat->guard_serial[0], "no guards for the next fight");
    dat->fought = 0; // he has never fought
    k = dat->guard[0];
    kill_char(k, a);
    n = dat->guard_serial[0];
    tick(TICKS * 8);
    CHECK(dat->guard_serial[0] == n, "a new guard at once");
    used_chars += maxchars;
    tick(TICKS * 15);
    CHECK(dat->guard_serial[0] == n, "a guard takes the last places");
    used_chars -= maxchars;
    tick(TICKS * 2);
    k = dat->guard[0];
    CHECK(k && dat->guard_serial[0] != n && ch[k].serial == dat->guard_serial[0], "he gets no new guard");
    CHECK(kill_score(k, a) == 0, "the second guard pays %d", kill_score(k, a));
    close_dungeon(d, "test");
    tick(1);
    gone(a);
}

// A dungeon is made in several ticks. Who is gone by then finds it when he comes back.
static void leaves_early(void) {
    char buf[] = "Ivo says: \"create 30\"";
    struct dungeon *d;
    int a, n;

    where = "leaves early";
    a = player_new("Ivo", 50);
    shrines(a)->continuity = 50;
    dungeon_talk(master, a, 0, buf);
    d = mine(a);
    CHECK(d && d->making.on, "not being made");
    dungeon_talk(master, a, 0, buf);
    strcpy(buf, "Ivo says: \"enter\"");
    dungeon_talk(master, a, 0, buf);
    CHECK(slot_at(ch[a].x, ch[a].y) < 0, "he is in before it is there");
    ch[a].serial++; // somebody else in his place
    for (n = 0; n < TICKS * 3 && d->making.on; n++) tick(1); // at most two seconds, whatever the Apprentice does
    CHECK(d->number && !d->making.on && d->l.rooms, "not made");
    CHECK(slot_at(ch[a].x, ch[a].y) < 0, "the wrong one goes in");
    tick(1);
    CHECK(!d->untold, "nobody tells him");
    ch[a].serial--;
    say_to(a, "enter");
    CHECK(slot_at(ch[a].x, ch[a].y) == d->slot, "he can't enter it later");
    close_dungeon(d, "test");
    tick(1);
    gone(a);
}

// Twelve at once: each gets his own, the last after a few seconds at most.
static void rush(void) {
    char name[20], buf[60];
    int p[12], n, k, left = 12;

    where = "rush";
    for (n = 0; n < 12; n++) {
        snprintf(name, sizeof(name), "Rush%c", 'a' + n);
        p[n] = player_new(name, 50);
        shrines(p[n])->continuity = 50;
        snprintf(buf, sizeof(buf), "%s says: \"create 50\"", name);
        dungeon_talk(master, p[n], 0, buf);
    }
    for (k = 0; k < TICKS * 10 && left; k++) {
        tick(1);
        for (n = left = 0; n < 12; n++) left += !mine(p[n]) || mine(p[n])->making.on;
    }
    CHECK(!left, "%d of 12 still wait after %d ticks", left, k);
    printf("twelve at once: the last one waits %d ticks\n", k);
    for (n = 0; n < 12; n++) {
        CHECK(in_it(p[n], mine(p[n])), "%d is not in his own", n);
        if (mine(p[n])) close_dungeon(mine(p[n]), "test");
    }
    tick(1);
    for (n = 0; n < 12; n++) gone(p[n]);
}

// With hardly a character left no monsters are made, and none of them counts as slain for it.
static void full_house(void) {
    struct dungeon *d;
    int a, k, n, left, was, awake = 0;

    where = "full";
    a = player_new("Jutta", 50);
    shrines(a)->continuity = 50;
    d = open_it(a, 50);
    for (n = 0; n < d->l.packs; n++) awake += d->cn[n][0] != 0; // those at the entrance
    was = used_chars;
    used_chars = maxchars;
    for (n = 0; n < d->l.packs - 1 && d->near[n]; n++); // where they still sleep
    teleport_char_driver_extended(a, edge_x(d->slot) + d->l.pack[n].m[0].x, edge_y(d->slot) + d->l.pack[n].m[0].y, 5);
    tick((DUN_LOST_TIME + 5) * TICKS);
    for (n = left = k = 0; n < d->l.packs; n++) left += d->cn[n][0] != 0, k += d->near[n] && !d->cn[n][0];
    CHECK(left <= awake && k && !d->slain, "%d groups made, %d near him are not, %d slain", left, k, d->slain);
    awake = left;
    used_chars -= maxchars - was;
    tick(TICKS * 3);
    for (n = left = 0; n < d->l.packs; n++) left += d->cn[n][0] != 0;
    CHECK(left > awake, "nobody comes when there is room again");
    close_dungeon(d, "test");
    tick(1);
    gone(a);
}

// The boss fights, marks the ground and calls help.
static void boss_fight(void) {
    int a, n, k, next, hurt_at, low, helpers = 0;
    const struct dun_type *t;
    struct dungeon *d;
    struct dungeon_mob_data *dat;

    where = "boss";
    a = player_new("Hans", 50);
    shrines(a)->continuity = 50;
    d = open_it(a, 50);
    t = dun_type + d->l.type;
    open_door(d);
    teleport_char_driver_extended(a, edge_x(d->slot) + d->l.mark[1].x + 2, edge_y(d->slot) + d->l.mark[1].y, 3);
    look_around(d, d->m);
    dat = get_data(d->boss, DRD_DUNGEONMOB, sizeof(*dat));
    for (n = getfirst_char(); n; n = k) { // the walk may have brought others: with them on all his sides the boss marks nothing
        k = getnext_char(n);
        if (ch[n].driver == CDR_DUNGEONMOB && n != dat->guard[0] && n != dat->guard[1]) remove_destroy_char(n);
    }
    memset(d->dead, 0xff, sizeof(d->dead));
    hurt_at = ch[a].hp;
    for (n = 0; n < 40 && !dat->marked; n++) tick(TICKS);
    CHECK(dat->marked, "marks no ground");
    tick(TICKS * 6);
    CHECK(ch[a].hp < hurt_at, "does not hurt");
    if (t->sand) {
        chief_fight(d, a, dat);
        goto done;
    }
    low = ch[d->boss].value[0][V_HP] * POWERSCALE;
    hurt(d->boss, low / (t->calls + 1) + POWERSCALE, a, 1, 0, 0);
    for (n = 0; n < TICKS * 8 && !dat->called; n++) tick(1);
    CHECK(dat->called == 1, "%d calls, not one", dat->called);
    for (n = getfirst_char(); n; n = getnext_char(n)) helpers += ch[n].driver == CDR_DUNGEONMOB && ch[n].class == 0;
    CHECK(!helpers, "%d helpers without a warning", helpers);
    tick(TICKS * 10);
    for (n = getfirst_char(); n; n = getnext_char(n)) helpers += ch[n].driver == CDR_DUNGEONMOB && ch[n].class == 0;
    CHECK(helpers >= 2, "%d helpers", helpers);
    for (k = 2; k <= t->calls; k++) { // and every time his life falls by another even part
        for (n = getfirst_char(); n; n = next) {
            next = getnext_char(n);
            if (ch[n].driver == CDR_DUNGEONMOB && ch[n].class == 0) remove_destroy_char(n);
        }
        ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE;
        ch[d->boss].hp = low / (t->calls + 1) * (t->calls + 1 - k) - low / 20; // he regenerates while he marks the ground
        for (n = 0; n < TICKS * 20 && dat->called < k; n++) {
            ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE;
            tick(1);
        }
        CHECK(dat->called == k, "%d calls, not %d", dat->called, k);
        for (n = 0; n < TICKS * 2; n++) ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE, tick(1);
        for (n = getfirst_char(), helpers = 0; n; n = getnext_char(n)) helpers += ch[n].driver == CDR_DUNGEONMOB && ch[n].class == 0;
        CHECK(helpers == t->helpers, "%d helpers at call %d", helpers, k);
    }
    teleport_char_driver_extended(a, edge_x(d->slot) + d->l.start_x, edge_y(d->slot) + d->l.start_y, 3); // he runs, and the boss is full of life by himself
    ch[d->boss].hp = low;
    for (n = 0; n < TICKS * 60 && dat->called; n++) {
        ch[a].hp = ch[a].value[0][V_HP] * POWERSCALE;
        ch[d->boss].hp = low;
        tick(1);
    }
    CHECK(!dat->called, "he calls nobody the second time");
done:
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

// All places taken, with a player fighting in each.
static void crowd(void) {
    static int p[DUN_SLOTS + 1];
    int n, chars = used_chars, items = used_items, most = 0, left;
    double t, idle, busy;
    char name[20];

    where = "crowd";
    t = ms();
    tick(TICKS * 10);
    idle = (ms() - t) / (TICKS * 10);
    for (n = 0; n <= DUN_SLOTS; n++) {
        snprintf(name, sizeof(name), "Crowd%c%c", 'a' + n / 26, 'a' + n % 26);
        p[n] = player_new(name, 50);
        shrines(p[n])->continuity = 50;
        say_to(p[n], "create 50");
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
    printf("%d dungeons at once: %.2f ms a tick with a fight in each (%.3f ms with none), %d characters, %d items more, opening takes at most %d ticks, one of them %.1f ms with everything else, %.1f MB for the state\n", DUN_SLOTS, busy, idle, most, used_items - items, make_ticks, make_most, sizeof(dungeon) / 1e6);
    CHECK(most <= maxchars - CHARS_LEFT + PARTY_MAX, "%d characters of %d", most, maxchars);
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
    signal(SIGFPE, crashed);
    setvbuf(stdout, NULL, _IOLBF, 0);

    maxchars = 2048; // server.c
    maxitem = 2048 * 12 + 10240;
    maxeffect = 2048;
    areaID = 14;
    areaM = 1;
    new_dungeons = 1;
    srand(getenv("SEED") ? atoi(getenv("SEED")) : 1); // SEED=7: another run of the dice
    if (getenv("TYPE")) only = atoi(getenv("TYPE"));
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
    sealed();
    rewards();
    together();
    elites();
    elites_shared();
    comes_back();
    rare();
    leaves_early();
    full_house();
    rush();
    boss_fight();
    held();
    ringed();
    surrounded();
    chief_runs();
    hunted();
    weld_twice();
    small_part();
    fair_groups();
    gate();
    dying();
    left_behind();
    new_seyan();
    crowd();

    printf("random dungeons in the game: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
