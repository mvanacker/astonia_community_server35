/*
 * Unit test for src/gearsmith.c with the real rules: what is offered, and that
 * a weld takes exactly what was shown or nothing at all, whatever the player
 * does between seeing and confirming it. The world around it is made of stubs.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "bond.h"
#include "craft.h"
#include "craftrule.h"
#include "date.h"
#include "drdata.h"
#include "drvlib.h"
#include "essence.h"
#include "gearrule.h"
#include "gearsmith.h"
#include "item_id.h"
#include "log.h"
#include "map.h"
#include "player.h"
#include "shrine.h"
#include "skill.h"
#include "special_item.h"
#include "telemetry.h"
#include "tool.h"

static int failures = 0, checks = 0;

#define check(ok, ...)                     \
    do {                                   \
        checks++;                          \
        if (!(ok)) {                       \
            failures++;                    \
            printf("FAIL %d: ", __LINE__); \
            printf(__VA_ARGS__);           \
            printf("\n");                  \
        }                                  \
    } while (0)

// ----- the world -----

static struct character chars[4];
static struct item items[40];
struct character *ch = chars;
struct item *it = items;
int realtime = 1000000;
struct skill skill[V_MAX];

static struct shrine_ppd shrines;
static int essences, destroyed;
static char heard[2000];

int crafts_on;
static int master; // who stands there
int craft_master(int cn, int craft) { return craft == master; }

void *set_data(int cn, int ident, int size) {
    return ident == (int)DRD_RANDOMSHRINE_PPD ? &shrines : NULL;
}
int log_char(int cn, int type, int dat1, char *format, ...) {
    va_list args;

    va_start(args, format);
    vsnprintf(heard, sizeof(heard), format, args);
    va_end(args);
    return 1;
}
int trade_locked(int cn, int in) { return 0; }
int trade_refuses(int cn, int in) { return 0; }
int dlog(int cn, int in, char *format, ...) {
    return 1;
}
void tel(const char *event, const char *format, ...) {
}
void sendquestlog(int cn, int nr) {
}
void item_requirements(struct item *in) {
    in->min_level = gear_highest(in);
}
void set_item_requirements(int in) {
    item_requirements(it + in);
}
int set_item_name(int in) {
    return 1;
}
char *bignumber(int val) {
    static char buf[20];

    sprintf(buf, "%d", val);
    return buf;
}
int map_dist(int fx, int fy, int tx, int ty) {
    return abs(fx - tx) + abs(fy - ty);
}
int essence_count(int cn) {
    return essences;
}
int essence_pay(int cn, int n) {
    if (essences < n) return 0;
    essences -= n;
    return 1;
}
int remove_item_char(int in) {
    int n, cn = it[in].carried;

    for (n = 0; n < INVENTORYSIZE; n++) {
        if (ch[cn].item[n] == in) ch[cn].item[n] = 0;
    }
    it[in].carried = 0;
    return 1;
}
void destroy_item(int in) {
    it[in].flags = 0;
    destroyed++;
}
void bond_to(int cn, int in) {
    bond_item(it + in, ch[cn].sID);
}

// ----- the player -----

#define CN 1
#define RINGS (IF_WNLRING | IF_WNRRING)

static int serials;

static int put(int in, int slot, unsigned long long flags, int plus, int s1, int s2) {
    struct item *i = it + in;

    memset(i, 0, sizeof(*i));
    i->flags = IF_USED | IF_TAKE | flags;
    i->serial = ++serials;
    i->carried = CN;
    strcpy(i->name, "Ring");
    i->mod_index[0] = s1, i->mod_value[0] = plus;
    if (s2) i->mod_index[1] = s2, i->mod_value[1] = plus;
    i->quality = i->complexity = 1000;
    ch[CN].item[slot] = in;
    return in;
}

static const char *tell(const char *words) {
    static char reply[800];
    char line[200];

    reply[0] = 0;
    snprintf(line, sizeof(line), "Tester says: \"%s\"", words);
    if (!gearsmith_hears(CN, line, reply, sizeof(reply))) return "(silence)";
    check(!strchr(reply, '"'), "quotes can't be said: %s", reply);
    return reply;
}

static const char *command(const char *words) {
    heard[0] = 0;
    gearsmith_command(CN, words);
    return heard;
}

static void start(void) {
    memset(chars, 0, sizeof(chars));
    memset(items, 0, sizeof(items));
    memset(&shrines, 0, sizeof(shrines));
    ch[CN].flags = CF_USED | CF_PLAYER;
    ch[CN].player = 3;
    ch[CN].sID = 7;
    ch[CN].serial = ++serials;
    ch[CN].x = ch[CN].y = 100;
    put(1, 30, RINGS, 10, V_ATTACK, 0);
    put(2, 31, RINGS, 10, V_PARRY, V_IMMUNITY);
    essences = 5;
    destroyed = 0;
}

static int untouched(void) {
    return ch[CN].item[30] == 1 && ch[CN].item[31] == 2 && essences == 5 && !destroyed && !it[1].mod_value[1] && !(it[1].flags & IF_BONDACCOUNT) && it[1].quality == 1000;
}

#define has(text, words) (strstr(text, words) != NULL)

static void test_smith(void) {
    const char *t;

    start();
    check(has(tell("hello"), "(silence)") && has(tell("welding is fun"), "(silence)"), "he doesn't answer everything");
    t = tell("weld");
    check(has(t, "weld Parry") && !has(t, "weld Immunity"), "offers what fits: %s", t);
    t = tell("confirm weld");
    check(has(t, "Tell me first") && untouched(), "nothing without an offer: %s", t);
    t = tell("weld parry");
    check(has(t, "Attack +10, Parry +10") && has(t, "level 10") && has(t, "5 Demon Essences, you have 5") && has(t, "confirm weld"), "the result beforehand: %s", t);
    check(untouched(), "showing changes nothing");
    t = tell("confirm unbind");
    check(has(t, "Tell me first") && has(tell("confirm weld"), "Tell me first") && untouched(), "the wrong word calls it off");
    tell("weld parry");
    t = tell("confirm weld");
    check(has(t, "It is done") && has(t, "Attack +10, Parry +10"), "done: %s", t);
    check(ch[CN].item[30] == 1 && !ch[CN].item[31] && destroyed == 1 && !essences, "donor and essence are gone");
    check((it[1].flags & IF_BONDACCOUNT) && it[1].bond_account == 7 && it[1].quality == 1500, "bound, worth what went in");
    put(3, 31, RINGS, 10, V_PARRY, 0);
    essences = 5;
    check(has(tell("confirm weld"), "Tell me first") && essences == 5, "once only");

    t = tell("weld nonsense");
    check(has(t, "no stat I know"), "unknown stat: %s", t);
    t = tell("weld parry");
    check(has(t, "has that stat already") && has(tell("confirm weld"), "Tell me first"), "refused: %s", t);
}

// whatever happens between seeing it and confirming it
static void test_between(void) {
    static const char *what[] = {"items swapped", "donor replaced by one just like it", "donor put away", "donor improved", "donor damaged", "essence spent", "too late", "another character with the same player number", "logged in again", "bound to another meanwhile"};
    const char *t;
    int n;

    for (n = 0; n < (int)ARRAYSIZE(what); n++) {
        int spent = 5, gone = 0;

        start();
        tell("weld parry");
        switch (n) {
        case 0:
            ch[CN].item[30] = 2, ch[CN].item[31] = 1;
            break;
        case 1:
            put(3, 31, RINGS, 10, V_PARRY, V_IMMUNITY);
            break;
        case 2:
            ch[CN].item[31] = 0, ch[CN].item[40] = 2;
            break;
        case 3:
            it[2].mod_value[0] = it[2].mod_value[1] = 11;
            break;
        case 4:
            it[2].quality -= 10;
            break;
        case 5:
            essences = spent = 4;
            break;
        case 6:
            realtime += GEARSMITH_TIME + 1;
            break;
        case 7:
        case 8:
            ch[CN].serial = ++serials;
            break;
        case 9:
            bond_item(it + 1, 8);
            break;
        }
        t = tell("confirm weld");
        check(!has(t, "It is done") && essences == spent && destroyed == gone && !it[1].mod_value[1] && it[2].flags, "%s: %s", what[n], t);
    }

    // sent to the client meanwhile, which isn't a change
    start();
    it[1].flags |= IF_FORCEUPDATE;
    tell("weld parry");
    it[1].flags &= ~IF_FORCEUPDATE;
    check(has(tell("confirm weld"), "It is done"), "the item was only sent to the client");
}

static void test_unbind(void) {
    const char *t;

    start();
    check(has(tell("unbind"), "isn't bound"), "not bound");
    bond_item(it + 1, 7);
    t = tell("unbind");
    check(has(t, "Attack +7") && has(t, "2 Demon Essences") && it[1].mod_value[0] == 10, "shown: %s", t);
    check(has(tell("confirm weld"), "Tell me first") && it[1].mod_value[0] == 10, "the wrong word");
    tell("unbind");
    t = tell("confirm unbind");
    check(has(t, "It is done") && it[1].mod_value[0] == 7 && !(it[1].flags & IF_BONDACCOUNT) && essences == 3 && ch[CN].item[31] == 2, "unbound: %s", t);

    start();
    bond_item(it + 1, 7);
    essences = 1;
    tell("unbind");
    check(has(tell("confirm unbind"), "you have 1") && it[1].mod_value[0] == 10 && (it[1].flags & IF_BONDACCOUNT), "not enough essence");
}

static void test_shrine(void) {
    unsigned char users[IT_DR_SIZE];
    const char *t;
    int n;
    struct item *stone = it + 20;

    start();
    put(1, 30, IF_WNEARRINGS, 10, V_ATTACK, 0);
    stone->flags = IF_USED, stone->serial = ++serials, stone->x = stone->y = 101;

    check(has(command(" parry"), "Touch a shrine"), "not without a shrine");
    gearsmith_shrine(CN, 20, 77);
    check(has(heard, "/\260c4weld Parry"), "the shrine tells how: %s", heard);
    t = command(" parry");
    check(has(t, "Attack +10, Parry +10") && has(t, "/\260c4weld confirm"), "any slot: %s", t);
    check(has(tell("confirm weld"), "Tell me first") && !destroyed, "the smith doesn't do what was offered by a shrine");

    gearsmith_shrine(CN, 20, 77);
    command(" parry");
    ch[CN].x += 10;
    check(has(command(" confirm"), "Touch a shrine") && !destroyed, "walked away");
    ch[CN].x -= 10;
    gearsmith_shrine(CN, 20, 77);
    command(" parry");
    stone->serial = ++serials; // the dungeon was rebuilt
    check(has(command(" confirm"), "Touch a shrine") && !destroyed, "it is another one now");

    gearsmith_shrine(CN, 20, 77);
    check(!shrines.used[2], "asking doesn't use it up");
    command(" parry");
    t = command(" confirm");
    check(has(t, "It is done") && destroyed == 1 && !essences && shrines.used[2] == 1u << (77 - 64), "welded, and the shrine is used up: %s", t);

    // a second try at the same shrine: the server's shrine_check() stops it, and so does the weld itself
    start();
    stone->flags = IF_USED, stone->serial = ++serials, stone->x = stone->y = 101;
    gearsmith_shrine(CN, 20, 77);
    command(" parry");
    shrines.used[2] = 1u << (77 - 64);
    check(has(command(" confirm"), "only work once") && untouched(), "used in between");

    // in the new dungeons each shrine remembers who has used it
    for (n = 0; n < 3; n++) {
        start();
        ch[CN].ID = 700 + n / 2;
        stone->flags = IF_USED, stone->serial = ++serials, stone->x = stone->y = 101;
        if (n) memcpy(stone->drdata, users, sizeof(users));
        gearsmith_shrine(CN, 20, GEARSMITH_HERE);
        command(" parry");
        t = command(" confirm");
        memcpy(users, stone->drdata, sizeof(users));
        if (n == 1) check(has(t, "only work once") && untouched(), "the second weld of the same player: %s", t);
        else check(has(t, "It is done") && gearsmith_shrine_used(20, ch[CN].ID), "player %d: %s", ch[CN].ID, t);
    }
    check(!gearsmith_shrine_used(20, 702) && !(shrines.used[2] >> (GEARSMITH_HERE - 64) & 1), "nobody else, and not in his save");
}

// beside a master of the crafts (docs/crafts.md)
static void test_master(void) {
    const char *t;

    start();
    crafts_on = 1;
    check(has(command(" parry"), "Touch a shrine") && untouched(), "nobody is there");
    master = CRAFT_ENHANCER;
    check(has(command(" parry"), "Touch a shrine") && untouched(), "no smith");
    master = CRAFT_SMITH;
    t = command(" parry");
    check(has(t, "4 Demon Essences, you have 5") && has(t, "/\260c4weld confirm"), "a smith needs less: %s", t);
    master = CRAFT_NONE;
    check(has(command(" confirm"), "Touch a shrine") && untouched(), "he has left");
    master = CRAFT_SMITH;
    check(has(command(" confirm"), "Tell me first") && untouched(), "and came back");
    command(" parry");
    t = tell("confirm weld");
    check(has(t, "Tell me first") && untouched(), "the smith in Aston doesn't do it for that price: %s", t);
    check(has(tell("weld parry"), "5 Demon Essences"), "his price is the normal one");
    check(has(command(" confirm"), "Tell me first") && untouched(), "and his offer isn't the master's");
    command(" parry");
    t = command(" confirm");
    check(has(t, "It is done") && essences == 1 && destroyed == 1, "welded in the field: %s", t);

    start();
    bond_item(it + 1, 7);
    master = CRAFT_SMITH;
    heard[0] = 0;
    check(gearsmith_unbind(CN, "") && has(heard, "master enhancer first"), "a smith can't unbind: %s", heard);
    master = CRAFT_ENHANCER;
    heard[0] = 0;
    gearsmith_unbind(CN, "");
    check(has(heard, "Attack +8") && has(heard, "/\260c4unbind confirm"), "15%% instead of 25%%: %s", heard);
    check(has(tell("confirm unbind"), "Tell me first") && it[1].mod_value[0] == 10, "not at the smith's");
    gearsmith_unbind(CN, "");
    gearsmith_unbind(CN, " confirm");
    check(it[1].mod_value[0] == 8 && !(it[1].flags & IF_BONDACCOUNT) && essences == 3, "unbound");

    // at a shrine with a smith, who leaves before it is done
    start();
    it[20].flags = IF_USED, it[20].serial = ++serials, it[20].x = it[20].y = 101;
    master = CRAFT_SMITH;
    gearsmith_shrine(CN, 20, 77);
    check(has(command(" parry"), "4 Demon Essences"), "cheaper there too");
    master = CRAFT_NONE;
    check(has(command(" confirm"), "another one now") && untouched(), "the price is never another than the one shown");

    crafts_on = 0;
    check(!gearsmith_unbind(CN, ""), "no such command without the crafts");
}

static void test_orb(void) {
    start();
    check(!gearsmith_orb_shrine(CN, 12), "no orb");
    put(5, 45, IF_USE, 0, 0, 0);
    it[5].driver = IDR_ENCHANTITEM;
    check(gearsmith_orb_shrine(CN, 12) && it[5].quality == 1000 + shrine_orb_strength(12) && it[5].value == it[5].quality * 10, "from the backpack");
    ch[CN].item[45] = 0, ch[CN].citem = 5;
    check(gearsmith_orb_shrine(CN, 46) && it[5].quality == 1000 + shrine_orb_strength(12) + shrine_orb_strength(46), "from the cursor");
}

int main(void) {
    int n;

    for (n = 0; n < V_MAX; n++) sprintf(skill[n].name, "Stat%d", n);
    strcpy(skill[V_ATTACK].name, "Attack");
    strcpy(skill[V_PARRY].name, "Parry");
    strcpy(skill[V_IMMUNITY].name, "Immunity");

    test_smith();
    test_between();
    test_unbind();
    test_shrine();
    test_master();
    test_orb();
    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
