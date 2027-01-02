/*
 * Three players who trade, in the real server (src/trade.c): everything the
 * Makefile links, on an empty map. Each has a small client that only knows
 * what the messages say, as a real one does. First every way a trade can end,
 * one by one, then a long time of random clicks, broken messages, items that
 * are moved, used, changed or lost, steps, fights, deaths and lost connections.
 *
 * After every step all items and all gold are counted, each client must know
 * what the server knows, and whoever gets something must get exactly what his
 * second screen showed when he confirmed. Built by tests/unit/tradeplay_test.sh.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#include "command.h"
#include "container.h"
#include "craft.h"
#include "craftrule.h"
#include "create.h"
#include "date.h"
#include "do.h"
#include "drdata.h"
#include "drvlib.h"
#include "effect.h"
#include "essence.h"
#include "ext.h"
#include "ignore.h"
#include "libload.h"
#include "log.h"
#include "los.h"
#include "map.h"
#include "mem.h"
#include "nolimit.h"
#include "notify.h"
#include "path.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "regen.h"
#include "sector.h"
#include "timer.h"
#include "tool.h"
#include "trade.h"
#include "traderule.h"

extern int maxchars, maxitem, maxeffect;
int init_container(void);
int init_prof(void);
int init_store(void);

#define PLAYERS 3
#define THINGS 60 // items in the game, all with a tag

static int failures, checks;
static const char *where = "";
static int round_nr;

static void check(int ok, const char *what) {
    checks++;
    if (ok) return;
    if (failures++ < 20) printf("FAIL %s (%d): %s\n", where, round_nr, what);
}

// ----- the clients -----

struct side {
    int ok, mark;
    unsigned int gold;
    int there[TRADE_PLACES], slot[TRADE_PLACES], marks[TRADE_PLACES], lines[TRADE_PLACES];
    char desc[TRADE_PLACES][80];
    char note[TRADE_PLACES][80]; // its line of kind 3 about strength
};

static struct client {
    int cn;
    unsigned int trade, rev;
    int stage, flags, lock, ended;
    struct side side[2];
    struct side sure[2]; // what he saw when he confirmed
    unsigned int inviter;
    int notices;
    char text[300]; // the last line of chat
} me[PLAYERS];

static int exchanges, done;

static unsigned int num(const unsigned char **p, int size) {
    unsigned int val = 0;
    int n;

    for (n = 0; n < size; n++) val |= (unsigned int)*(*p)++ << 8 * n;
    return val;
}

static void str(const unsigned char **p, char *to, int size) {
    int len = num(p, 1), n;

    for (n = 0; n < len; n++) {
        if (n < size - 1) to[n] = (*p)[n];
    }
    to[min(n, size - 1)] = 0;
    *p += len;
}

int __wrap_ext_send(int nr, int sub, const void *data, int len) {
    const unsigned char *p = data, *end = p + len;
    struct client *c = me + nr - 1;
    char buf[256];
    int kind, s, n, m;

    if (sub != EXT_SV_TRADE) return 1;
    check(player[nr] != NULL, "a message for somebody who is connected");
    kind = num(&p, 1);
    switch (kind) {
    case 1:
        c->inviter = num(&p, 4);
        p += 5;
        str(&p, buf, sizeof(buf));
        break;
    case 2:
        num(&p, 4);
        num(&p, 1);
        c->inviter = 0;
        break;
    case 3:
        n = num(&p, 4);
        if (n != c->trade) {
            memset(c->side, 0, sizeof(c->side));
            memset(c->sure, 0, sizeof(c->sure));
            c->trade = n;
            c->ended = 0;
        }
        c->rev = num(&p, 4);
        c->stage = num(&p, 1);
        c->flags = num(&p, 1);
        c->lock = num(&p, 2);
        p += 8;
        str(&p, buf, sizeof(buf));
        for (s = 0; s < 2; s++) {
            c->side[s].ok = num(&p, 1);
            c->side[s].gold = num(&p, 4);
            c->side[s].mark = num(&p, 2);
        }
        break;
    case 4:
        check(num(&p, 4) == c->trade, "a place belongs to the trade he knows");
        s = num(&p, 1);
        n = num(&p, 1);
        c->side[s].marks[n] = num(&p, 2);
        c->side[s].there[n] = num(&p, 1);
        c->side[s].desc[n][0] = 0;
        if (!c->side[s].there[n]) break;
        c->side[s].slot[n] = num(&p, 1);
        num(&p, 4);
        str(&p, buf, sizeof(buf));
        str(&p, c->side[s].desc[n], sizeof(c->side[s].desc[n]));
        c->side[s].lines[n] = m = num(&p, 1);
        while (m--) {
            kind = num(&p, 1);
            str(&p, buf, sizeof(buf));
            if (kind == 3 && strcmp(buf, "Can't be enhanced")) snprintf(c->side[s].note[n], sizeof(c->side[s].note[n]), "%.79s", buf);
        }
        break;
    case 5:
        check(num(&p, 4) == c->trade, "the end is that of his trade");
        c->ended = num(&p, 1);
        c->trade = 0;
        str(&p, buf, sizeof(buf));
        if (c->ended == 1) done++;
        break;
    case 6:
        num(&p, 4);
        c->notices++;
        str(&p, buf, sizeof(buf));
        break;
    case 7:
        num(&p, 4);
        break;
    default:
        check(0, "a kind nobody knows");
    }
    check(p == end, "a message has the length its fields need");
    return 1;
}

int __wrap_log_char(int cn, int type, int dat1, char *format, ...) {
    va_list args;
    int n;

    for (n = 0; n < PLAYERS; n++) {
        if (me[n].cn != cn) continue;
        va_start(args, format);
        vsnprintf(me[n].text, sizeof(me[n].text), format, args);
        va_end(args);
    }
    return 1;
}

static int trade_lines;
void __wrap_tel(const char *event, const char *format, ...) { trade_lines += !strcmp(event, "trade"); }

void __real_exchange(int cn, int co);
void __wrap_exchange(int cn, int co) {
    exchanges++;
    __real_exchange(cn, co);
}

static void sends(int who, const char *format, ...) { // b, h or i for each number
    unsigned char buf[64];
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
    trade_receive(who + 1, buf, len);
}

static void offers(int who, int slot, int on) { sends(who, "bibb", 3, me[who].trade, slot, on); }
static void pays(int who, unsigned int gold) { sends(who, "bii", 4, me[who].trade, gold); }
static void accepts(int who) { sends(who, "bii", 5, me[who].trade, me[who].rev); }
static void confirms(int who) {
    memcpy(me[who].sure, me[who].side, sizeof(me[who].sure));
    sends(who, "bii", 7, me[who].trade, me[who].rev);
}

// ----- the world -----

static int backpack_tags(int cn, int *tag) { // adds up what he has
    int n, in;

    for (n = -1; n < INVENTORYSIZE; n++) {
        in = n < 0 ? ch[cn].citem : ch[cn].item[n];
        if (!in) continue;
        check(it[in].carried == cn && (it[in].flags & IF_USED), "an item belongs to who has it");
        if (!strncmp(it[in].description, "tag ", 4)) tag[atoi(it[in].description + 4)]++;
    }
    return 0;
}

static int lost[THINGS]; // destroyed on purpose
static unsigned int all_gold;

static void count(void) {
    int tag[THINGS], n;
    unsigned int gold = 0;

    memset(tag, 0, sizeof(tag));
    for (n = 0; n < PLAYERS; n++) {
        backpack_tags(me[n].cn, tag);
        gold += ch[me[n].cn].gold;
    }
    for (n = 0; n < THINGS; n++) check(tag[n] == !lost[n], tag[n] > 1 ? "an item is doubled" : "an item is lost");
    check(gold == all_gold, "gold is made or lost");
}

static int tag_of(int in) { return atoi(it[in].description + 4); }

// What a client shows must be what lies in the backpacks
static void same_as_server(void) {
    int n, p, cn, co, in, k;

    for (n = 0; n < PLAYERS; n++) {
        cn = me[n].cn;
        if (!player[n + 1]) continue;
        check(!me[n].trade == !trade_open(cn), "the client knows whether he trades");
        if (!me[n].trade) continue;
        for (k = 0; k < PLAYERS; k++)
            if (k != n && me[k].trade == me[n].trade) break;
        check(k < PLAYERS, "somebody else has the same trade");
        if (k == PLAYERS) continue;
        co = me[k].cn;
        check(me[n].stage == me[k].stage && me[n].rev == me[k].rev, "both see the same screen");
        check(me[n].side[0].gold == me[k].side[1].gold && me[n].side[0].ok == me[k].side[1].ok, "and the same gold");
        check(me[n].side[0].gold <= ch[cn].gold, "nobody offers gold he hasn't got");
        for (p = 0; p < TRADE_PLACES; p++) {
            check(!strcmp(me[n].side[0].desc[p], me[k].side[1].desc[p]), "and the same items");
            if (!me[n].side[0].there[p]) continue;
            in = ch[cn].item[me[n].side[0].slot[p]];
            check(in && !strcmp(it[in].description, me[n].side[0].desc[p]) && trade_locked(cn, in) && !trade_locked(co, in), "which lie in the backpack, locked");
        }
    }
}

// Called before something that may end a trade with an exchange, and after
static int had[PLAYERS][THINGS];
static unsigned int had_gold[PLAYERS];
static void before(void) {
    int n;

    memset(had, 0, sizeof(had));
    for (n = 0; n < PLAYERS; n++) {
        backpack_tags(me[n].cn, had[n]);
        had_gold[n] = ch[me[n].cn].gold;
    }
    done = exchanges = trade_lines = 0;
}
static void after(void) {
    int n, p, t, s, has[THINGS];

    check(done == 0 || done == 2, "an exchange is done for both");
    check(exchanges == done / 2 && trade_lines == done / 2, "both are saved together, with one line of telemetry");
    for (n = 0; n < PLAYERS; n++) {
        memset(has, 0, sizeof(has));
        backpack_tags(me[n].cn, has);
        if (done && me[n].ended == 1) { // exactly what he saw when he confirmed
            for (s = 0; s < 2; s++)
                for (p = 0; p < TRADE_PLACES; p++)
                    if (me[n].sure[s].there[p]) had[n][atoi(me[n].sure[s].desc[p] + 4)] += s ? 1 : -1;
            had_gold[n] += me[n].sure[1].gold - me[n].sure[0].gold;
            me[n].ended = 0;
        }
        for (t = 0; t < THINGS; t++) check(has[t] == had[n][t], "what he has now is what he agreed to");
        check(ch[me[n].cn].gold == had_gold[n], "and the gold");
    }
}

static void ticks(int cnt) {
    int n;

    while (cnt--) {
        ticker++;
        trade_tick();
        for (n = 0; n < PLAYERS; n++) trade_send(n + 1);
    }
}

static void connects(int who) {
    int nr = who + 1, cn = me[who].cn;

    player[nr] = xcalloc(sizeof(struct player), IM_BASE);
    player[nr]->cn = cn;
    player[nr]->state = ST_NORMAL;
    player[nr]->client_version = 4;
    ch[cn].player = nr;
    me[who].trade = me[who].inviter = me[who].ended = 0;
    sends(who, "bb", 0, 1);
}
static void disconnects(int who) {
    int nr = who + 1;

    xfree(player[nr]);
    player[nr] = NULL;
    ch[me[who].cn].player = 0;
    me[who].trade = me[who].inviter = 0;
}

static void moves(int who, int x, int y) {
    remove_char(me[who].cn);
    if (!drop_char(me[who].cn, x, y, 0)) printf("FAIL no room at %d,%d\n", x, y), exit(1);
}

static void stand(void) { // everybody side by side, out of combat
    int n;

    for (n = 0; n < PLAYERS; n++) remove_char(me[n].cn);
    for (n = 0; n < PLAYERS; n++) {
        drop_char(me[n].cn, 30 + n, 30, 0);
        ch[me[n].cn].flags &= ~CF_DEAD;
    }
}

static void world(void) {
    static const char *names[] = {"Anna", "Bert", "Carl"};
    int n, cn, in, t;

    for (n = 0; n < PLAYERS; n++) {
        cn = me[n].cn = create_char("new_warrior_m", 0);
        ch[cn].flags |= CF_USED | CF_ALIVE | CF_PLAYER;
        ch[cn].ID = ch[cn].sID = 5000 + n;
        strcpy(ch[cn].name, names[n]);
        ch[cn].level = 20;
        ch[cn].gold = 100000;
        all_gold += 100000;
        for (t = 30; t < INVENTORYSIZE; t++) ch[cn].item[t] = 0;
        update_char(cn);
        ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
        ch[cn].duration = 1000;
        drop_char(cn, 30 + n, 30, 0);
        connects(n);
    }
    for (t = 0; t < THINGS; t++) {
        in = create_item(t % 3 ? "plain_gold_ring" : "torch");
        snprintf(it[in].description, sizeof(it[in].description), "tag %d", t);
        it[in].mod_index[0] = V_WIS;
        it[in].mod_value[0] = 1 + t % 20;
        cn = me[t % PLAYERS].cn;
        ch[cn].item[30 + t / PLAYERS] = in;
        it[in].carried = cn;
    }
    ticks(TICKS * 20);
}

static void begin(const char *what) {
    int n;

    where = what;
    for (n = 0; n < PLAYERS; n++) {
        if (!player[n + 1]) connects(n);
        if (me[n].trade) sends(n, "bi", 8, me[n].trade);
        sends(n, "b", 10);
    }
    stand();
    ticks(TICKS * 40);
    for (n = 0; n < PLAYERS; n++) me[n].ended = 0;
}

static void opens(int a, int b) { // a asks b
    sends(a, "bh", 1, me[b].cn);
    check(me[b].inviter == ch[me[a].cn].ID, "the invitation arrives");
    sends(b, "bib", 2, ch[me[a].cn].ID, 1);
    ticks(1);
    check(me[a].trade && me[a].trade == me[b].trade, "both have the window");
}

static void both_accept(int a, int b) {
    ticks(TICKS * 3);
    accepts(a);
    accepts(b);
    ticks(1);
}

// ----- one by one -----

static void a_trade(void) {
    begin("a trade");
    before();
    opens(0, 1);
    offers(0, 30, 1);
    offers(0, 31, 1);
    pays(1, 12345);
    ticks(1);
    check(me[1].side[1].there[0] && me[1].side[1].there[1] && me[0].side[1].gold == 12345, "each sees what the other offers");
    check(me[1].side[1].lines[0] > 0 && me[1].side[1].marks[0] > 0, "with its bonuses, marked");
    accepts(0);
    ticks(1);
    check(!me[1].side[1].ok, "not before 3 seconds are over");
    both_accept(0, 1);
    check(me[0].stage == TRADE_SURE, "the second screen");
    confirms(0);
    confirms(1);
    ticks(1);
    check(trade_open(me[0].cn), "not before 3 seconds are over there either");
    ticks(TICKS * 3);
    confirms(0);
    ticks(5);
    check(me[1].side[1].ok && trade_open(me[0].cn), "one isn't enough");
    confirms(1);
    check(done == 2, "done");
    after();
    ticks(1);
    check(!trade_open(me[0].cn) && !trade_open(me[1].cn), "and closed");
    count();
}

// The window says what the item's own text says: with the new stones nobody
// ever sees a number of strength on an item
static void condition(void) {
    int old = nolimit_on, in;
    char text[40];

    begin("condition");
    in = ch[me[0].cn].item[36];
    check(in, "he has something there");
    it[in].quality = 1100;
    it[in].complexity = 1000;
    nolimit_on = 0;
    opens(0, 1);
    offers(0, 36, 1);
    ticks(1);
    check(!strcmp(me[1].side[1].note[0], "Magic strength 1100 of 1000") && !strength_text(text, sizeof(text), it + in), "with the limits of 3.5 the strength");
    offers(0, 36, 0);
    nolimit_on = 1;
    offers(0, 36, 1);
    ticks(1);
    check(strength_text(text, sizeof(text), it + in) && !strncmp(text, "Condition: ", 11), "without them its condition");
    check(!strcmp(me[1].side[1].note[0], text) && !strcmp(me[0].side[0].note[0], text), "which both see");
    offers(0, 36, 0);
    nolimit_on = old;
    it[in].quality = it[in].complexity = 0;
}

static void at_the_last_moment(void) {
    unsigned int rev;
    int in;

    begin("at the last moment");
    opens(0, 1);
    offers(0, 32, 1);
    pays(1, 100);
    ticks(1);
    both_accept(0, 1);
    rev = me[1].rev;
    offers(0, 32, 0);
    offers(0, 33, 1);
    pays(0, 50);
    ticks(TICKS * 4);
    check(me[0].stage == TRADE_SURE && me[1].rev == rev && me[1].side[1].there[0], "nothing changes on the second screen");

    confirms(1);
    sends(0, "bi", 6, me[0].trade); // back
    offers(0, 32, 0);
    check(trade_open(me[0].cn), "no exchange");
    confirms(0);
    ticks(1);
    check(me[1].stage == TRADE_OFFER && !me[1].side[0].ok && !me[1].side[1].there[0], "he is back on the first screen and sees it is gone");
    check((me[1].flags & (TRADE_F_TOOK_BACK | TRADE_F_CHANGED | TRADE_F_GETS_NOTHING)) == (TRADE_F_TOOK_BACK | TRADE_F_CHANGED | TRADE_F_GETS_NOTHING), "with every warning");
    sends(1, "bii", 5, me[1].trade, rev);
    sends(1, "bii", 7, me[1].trade, rev);
    ticks(1);
    check(!me[1].side[0].ok, "a click on what was shown before counts for nothing");
    ticks(TICKS * 3);
    sends(1, "bii", 5, me[1].trade, rev);
    ticks(1);
    check(!me[1].side[0].ok, "not later either");

    offers(0, 32, 1);
    ticks(1);
    ticks(TICKS * 3);
    accepts(1);
    offers(0, 33, 1); // crosses his click
    accepts(1);
    ticks(1);
    check(!me[1].side[0].ok && me[1].side[1].there[1], "accepted, and then there was more: asked again");

    both_accept(0, 1);
    in = ch[me[0].cn].item[32];
    it[in].mod_value[0] = 1; // whatever did it
    ticks(1);
    check(me[1].stage == TRADE_OFFER && (me[1].flags & TRADE_F_CHANGED) && me[1].notices, "a changed item leads back");
    both_accept(0, 1);
    ticks(TICKS * 3);
    confirms(0);
    ch[me[0].cn].item[32] = 0; // gone in the tick of the last click
    ch[me[0].cn].item[69] = in;
    confirms(1);
    ticks(1);
    check(me[1].stage == TRADE_OFFER && trade_open(me[1].cn), "an item that is somewhere else isn't traded");
    sends(1, "bi", 8, me[1].trade);
    count();
}

static void locked(void) {
    int cn = me[0].cn, slot, n, in;

    begin("locked");
    for (slot = 30; slot < INVENTORYSIZE - 1 && !(ch[cn].item[slot] && !(it[ch[cn].item[slot]].flags & IF_USE)); slot++);
    in = ch[cn].item[slot];
    opens(0, 1);
    offers(0, slot, 1);
    check(!swap(cn, slot) && ch[cn].item[slot] == in && !ch[cn].citem, "not onto the cursor");
    check(!equip_item(cn, in, slot) && ch[cn].item[slot] == in, "not put on");
    check(!use_item(cn, in), "not used");
    command(cn, "/sort");
    check(ch[cn].item[slot] == in, "not sorted");
    check(trade_refuses(cn, in) && !trade_refuses(me[1].cn, in), "for its owner only");
    for (n = 30; n < INVENTORYSIZE && ch[cn].item[n]; n++);
    check(n < INVENTORYSIZE && swap(cn, n) == 1, "the rest of the backpack is free");
    offers(0, slot, 0);
    check(swap(cn, slot) == 1 && ch[cn].citem == in, "taken back, it can be moved");
    swap(cn, slot);
    sends(0, "bi", 8, me[0].trade);
    check(!trade_locked(cn, in), "nothing is locked without a trade");
    count();
}

// what is on offer is no material and pays for nothing
static void no_material(void) {
    int cn = me[0].cn, slot[2], n, k;

    begin("no material");
    crafts_on = 1;
    for (n = 30, k = 0; n < INVENTORYSIZE && k < 2; n++)
        if (!ch[cn].item[n]) slot[k++] = n;
    check(k == 2, "room for two things");
    ch[cn].item[slot[0]] = create_item("silver1000");
    ch[cn].item[slot[1]] = essence_create(5);
    for (k = 0; k < 2; k++) it[ch[cn].item[slot[k]]].carried = cn;
    check(craft_has(cn, MAT_SILVER) == 1000 && essence_count(cn) == 5, "he has silver and essences");
    opens(0, 1);
    offers(0, slot[0], 1);
    offers(0, slot[1], 1);
    check(!craft_has(cn, MAT_SILVER) && !essence_count(cn) && !essence_pay(cn, 1), "not while they are on offer");
    offers(0, slot[0], 0);
    offers(0, slot[1], 0);
    check(craft_has(cn, MAT_SILVER) == 1000 && essence_count(cn) == 5, "and again when he took them back");
    sends(0, "bi", 8, me[0].trade);
    for (k = 0; k < 2; k++) {
        n = ch[cn].item[slot[k]];
        ch[cn].item[slot[k]] = 0;
        destroy_item(n);
    }
    crafts_on = 0;
    count();
}

static void refused(void) {
    int cn = me[0].cn, in = ch[cn].item[30], n, slot;
    static const unsigned long long flag[] = {IF_QUEST, IF_LABITEM, IF_NODROP, IF_BONDTAKE, IF_BONDWEAR, IF_BONDACCOUNT};

    begin("what can't be offered");
    for (slot = 30; !(in = ch[cn].item[slot]); slot++);
    opens(0, 1);
    for (n = 0; n < (int)ARRAYSIZE(flag); n++) {
        it[in].flags |= flag[n];
        me[0].notices = 0;
        offers(0, slot, 1);
        ticks(1);
        check(!me[1].side[1].there[0] && me[0].notices == 1, "refused, and he reads why");
        it[in].flags &= ~flag[n];
    }
    it[in].armory = 3;
    offers(0, slot, 1);
    it[in].armory = 0;
    for (n = 0; n < 256; n++)
        if (n < 30 || n >= INVENTORYSIZE || !ch[cn].item[n]) offers(0, n, 1);
    offers(0, slot, 2);
    pays(0, (unsigned int)-1);
    pays(0, ch[cn].gold + 1);
    pays(0, 0x80000000u);
    ticks(1);
    check(!me[1].side[1].there[0] && !me[1].side[1].gold, "not what isn't there, nor gold he hasn't got");
    offers(0, slot, 1);
    it[in].flags |= IF_BONDACCOUNT;
    ticks(1);
    check(!me[1].side[1].there[0], "bound while on offer: off the table");
    it[in].flags &= ~IF_BONDACCOUNT;
    count();
}

static void no_room(void) {
    int cn = me[1].cn, n, cnt = 0, extra[INVENTORYSIZE];

    begin("no room");
    for (n = 30; n < INVENTORYSIZE; n++) {
        if (ch[cn].item[n]) continue;
        extra[cnt] = ch[cn].item[n] = create_item("torch");
        it[extra[cnt++]].carried = cn;
    }
    opens(0, 1);
    for (n = 30; !ch[me[0].cn].item[n]; n++);
    offers(0, n, 1);
    ticks(1);
    ticks(TICKS * 3);
    me[1].notices = 0;
    accepts(1);
    ticks(1);
    check(!me[1].side[0].ok && me[1].notices, "a full backpack can't accept");
    for (n = 30; !ch[cn].item[n] || tag_of(ch[cn].item[n]) >= THINGS || strncmp(it[ch[cn].item[n]].description, "tag", 3); n++);
    offers(1, n, 1);
    ticks(1);
    before();
    both_accept(0, 1);
    ticks(TICKS * 3);
    confirms(1);
    confirms(0);
    check(done == 2, "one for one works");
    after();
    for (n = 30; n < INVENTORYSIZE; n++) {
        int k;

        for (k = 0; k < cnt; k++)
            if (ch[cn].item[n] == extra[k]) {
                ch[cn].item[n] = 0;
                destroy_item(extra[k]);
                break;
            }
    }

    begin("too much gold");
    ch[cn].gold += TRADE_MAXGOLD - 100000;
    all_gold += TRADE_MAXGOLD - 100000;
    opens(0, 1);
    pays(0, 50000);
    pays(1, 1);
    ticks(1);
    both_accept(0, 1);
    check(me[0].stage == TRADE_OFFER, "more than a purse holds isn't accepted");
    n = ch[cn].gold - 100000;
    ch[cn].gold -= n;
    all_gold -= n;
    count();
}

static void endings(void) {
    int n, cn = me[0].cn;
    static const char *what[] = {"closed", "walked away", "a fight", "death", "connection lost", "left the area", "a wall between", "lag control", "somebody else on the connection"};
    static const int why[] = {2, 4, 5, 6, 7, 7, 4, 7, 7}, why_other[] = {3, 4, 5, 6, 7, 7, 4, 7, 7};

    for (n = 0; n < (int)ARRAYSIZE(what); n++) {
        int slot, flags;

        begin(what[n]);
        opens(0, 1);
        for (slot = 30; !ch[cn].item[slot]; slot++);
        offers(0, slot, 1);
        pays(1, 77);
        ticks(1);
        both_accept(0, 1);
        ticks(TICKS * 3);
        confirms(1); // one word away
        ticks(1);
        before();
        switch (n) {
        case 0: sends(0, "bi", 8, me[0].trade); break;
        case 1: moves(0, 27, 30); break;
        case 2: regen_fight(cn, 0); break;
        case 3: ch[cn].flags |= CF_DEAD; break;
        case 4: disconnects(0); break;
        case 5: remove_char(cn); break;
        case 6:
            moves(0, 29, 30);
            map[30 + 29 * MAXMAP].flags |= MF_SIGHTBLOCK;
            map[30 + 30 * MAXMAP].flags |= MF_SIGHTBLOCK;
            map[30 + 31 * MAXMAP].flags |= MF_SIGHTBLOCK;
            reset_los(30, 30);
            break;
        case 7: ch[cn].driver = CDR_LOSTCON; break;
        case 8: ch[cn].serial++; break;
        }
        flags = player[1] != NULL;
        if (n && flags) confirms(0); // in the same tick
        ticks(1);
        after();
        check(!trade_open(cn) && !trade_open(me[1].cn) && !done, "over, and nothing has changed hands");
        check(me[1].ended == why_other[n], "the other reads why");
        if (n != 4 && n != 5 && n != 7 && n != 8) check(me[0].ended == why[n], "and so does he");
        check(!trade_locked(cn, ch[cn].item[slot]), "nothing stays locked");
        ch[cn].flags &= ~CF_DEAD;
        ch[cn].driver = 0;
        map[30 + 29 * MAXMAP].flags &= ~MF_SIGHTBLOCK;
        map[30 + 30 * MAXMAP].flags &= ~MF_SIGHTBLOCK;
        map[30 + 31 * MAXMAP].flags &= ~MF_SIGHTBLOCK;
        reset_los(30, 30);
        if (n == 5 || n == 7 || n == 8) me[0].trade = 0;
        count();
    }
}

static void invitations(void) {
    int a = me[0].cn, b = me[1].cn, c = me[2].cn;

    begin("asking");
    sends(0, "bh", 1, b);
    check(me[1].inviter == ch[a].ID, "asked");
    sends(0, "bh", 1, c);
    check(!me[2].inviter, "not twice within 5 seconds");
    sends(2, "bh", 1, b);
    check(me[1].inviter == ch[a].ID && strstr(me[2].text, "busy"), "one at a time");
    sends(2, "bib", 2, ch[a].ID, 1);
    sends(1, "bib", 2, ch[c].ID, 1);
    ticks(1);
    check(!trade_open(a) && !trade_open(b) && !trade_open(c), "only who was asked can say yes, and only to who asked");
    ticks(TICKS * 30);
    check(!me[1].inviter && strstr(me[0].text, "didn't answer"), "over after 30 seconds");
    sends(1, "bib", 2, ch[a].ID, 1);
    check(!trade_open(a), "too late");

    begin("no");
    sends(0, "bh", 1, b);
    sends(1, "bib", 2, ch[a].ID, 0);
    check(!me[1].inviter && strstr(me[0].text, "doesn't want"), "he says no");
    ticks(TICKS * 6);
    sends(0, "bh", 1, b);
    check(!me[1].inviter && strstr(me[0].text, "just said no"), "and isn't asked again at once");
    sends(0, "bh", 1, c);
    check(me[2].inviter == ch[a].ID, "but somebody else is");

    begin("ignored");
    ignore(b, ch[a].ID);
    sends(0, "bh", 1, b);
    check(!me[1].inviter && strstr(me[0].text, "ignoring"), "can't ask");
    ignore(b, ch[a].ID);

    begin("an old client");
    player[2]->knows_trade = 0;
    sends(0, "bh", 1, b);
    check(!me[1].inviter && strstr(me[0].text, "no trade window"), "he reads that it has no window");
    check(strstr(me[1].text, "wants to trade") != NULL, "the other reads that he wanted to");
    player[2]->knows_trade = 1;

    begin("too far, fighting, unseen");
    moves(0, 27, 30);
    sends(0, "bh", 1, b);
    check(!me[1].inviter && strstr(me[0].text, "close together"), "too far");
    moves(0, 29, 30);
    regen_fight(b, 0);
    sends(0, "bh", 1, b);
    check(!me[1].inviter && strstr(me[0].text, "fighting"), "fighting");
    ticks(TICKS * 20);
    ch[b].flags |= CF_INVISIBLE;
    sends(0, "bh", 1, b);
    check(!me[1].inviter, "nobody sees him");
    ch[b].flags &= ~CF_INVISIBLE;
    sends(0, "bh", 1, a);
    sends(0, "bh", 1, 0);
    sends(0, "bh", 1, 65535);
    check(!trade_open(a), "nobody, himself and a number that doesn't exist");

    begin("both ask each other");
    sends(0, "bh", 1, b);
    sends(1, "bh", 1, a);
    ticks(1);
    check(me[0].trade && me[0].trade == me[1].trade, "that is a yes");
    sends(2, "bh", 1, b);
    check(strstr(me[2].text, "busy") != NULL, "a third is told so");
    ticks(TICKS * 6);
    sends(0, "bh", 1, c);
    check(!me[2].inviter && strstr(me[0].text, "already"), "nobody has two");

    begin("two invitations, one trade");
    sends(0, "bh", 1, b); // Anna asks Bert
    sends(2, "bh", 1, a); // Carl asks Anna
    sends(1, "bib", 2, ch[a].ID, 1);
    sends(0, "bib", 2, ch[c].ID, 1);
    ticks(1);
    check(trade_open(a) && trade_open(b) && !trade_open(c), "the first yes counts");
    offers(2, 30, 1);
    sends(2, "bibb", 3, me[0].trade, 30, 1); // with the number of somebody else's trade
    sends(2, "bi", 8, me[0].trade);
    ticks(1);
    check(trade_open(a) && !me[0].side[1].there[0], "and a third has no say in it");
}

// ----- at random -----

static int RND(int n) { return rand() % n; }

static void someone_does_something(void) {
    int w = RND(PLAYERS), cn = me[w].cn, n, slot = 30 + RND(INVENTORYSIZE - 30), in;
    unsigned char junk[16];

    switch (RND(40)) {
    case 0 ... 2: sends(w, "bh", 1, me[RND(PLAYERS)].cn); break;
    case 3 ... 6:
        if (me[w].inviter) sends(w, "bib", 2, me[w].inviter, RND(8) > 0);
        break;
    case 7 ... 12: offers(w, slot, RND(5) > 0); break;
    case 13: pays(w, RND(3) ? RND(3000) : ch[cn].gold + RND(3) - 1); break;
    case 14 ... 20:
        if (me[w].stage == TRADE_SURE) confirms(w);
        else accepts(w);
        break;
    case 21: 
        if (!RND(4)) sends(w, "bi", 6, me[w].trade);
        break;
    case 22:
        if (!RND(8)) sends(w, "bi", 8, me[w].trade);
        break;
    case 23: sends(w, "bibb", 9, me[w].trade, RND(3), RND(14)); break;
    case 24: // anything at all
        for (n = 0; n < (int)sizeof(junk); n++) junk[n] = rand();
        junk[0] = RND(13);
        if (RND(2)) memcpy(junk + 1, &me[w].trade, 4);
        if (junk[0] == 7) break; // he would confirm something he didn't look at
        if (junk[0]) trade_receive(w + 1, junk, RND(sizeof(junk) + 1));
        break;
    case 25 ... 26: // his backpack
        in = ch[cn].item[slot];
        n = trade_locked(cn, in);
        check(swap(cn, slot) == 0 || !n, "what is locked can't be moved");
        if (ch[cn].citem) store_citem(cn);
        break;
    case 27: // something changes one of his items, lock or not
        if (RND(6) || !(in = ch[cn].item[slot])) break;
        it[in].mod_value[0] = RND(20);
        break;
    case 28: // or moves it
        if (RND(6) || !(in = ch[cn].item[slot])) break;
        for (n = 30; n < INVENTORYSIZE && ch[cn].item[n]; n++);
        if (n == INVENTORYSIZE) break;
        ch[cn].item[slot] = 0;
        ch[cn].item[n] = in;
        break;
    case 29: // or puts another with the same number there
        if (RND(6) || !(in = ch[cn].item[slot])) break;
        it[in].serial++;
        break;
    case 30: // he pays somebody else
        if (RND(6)) break;
        n = min(ch[cn].gold, RND(50000));
        ch[cn].gold -= n;
        ch[me[(w + 1) % PLAYERS].cn].gold += n;
        break;
    case 31:
        if (!RND(6)) moves(w, 25 + RND(8), 31 + RND(3));
        break;
    case 32:
        if (!RND(10)) regen_fight(cn, 0);
        break;
    case 33:
        if (!RND(10)) disconnects(w);
        break;
    case 34:
        if (!RND(10)) ch[cn].flags |= CF_DEAD;
        break;
    case 35 ... 38: ticks(RND(40)); break;
    case 39: ticks(TICKS * 3); break;
    }
}

static void at_random(int rounds) {
    int n, trades = 0, one_sided = 0;

    begin("at random");
    for (round_nr = 1; round_nr <= rounds && failures < 20; round_nr++) {
        before();
        someone_does_something();
        if (done) {
            trades++;
            for (n = 0; n < PLAYERS; n++)
                if (me[n].ended == 1 && (me[n].flags & TRADE_F_GETS_NOTHING)) one_sided++;
            after();
        } else {
            for (n = 0; n < PLAYERS; n++) had_gold[n] = ch[me[n].cn].gold; // it may have been spent
            after();
        }
        count();
        ticks(1);
        same_as_server();
        for (n = 0; n < PLAYERS; n++) {
            if (!player[n + 1]) connects(n);
            if (RND(20) == 0) ch[me[n].cn].flags &= ~CF_DEAD;
        }
        if (round_nr % 200 == 0) stand();
    }
    printf("    %d random steps, %d trades, %d of them for nothing\n", round_nr - 1, trades, one_sided);
    check(trades > rounds / 2000, "enough trades to prove something");
}

int main(int argc, char *argv[]) {
    maxchars = 384;
    maxitem = 20480;
    maxeffect = 1024;
    areaID = 40; // nothing of its own to load
    areaM = 1;
    multi = 0;
    srand(argc > 2 ? atoi(argv[2]) : 1);
    ticker = 100000;
    time_now = realtime = time(NULL);

    if (!init_mem() || !init_prof() || !init_log() || !init_sector() || !init_los() || !init_timer() || !init_notify() || !init_create() || !init_lib() || !init_path() || !init_effect() || !init_container() || !init_store()) {
        printf("FAIL the world didn't start\n");
        return 1;
    }
    player = xcalloc(sizeof(struct player *) * MAXPLAYER, IM_BASE);

    dlight = 255;
    world();
    count();
    a_trade();
    condition();
    at_the_last_moment();
    locked();
    no_material();
    refused();
    no_room();
    endings();
    invitations();
    at_random(argc > 1 ? atoi(argv[1]) : 100000);

    printf("trade: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
