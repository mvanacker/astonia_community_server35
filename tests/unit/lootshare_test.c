/*
 * Unit test for group loot (src/lootshare.c). Dying, bodies, opening them,
 * taking things out and decay are the real code (death.c, container.c, do.c,
 * act.c, expire.c, killshare.c), the world round them is stubbed.
 *
 * After every step each item there is must be in exactly one place, and with
 * nobody to share with everything must be as it was before there were shares.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "container.h"
#include "create.h"
#include "death.h"
#include "do.h"
#include "drdata.h"
#include "drvlib.h"
#include "expire.h"
#include "item_id.h"
#include "killshare.h"
#include "lootrule.h"
#include "libload.h"
#include "lootshare.h"
#include "mission.h"
#include "military.h"
#include "lordattack.h"
#include "missionlord.h"
#include "act.h"
#include "demonkind.h"
#include "party.h"
#include "see.h"
#include "pulse.h"
#include "rareluck.h"
#include "tool.h"
#include "lord_data.inc" // the structs of src/missionlord.c, see lootshare_test.sh

#undef calloc
#undef free

#define CHARS 32
#define ITEMS 4000

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

static void near_to(const char *what, double got, double want, double off) {
    checks++;
    if (got > want - off && got < want + off) return;
    printf("FAIL %s: got %.4f, want %.4f +- %.4f\n", what, got, want, off);
    failures++;
}

// ----- the world -----

struct character *ch;
struct item *it;
struct map *map;
int new_dungeons; // off: a demon lord may have a skill orb
int ticker = 1000, maxchars = CHARS, maxitem = ITEMS, maxeffect = 1, areaID = 1, error, used_items, sercn = 100, serin = 1, mem_usage;

enum { T_SWORD = 1,
       T_KEY,
       T_STONE,
       T_SKULL,
       T_RING,
       T_MONEY,
       T_BODY,
       T_CAP,
       T_ORE,
       T_POOL,
       T_SPECIAL,
       T_HEAD,
       T_LAB,
       T_GEAR,
       T_ANY,
       T_ARMOR,
       T_COUNT };
static struct item template[T_COUNT];
static struct loot_table table;

static int full_area; // an error is expected
void elog(char *format, ...) {
    if (full_area) return;
    printf("FAIL elog: %s\n", format);
    failures++;
}
void xlog(char *format, ...) {}
void ilog(char *format, ...) {}
void charlog(int cn, char *format, ...) {}
void dlog(int cn, int in, char *format, ...) {}
int log_char(int cn, int type, int dat1, char *format, ...) { return 1; }
void btrace(char *msg) {}
void *xcalloc(int size, int ID) { return calloc(1, size); }

int create_item_nr(int tmp) {
    int n;

    for (n = 1; n < ITEMS && it[n].flags; n++);
    if (n == ITEMS) return 0;
    it[n] = template[tmp];
    it[n].flags |= IF_USED;
    it[n].serial = serin++;
    it[n].dummy[0] = tmp;
    used_items++;
    return n;
}
int copy_item(int in) {
    int n = create_item_nr(T_SWORD), serial = it[n].serial;

    it[n] = it[in];
    it[n].serial = serial;
    it[n].x = it[n].y = it[n].carried = it[n].contained = it[n].content = 0;
    return n;
}
void free_item(int in) {
    if (!it[in].flags) expect("an item is destroyed once", in, 0);
    if (it[in].content) expect("nothing in what is destroyed", it[in].content, 0);
    it[in].flags = 0;
    used_items--;
}
const struct item *item_template(int tmp) { return template + tmp; }
void char_loot_table(int tmp, struct loot_table *t) { *t = table; }
int create_item(char *name) { return create_item_nr(strncmp(name, "alc_stone", 9) ? T_BODY : T_STONE); }
int item_full(const struct item *in) { return in->complexity; }
void stone_from(int in, int level) {
    (void)in, (void)level;
}
int create_special_item(int strength, int potionprob, int maxchance, int level) { return create_item_nr(T_GEAR); }
int create_special_potion(int strength) { return create_item_nr(T_SPECIAL); }
int demonkind_score(int cn, int score, int killer) { return score; }
int demonkind_anyslot(int level) { return create_item_nr(T_ANY); }
int demonkind_piece(int level) { return create_item_nr(T_ARMOR); }
int demonkind_tier(int level) { return 3; }
int demonkind_gear(int level) { return 1; }
int create_money_item(int amount) {
    int in = create_item_nr(T_MONEY);

    it[in].value = amount;
    return in;
}
char *bignumber(int val) { return "some"; }
int bond_mine(int cn, int in) { return 1; } // nothing a monster leaves is bound
int can_carry(int cn, int in, int quiet) {
    int n;

    for (n = 0; n < INVENTORYSIZE; n++)
        if (ch[cn].item[n] && IDR_ONECARRY(it[in].driver) && it[ch[cn].item[n]].driver == it[in].driver) return 0;
    return 1;
}
void tel(const char *event, const char *format, ...) {}

int remove_char(int cn) { return 1; }
void destroy_chareffects(int cn) {}
int bigdir(int dir) { return 1; }
void destroy_char(int cn) { ch[cn].flags = 0; }
void notify_area(int x, int y, int type, int dat1, int dat2, int dat3) {}
int drop_item_extended(int in, int x, int y, int dist) {
    if (map[x + y * MAXMAP].it) return 0;
    map[x + y * MAXMAP].it = in;
    it[in].x = x;
    it[in].y = y;
    return 1;
}
int remove_item_map(int in) {
    map[it[in].x + it[in].y * MAXMAP].it = 0;
    it[in].x = it[in].y = 0;
    return 1;
}
void grave_store(int body) {}

static void (*timer)(int, int, int, int, int);
static int targ[5];
int set_timer(int due, void (*func)(int, int, int, int, int), int d1, int d2, int d3, int d4, int d5) {
    timer = func;
    targ[0] = d1, targ[1] = d2, targ[2] = d3, targ[3] = d4, targ[4] = d5;
    return 1;
}
static void decay(void) { // one turn of the body's timer
    void (*f)(int, int, int, int, int) = timer;

    timer = NULL;
    if (f) f(targ[0], targ[1], targ[2], targ[3], targ[4]);
}

int dx2offset(int dir, int *x, int *y, int *diag) {
    *x = 1, *y = 0;
    return 1;
}
int loot_next_body(int cn, int x, int y) { return 0; }
void loot_picked(int cn, int in, int ct) {}
int store_citem(int cn) { // into the backpack, or the purse
    int n, in = ch[cn].citem;

    ch[cn].citem = 0;
    if (it[in].flags & IF_MONEY) {
        ch[cn].gold += it[in].value;
        it[in].contained = it[in].carried = 0;
        free_item(in);
        return 1;
    }
    for (n = 30; ch[cn].item[n]; n++);
    ch[cn].item[n] = in;
    return 1;
}
void check_container_item(int cn); // act.c

#define M 20 // the monster, at 11,10; players stand at 10,10

static int party[CHARS];
int party_id(int cn) { return party[cn]; }
int party_near(int ID, int co, int who[PARTY_MAX]) {
    int cn, cnt = 0;

    for (cn = 1; cn < CHARS; cn++)
        if (ch[cn].flags && party[cn] == ID && killshare_party_near(co, cn)) who[cnt++] = cn;
    return cnt;
}
unsigned int party_last_turn(int cn) { return 0; }
int party_fights(int cn) { return 1; }
void party_take_turn(int cn) {}
void give_exp_bonus(int cn, int val) {}
static struct lord_data hunter; // on M, for the player of hunter.cn
static struct lord_ppd lord_owed;
static struct military_ppd military;
static struct rareluck_ppd luck[CHARS];
void *set_data(int cn, int ID, int size) {
    if (ID == DRD_RARELUCK_PPD) return luck + cn;
    return ID == DRD_MILITARY_PPD ? &military : get_data(cn, ID, size);
}
void *get_data(int cn, int ID, int size) {
    if (!hunter.cn) return NULL;
    if (ID == DRD_LORDDRIVER && cn == M) return &hunter;
    return ID == DRD_LORD_PPD && cn == hunter.cn ? &lord_owed : NULL;
}
#define QUEST_DRIVER 999 // of a monster whose death a quest counts
static int credited[CHARS], helped[CHARS];
static void credit(int victim, int cn) { credited[cn]++; }
int char_driver(int nr, int type, int cn, int ret, int last_action) {
    if (nr == CDR_MISSIONLORD && type == CDT_DEAD) missionlord_died(cn, ret);
    if (nr == QUEST_DRIVER && type == CDT_DEAD) killshare_credit(cn, ret, credit);
    return 1;
}
void pentstat_kill(int cn, int killer) {}
int register_kill_in_section(int cn, int co) { return 0; }
int demonkind_counts(int cn) { return 1; }
int pents_dense_here(void) { return 0; }
void stats_update(int cn, int onl, int gold) {}
void army_promotion(int cn, int co) {}
int essence_drop(int cn, int co, int n) { // as in src/essence.c
    int slot = 30;

    while (ch[cn].item[slot]) slot++;
    it[ch[cn].item[slot] = create_item_nr(T_SPECIAL)].carried = cn;
    return 1;
}
int skillorb_drop(int cn, int co) { // as in src/skillorb.c
    int slot = 30;

    while (ch[cn].item[slot]) slot++;
    it[ch[cn].item[slot] = create_item_nr(T_SPECIAL)].carried = cn;
    return ch[cn].item[slot];
}
int char_dist(int cn, int co) { // as in drvlib.c
    int dx = abs(ch[cn].x - ch[co].x), dy = abs(ch[cn].y - ch[co].y);

    return 2 * max(dx, dy) + min(dx, dy);
}

// ----- scenes -----

#define X 11
#define Y 10
#define SPOT (X + Y * MAXMAP)

// Every item is on the map, carried or in a container, once.
static void accounted(const char *what) {
    static int seen[ITEMS];
    int n, cn, ct, live = 0;

    memset(seen, 0, sizeof(seen));
    for (cn = 1; cn < CHARS; cn++) {
        if (!ch[cn].flags) continue;
        for (n = 0; n < INVENTORYSIZE; n++) seen[ch[cn].item[n]]++;
        seen[ch[cn].citem]++;
    }
    for (ct = 1; ct < MAXCONTAINER; ct++) {
        if (!con[ct].in && !con[ct].cn) continue;
        if (!it[con[ct].in].flags) expect("a container without its body", ct, 0);
        for (n = 0; n < CONTAINERSIZE; n++) {
            if (con[ct].item[n] && it[con[ct].item[n]].contained != ct) expect("an item knows its container", it[con[ct].item[n]].contained, ct);
            seen[con[ct].item[n]]++;
        }
    }
    if (map[SPOT].it) seen[map[SPOT].it]++;
    for (n = 1; n < ITEMS; n++) {
        if (!it[n].flags && !seen[n]) continue;
        live++;
        checks++;
        if (it[n].flags && seen[n] == 1) continue;
        printf("FAIL %s: item %d (%s) flags %llx is in %d places\n", what, n, it[n].name, it[n].flags, seen[n]);
        failures++;
    }
    expect(what, live, used_items);
}

static void clean(void) {
    int n;

    for (n = 1; n < MAXCONTAINER; n++)
        if (con[n].in) free_container(n);
    memset(ch, 0, sizeof(struct character) * CHARS);
    memset(it, 0, sizeof(struct item) * ITEMS);
    map[SPOT].it = 0;
    memset(party, 0, sizeof(party));
    memset(&table, 0, sizeof(table));
    used_items = 0;
    timer = NULL;
}

// Players 1 to n beside the monster, in a party if together.
static void scene(int n, int together) {
    int cn;

    clean();
    for (cn = 1; cn <= n; cn++) {
        ch[cn].flags = CF_USED | CF_PLAYER | CF_WARRIOR;
        ch[cn].ID = 1000 + cn;
        ch[cn].serial = sercn++;
        ch[cn].level = 30;
        ch[cn].x = ch[cn].y = 10;
        if (together) party[cn] = 7;
    }
    ch[M].flags = CF_USED;
    ch[M].serial = sercn++;
    ch[M].level = 30;
    ch[M].x = X;
    ch[M].y = Y;
}

static int carry(int slot, int tmp, int kind) {
    int in = create_item_nr(tmp);

    ch[M].item[slot] = in;
    it[in].carried = M;
    if (kind) loot_mark(in, M, kind, tmp);
    return in;
}

static void slay(int killer) {
    lootshare_kill(M, killer);
    die_char(M, killer, 0);
}

static int body(void) { return map[SPOT].it; }

// How many things made from tmp (0: any) player cn finds in the body, -1: may not open it
static int finds(int cn, int tmp) {
    int n, cnt = 0, ct = container_for(cn, body());

    if (!ct) return -1;
    for (n = 0; n < CONTAINERSIZE; n++)
        if (con[ct].item[n] && (!tmp || it[con[ct].item[n]].dummy[0] == tmp)) cnt++;
    return cnt;
}

static int finds_gold(int cn) {
    int n, in, ct = container_for(cn, body());

    for (n = 0; ct && n < CONTAINERSIZE; n++)
        if ((in = con[ct].item[n]) && (it[in].flags & IF_MONEY)) return it[in].value;
    return 0;
}

// Player cn clicks the body and takes everything, as a client does.
static int empty(int cn) {
    int n, cnt = 0;

    ch[cn].con_in = 0;
    if (!body() || !use_item(cn, body())) return -1;
    for (n = 0; n < CONTAINERSIZE; n++) {
        int before = finds(cn, 0);

        if (!container_for(cn, body()) || !con[container_for(cn, body())].item[n]) continue;
        ch[cn].citem = 0;
        container(cn, n, 1, 1);
        cnt += before - finds(cn, 0);
    }
    check_container_item(cn);
    return cnt;
}

// ----- tests -----

static void setup(void) {
    int n;

    ch = calloc(CHARS, sizeof(struct character));
    it = calloc(ITEMS, sizeof(struct item));
    map = calloc(MAXMAP * MAXMAP, sizeof(struct map));
    init_container();
    for (n = 1; n < T_COUNT; n++) {
        template[n].flags = IF_TAKE;
        template[n].value = 100;
        snprintf(template[n].name, sizeof(template[n].name), "thing %d", n);
    }
    template[T_SWORD].flags |= IF_WNRHAND | IF_SWORD;
    template[T_KEY].flags |= IF_QUEST;
    template[T_KEY].ID = 77;
    template[T_STONE].ID = IID_ALCHEMY_INGREDIENT;
    template[T_SKULL].flags |= IF_QUEST;
    template[T_RING].flags |= IF_QUEST | IF_WNLRING;
    template[T_RING].mod_index[0] = V_LIGHT;
    template[T_RING].mod_value[0] = 1;
    template[T_MONEY].flags |= IF_MONEY;
    template[T_BODY].flags = IF_USE;
    template[T_CAP].driver = IDR_PALACECAP;
    template[T_ORE].driver = IDR_ENHANCE;
    template[T_ORE].value = 1000;
    template[T_ORE].drdata[1] = 100;
    template[T_POOL].flags = IF_USE;
    template[T_HEAD].ID = IID_AREA15_HEAD;
    template[T_LAB].flags |= IF_LABITEM;
    for (n = T_GEAR; n <= T_ARMOR; n++) {
        template[n].ID = IID_GENERIC_SPECIAL;
        template[n].mod_index[0] = V_ATTACK;
        template[n].mod_value[0] = 1;
    }
}

// The rule as it was: owner or killer, whoever that is, in one container.
static void access_as_before(void) {
    static const int who[] = {0, 1, 2, M};
    int o, k, cn, in, ct, want;

    scene(3, 0);
    in = create_item_nr(T_BODY);
    ct = create_item_container(in);
    for (o = 0; o < 4; o++)
        for (k = 0; k < 4; k++)
            for (cn = 1; cn <= 3; cn++) {
                con[ct].owner = who[o] ? charID(who[o]) : 0;
                con[ct].killer = charID(who[k]);
                want = con[ct].owner && charID(cn) != con[ct].owner && charID(cn) != con[ct].killer ? 0 : ct;
                expect("who may open a body", container_for(cn, in), want);
                expect("an empty one stays open", container_spent(cn, in), 0);
            }
}

// Nobody to share with: the body holds exactly the monster's own things.
static void alone(void) {
    int way, n, own[4], slot[4] = {8, 30, 31, 32}, ct;
    struct character before;

    for (way = 0; way < 5; way++) {
        scene(3, way == 1 || way == 2 || way == 4);
        if (way == 1) ch[2].x = ch[3].x = 100; // the others are far away
        if (way == 2) ch[2].level = ch[3].level = 60; // or get no exp for it
        if (way == 3) party[2] = party[3] = 7; // or the killer isn't in their party
        table.item[0] = T_STONE;
        table.prob[0] = 9999;
        own[0] = carry(slot[0], T_SWORD, LOOT_FIXED);
        own[1] = carry(slot[1], T_STONE, LOOT_ROLLED);
        own[2] = carry(slot[2], T_SPECIAL, LOOT_SPECIAL);
        own[3] = carry(slot[3], T_KEY, LOOT_NONE);
        ch[M].gold = 777;
        before = ch[M];

        if (way == 4) used_items += full_area = ITEMS; // or the area has no room for more items
        lootshare_kill(M, 1);
        srand(way);
        n = rand();
        srand(way);
        expect("no share: no bag", lootshare_die(M), 0);
        used_items -= full_area;
        full_area = 0;
        expect("no share: no dice", rand(), n);
        expect("no share: the monster is untouched", memcmp(&before, ch + M, sizeof(before)), 0);

        die_char(M, 1, 0);
        ct = it[body()].content;
        expect("no share: one container", con[ct].next_share, 0);
        for (n = 0; n < 4; n++) expect("no share: its things in their order", con[ct].item[n], own[n]);
        expect("no share: its money", finds_gold(1), 777);
        expect("no share: nothing else", finds(1, 0), 5);
        expect("no share: only for the killer", finds(2, 0), -1);
        accounted("no share");
        expect("the killer takes it all", empty(1), 5);
        expect("the others are refused", empty(2), -1);
        expect("an empty body can still be opened", use_item(1, body()), 1);
        accounted("no share, taken");
        decay();
        expect("and is gone soon", body(), 0);
        accounted("no share, gone");
    }

    // a player's body is never shared
    scene(3, 1);
    ch[M].flags |= CF_PLAYER;
    lootshare_kill(M, 1);
    expect("a player's things", lootshare_die(M), 0);
}

static void party_of(int size) {
    int m, sizes = lootshare_percent(size), swords = 0, things[7];

    scene(6, 0);
    for (m = 1; m <= size; m++) party[m] = 7;
    ch[6].x = 10; // whoever isn't in the party stands there too
    carry(8, T_SWORD, LOOT_FIXED);
    carry(30, T_KEY, LOOT_FIXED);
    carry(31, T_SKULL, LOOT_ROLLED); // it did drop
    carry(32, T_SPECIAL, LOOT_NONE); // picked up somewhere
    ch[M].gold = 1000;
    lootshare_kill(M, 2);
    ch[2].ID = 9999; // half a second later the killer has left, and his number is another's
    die_char(M, 2, 0);
    expect("whoever came after the killer", finds(2, 0), -1);
    ch[2].ID = 1002;

    for (m = 1; m <= size; m++) {
        swords += finds(m, T_SWORD);
        expect("gear: one or none", finds(m, T_SWORD) == 0 || finds(m, T_SWORD) == 1, 1);
        expect("everybody's own key", finds(m, T_KEY), 1);
        expect("everybody's own quest item", finds(m, T_SKULL), 1);
        expect("money", finds_gold(m), 10 * sizes);
        expect("what exists once is the killer's", finds(m, T_SPECIAL), m == 2);
    }
    expect("no more than one each", swords <= size, 1);
    for (; m <= 6; m++) expect("nothing for others", finds(m, 0), -1);
    for (m = 1; m <= 6; m++) things[m] = finds(m, 0);
    accounted("shares");

    // the party breaks up, one logs out, his character number goes to another
    memset(party, 0, sizeof(party));
    ch[1].ID = 5000;
    expect("a stranger with his number", empty(1), -1);
    ch[1].ID = 1001;

    expect("somebody takes his share", empty(2), things[2]);
    expect("and his window closes", ch[2].con_in, 0);
    expect("he can't open it again", empty(2), -1);
    decay();
    expect("the body stays for the others", body() != 0, 1);
    accounted("one share taken");
    for (m = 1; m <= size; m++)
        if (m != 2) expect("each takes his own", empty(m), things[m]);
    for (m = 1; m <= size; m++) expect("nobody has two", ch[m].gold, 10 * sizes);
    accounted("all taken");
    decay();
    expect("all taken: the body goes", body(), 0);
    accounted("body gone");
}

static void decays(void) {
    int n, turns = NPC_BODY_DECAY_TIME / (TICKS * 5) + 1;

    scene(3, 1);
    carry(8, T_KEY, LOOT_FIXED);
    slay(1);
    ch[1].con_in = body();
    for (n = 0; n < turns && body(); n++) {
        if (n == turns - 2) accounted("before it decays");
        decay();
    }
    expect("not all taken: it decays after five minutes", n >= turns - 2 && n <= turns, 1);
    expect("with everything in it", used_items, 0);
    check_container_item(1);
    expect("who had it open", ch[1].con_in, 0);
    for (n = 1; n < MAXCONTAINER; n++)
        if (con[n].in || con[n].cn) break;
    expect("no container is left behind", n, MAXCONTAINER);
    accounted("decayed");

    // no place for a body: the shares are gone with it
    scene(3, 1);
    carry(8, T_SWORD, LOOT_FIXED);
    map[SPOT].it = create_item_nr(T_POOL);
    slay(1);
    expect("no place for a body", used_items, 1);
    accounted("no body");
}

static void wishes(void) {
    int in;

    // one cap at a time: who has one doesn't need another
    scene(3, 1);
    carry(30, T_CAP, LOOT_FIXED);
    ch[2].item[30] = create_item_nr(T_CAP);
    slay(1);
    expect("who has it already", finds(2, T_CAP), 0);
    expect("who hasn't", finds(3, T_CAP), 1);

    // ore counts as money
    scene(2, 1);
    in = carry(30, T_ORE, LOOT_NONE);
    loot_mark(in, M, LOOT_FIXED, 0); // the mine makes it bigger than its template
    slay(1);
    in = con[container_for(2, body())].item[0];
    expect("ore, less for each", it[in].value, 10 * lootshare_percent(2));
    expect("ore, units", *(unsigned int *)(it[in].drdata + 1), lootshare_percent(2));

    // a mark is worth nothing on another item with the same number
    scene(2, 1);
    in = carry(30, T_SWORD, LOOT_FIXED);
    it[in].serial = serin++;
    slay(1);
    expect("another item since", finds(2, 0), 0);
    expect("it is the killer's", finds(1, 0), 1);
}

// Monsters that leave no body
static void bags(void) {
    int in, n;

    scene(3, 1);
    carry(30, T_KEY, LOOT_FIXED);
    carry(8, T_SWORD, LOOT_FIXED);
    ch[M].flags |= CF_NOBODY;
    loot_on_ground(M);
    expect("something to drop", !!(ch[M].flags & CF_ITEMDEATH), 1);
    slay(1);
    expect("a bag", it[body()].sprite, LOOTSHARE_BAG);
    for (n = 1; n <= 3; n++) {
        expect("with a key for each", finds(n, T_KEY), 1);
        expect("and nothing else, as before", finds(n, 0), 1);
    }
    accounted("bag");

    // alone it is the thing itself, for everybody
    scene(1, 0);
    in = carry(30, T_KEY, LOOT_FIXED);
    ch[M].flags |= CF_NOBODY;
    loot_on_ground(M);
    slay(1);
    expect("alone: the key on the ground", body(), in);

    // never dropped anything, never will
    scene(3, 1);
    table.item[0] = T_STONE;
    table.prob[0] = 9999;
    carry(30, T_KEY, LOOT_FIXED);
    ch[M].flags |= CF_NOBODY;
    slay(1);
    expect("no body, no bag", body(), 0);
    accounted("nothing left");

    // what the others roll makes a bag, too
    scene(3, 1);
    table.item[0] = T_STONE;
    table.prob[0] = 9999;
    ch[M].flags |= CF_NOBODY;
    loot_on_ground(M);
    slay(1);
    expect("the killer had no luck", finds(1, 0), 0);
    accounted("rolled bag");

    // a pool of blood to scoop from stays what it is
    scene(3, 1);
    in = carry(30, T_POOL, LOOT_FIXED);
    ch[M].flags |= CF_NOBODY;
    loot_on_ground(M);
    slay(1);
    expect("the pool", body(), in);
}

// Each member's chances, counted
static void chances(void) {
    int size, k, m, n, got[PARTY_MAX + 1], rings[PARTY_MAX + 1], gear[PARTY_MAX + 1], special, skulls, uneven, kills = 20000;
    double want, total, before = 0;

    for (size = 1; size <= PARTY_MAX; size++) {
        total = (double)size * lootshare_percent(size);
        expect("the total grows with every member", total > before, 1);
        before = total;
    }
    expect("alone it is what it was", lootshare_percent(1), 100);

    for (size = 1; size <= PARTY_MAX; size += size == 1 ? 1 : 2) {
        memset(got, 0, sizeof(got));
        memset(rings, 0, sizeof(rings));
        memset(gear, 0, sizeof(gear));
        special = skulls = uneven = 0;
        for (k = 0; k < kills; k++) {
            scene(size, 1);
            table.item[0] = T_STONE, table.prob[0] = 1100;
            table.item[1] = T_SKULL, table.prob[1] = 4000;
            table.item[2] = T_RING, table.prob[2] = 2000;
            table.special_prob = 10;
            // as create_char_nr() rolls when the monster is made
            if (RANDOM(10000) < 1100) carry(30, T_STONE, LOOT_ROLLED);
            if (RANDOM(10000) < 4000) carry(31, T_SKULL, LOOT_ROLLED);
            if (RANDOM(10000) < 2000) carry(32, T_RING, LOOT_ROLLED);
            if (RANDOM(10) == 0) RANDOM(LOOT_GEAR) ? carry(33, T_SPECIAL, LOOT_SPECIAL) : carry(33, T_GEAR, LOOT_RARE);
            slay(1);
            for (m = 1; m <= size; m++) {
                got[m] += finds(m, T_STONE);
                special += finds(m, T_SPECIAL);
                rings[m] += finds(m, T_RING);
                gear[m] += finds(m, T_GEAR);
                skulls += finds(m, T_SKULL);
                if (finds(m, T_SKULL) != finds(1, T_SKULL)) uneven++;
            }
        }
        want = 0.11 * lootshare_percent(size) / 100;
        for (m = 1; m <= size; m++) near_to("a stone for each member, the killer like the others", (double)got[m] / kills, want, 0.011);
        for (m = n = 0; m <= size; m++) n += got[m];
        near_to("stones in all", (double)n / kills, want * size, 0.02);
        near_to("potions in all", (double)special / kills, 0.08 * size * lootshare_percent(size) / 100, 0.02);
        for (m = 1; m <= size; m++) { // no luck in these: the chances add up, give or take one
            near_to("rings for each", rings[m], 0.20 * kills * lootshare_percent(size) / 100, 1.3);
            near_to("gear for each", gear[m], 0.02 * kills * lootshare_percent(size) / 100, 1.3);
        }
        near_to("quest items: the usual chance", (double)skulls / kills / size, 0.40, 0.015);
        expect("and then for everybody", uneven, 0);
    }
}

// Silver a party finds in a monster that wears what it wants to sell, against
// what one player finds: the table, nothing else. Nearly all gold in the game
// comes from such gear (docs/economy.md).
static void income(void) {
    static const int worn[] = {8, 1, 3, 30, 31}; // sword, armor, helmet, and two things it carries
    int size, k, m, n, in, ct, kills = 20000, whole;
    double silver, alone = 0, one[PARTY_MAX + 1], most, least;

    for (size = 1; size <= PARTY_MAX; size++) {
        memset(one, 0, sizeof(one));
        whole = 0;
        for (k = 0; k < kills; k++) {
            scene(size, 1);
            for (n = 0; n < 5; n++) carry(worn[n], n == 4 ? T_HEAD : T_SWORD, LOOT_FIXED);
            carry(32, T_KEY, LOOT_FIXED);
            carry(33, T_STONE, LOOT_FIXED); // what a demon lord always drops
            carry(34, T_LAB, LOOT_FIXED);
            carry(35, T_CAP, LOOT_FIXED);
            ch[M].gold = 200;
            slay(1);
            for (m = 1; m <= size; m++) {
                whole += finds(m, T_KEY) + finds(m, T_STONE) + finds(m, T_LAB) + finds(m, T_CAP);
                ct = container_for(m, body());
                for (n = 0; n < CONTAINERSIZE; n++)
                    if ((in = con[ct].item[n]) && (it[in].dummy[0] == T_SWORD || it[in].dummy[0] == T_HEAD || (it[in].flags & IF_MONEY))) one[m] += it[in].value;
            }
        }
        for (m = 1, silver = most = 0, least = 1e9; m <= size; m++) {
            silver += one[m];
            most = max(most, one[m]);
            least = min(least, one[m]);
        }
        if (size == 1) alone = silver;
        expect("alone: gear and purse", (int)(alone / kills), 700);
        near_to("silver of a party, by the table", silver / alone, size * lootshare_percent(size) / 100.0, 0.03);
        near_to("as much for the killer as for the others", most / least, 1, 0.03);
        expect("keys, stones and the like for each, always", whole, 4 * size * kills);
    }
}

// A group of demons drops as much as one: its first by the odds of dense pents, the others nothing.
static void groups(void) {
    int k, m, kills = 20000, gear[4] = {0}, any[4] = {0}, armor[4] = {0};

    for (k = 0; k < 1000; k++) {
        scene(3, 1);
        table.item[0] = T_STONE, table.prob[0] = 9999;
        table.special_prob = 1;
        loot_source(M, LOOTSRC_NOTHING);
        slay(1);
        expect("not the first of a group: nothing for anybody", finds(1, 0) + finds(2, 0) + finds(3, 0), 0);
    }
    for (k = 0; k < kills; k++) {
        scene(3, 1);
        table.special_prob = 5;
        loot_source(M, LOOTSRC_DENSE);
        if (k & 1) carry(30, T_GEAR, LOOT_RARE); // what he was made with doesn't count
        slay(1);
        for (m = 1; m <= 3; m++) {
            gear[m] += finds(m, T_GEAR);
            any[m] += finds(m, T_ANY);
            armor[m] += finds(m, T_ARMOR);
        }
    }
    for (m = 1; m <= 3; m++) { // the killer like the others, give or take one; 50% for three as with the exp, not 82
        near_to("magic items as from the template", gear[m], kills * 0.50 / 5 / LOOT_GEAR * (DENSE_ANYSLOT - 1) / DENSE_ANYSLOT, 1.3);
        near_to("of any slot", any[m], kills * 0.50 / 5 / LOOT_GEAR / DENSE_ANYSLOT, 1.3);
        near_to("demon armor", armor[m], kills * 0.50 / DENSE_GEAR, 1.3);
    }

    // the next monster with this number is an ordinary one
    scene(2, 1);
    loot_source(M, LOOTSRC_NOTHING);
    ch[M].serial = sercn++;
    table.item[0] = T_STONE, table.prob[0] = 10000;
    for (k = m = 0; k < 50; k++) {
        ch[M].flags = CF_USED;
        slay(1);
        m += finds(2, T_STONE);
        free_container(it[body()].content);
        map[SPOT].it = 0;
    }
    expect("another monster since", m > 25, 1);
}

// Rare things and who killed it, on a body and on the ground.
static void rare(void) {
    int k, n, in, dry = 0, longest = 0, got = 0, kills = 200000;

    // no player: what it was made with
    scene(1, 0);
    in = carry(30, T_GEAR, LOOT_RARE);
    ch[1].flags &= ~CF_PLAYER;
    slay(1);
    expect("killed by no player: its own gear", con[it[body()].content].item[0], in);
    accounted("killed by no player");

    // a player: his own luck, and none of what it carried
    for (k = 0; k < kills; k++) {
        scene(1, 0);
        table.special_prob = 20;
        if (k % 3 == 0) carry(30, T_GEAR, LOOT_RARE);
        slay(1);
        n = finds(1, T_GEAR);
        got += n;
        dry = n ? 0 : dry + 1;
        longest = max(longest, dry);
    }
    near_to("1 in 100", got, kills / 100.0, 1.3);
    expect("never 200 kills without", longest < 200, 1);
    expect("but not like clockwork", longest > 150, 1);

    // one thing on the ground, for everybody as before
    for (k = got = 0; k < 20000; k++) {
        scene(1, 0);
        table.item[0] = T_RING, table.prob[0] = 200;
        if (k % 3 == 0) carry(30, T_RING, LOOT_ROLLED);
        ch[M].flags |= CF_NOBODY;
        loot_on_ground(M);
        slay(1);
        if (!body()) continue;
        expect("the ring itself", it[body()].dummy[0], T_RING);
        got++;
    }
    near_to("rings on the ground", got, 400, 1.3);
    accounted("rings on the ground");

    // something else has the only place: no roll, and no luck used up
    scene(1, 0);
    table.item[0] = T_RING, table.prob[0] = 9999;
    in = carry(30, T_KEY, LOOT_FIXED);
    ch[M].flags |= CF_NOBODY;
    loot_on_ground(M);
    k = luck[1].track[RARE_ROLLED].pos;
    slay(1);
    expect("the key keeps its place", body(), in);
    expect("and the luck is kept", luck[1].track[RARE_ROLLED].pos, k);
}

// The lord of a mission for 500 demons, dying the way the server lets him: 10 stones for each member, the essence and the orb for the hunted alone.
static void demon_lord(int size, int killer) {
    int m;

    scene(size, 1);
    ch[M].driver = CDR_MISSIONLORD;
    memset(&hunter, 0, sizeof(hunter));
    hunter.cn = 1, hunter.ID = charID(1), hunter.count = lord_owed.count = 500, lord_owed.level = 30;
    luck[1].track[RARE_SKILLORB] = (struct luck_track){1000, 1001}; // the next roll finds an orb, with his luck and nobody else's
    kill_char(M, killer);
    expect("the hunted is paid", hunter.slain, 1);
    die_char(M, ch[M].act1, ch[M].act2);
    for (m = 1; m <= size; m++) {
        expect("a demon lord's stones for each", finds(m, T_STONE), mission_lord_stones(500));
        expect("his essence and the orb for the hunted alone", finds(m, T_SPECIAL), m == 1 ? 2 : 0);
    }
    accounted("a demon lord's body");
    hunter.cn = 0;
}

// Pulse (act.c, pulse.c) slays a weakened demon: that is help for the party, and the kill is shared like any other.
void party_help(int cn, int co) { helped[cn]++; }
int demonkind_of(int cn) { return 1; }
int can_attack(int cn, int co) { return cn != co && !party_spares(cn, co); }
int party_spares(int cn, int co) { return party_id(cn) && party_id(cn) == party_id(co); }
int char_see_char(int cn, int co) { return 1; }
int char_see_char_nolos(int cn, int co) { return 1; }
int los_can_see(int cn, int xc, int yc, int tx, int ty, int maxdist) { return 1; }
#include "lordbody.h"
int get_lifeshield_max(int cn) { return 0; }
void regen_fight(int cn, int co) {}
int create_show_effect(int type, int cn, int start, int stop, int light, int strength) { return 0; }
void create_pulse(int x, int y, int str) {}
void pulse_nobody(int cn) {}
int sound_area(int x, int y, int type) { return 0; }
void notify_char(int cn, int type, int dat1, int dat2, int dat3) {}
void set_sector(int x, int y) {}

int showhurt;
int staff_damage(int cn, int co, int dam) { return dam; }
void craft_drops(int cn, int co) {}
#include "pulse_cut.inc" // pulse_target() and pulse_damage() of src/tool.c
int act(int cn); // act.c
static void pulse(int size, int health) {
    int cn, dies = health <= PULSE_WEAK;

    scene(size, 1);
    memset(credited, 0, sizeof(credited));
    memset(helped, 0, sizeof(helped));
    ch[M].driver = QUEST_DRIVER;
    ch[M].value[0][V_HP] = 10;
    ch[M].hp = 10 * POWERSCALE * health / 100;
    carry(30, T_KEY, LOOT_FIXED);
    map[SPOT].ch = M;
    map[10 + 10 * MAXMAP].ch = 1;
    ch[1].value[0][V_PULSE] = ch[1].value[1][V_PULSE] = 100;
    ch[1].value[0][V_MANA] = 100;
    ch[1].action = AC_PULSE;
    ch[1].act1 = 100;
    act(1);
    map[SPOT].ch = map[10 + 10 * MAXMAP].ch = 0;

    expect("Pulse slays the weak only", (ch[M].flags & CF_DEAD) != 0, dies);
    expect("and that is help", helped[1], dies);
    if (!dies) return;
    expect("their life is his mana", ch[1].mana, 10 * POWERSCALE * health / 100);
    expect("he is the killer", ch[M].act1, 1);
    die_char(M, ch[M].act1, ch[M].act2);
    for (cn = 1; cn <= size; cn++) {
        expect("the quest counts it for each", credited[cn], 1);
        expect("and each has his loot", finds(cn, T_KEY), 1);
    }
    accounted("a demon slain by Pulse");
}

int main(void) {
    int size;

    setup();
    clean();
    access_as_before();
    alone();
    for (size = 2; size <= PARTY_MAX; size++) party_of(size);
    decays();
    wishes();
    bags();
    chances();
    income();
    groups();
    rare();
    for (size = 1; size <= PARTY_MAX; size++) demon_lord(size, 1), demon_lord(size, size);
    for (size = 1; size <= PARTY_MAX; size++) pulse(size, 50), pulse(size, 100);

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
