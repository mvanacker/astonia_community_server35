/*
 * Unit test for what a slain demon lord leaves: missionlord_died() of
 * src/missionlord.c together with src/essence.c and src/mission.c, all three
 * the server's own. The rest of the server is stubbed here.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "database.h"
#include "drdata.h"
#include "drvlib.h"
#include "econ.h"
#include "essence.h"
#include "item_id.h"
#include "lootshare.h"
#include "military.h"
#include "missionlord.h"
#include "tool.h"

#undef calloc // the server bans it in favour of xcalloc

#define LORD 1
#define HUNTED 2
#define THIEF 3

struct character *ch;
struct item *it;
struct map *map;
int maxchars = 4, maxitem = 200, areaID = 4, ticker = 1000;

static int failures = 0, checks = 0, items, killer_counts;
static char told[300];

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

// ----- the server around it -----

// a zeroed block per character and ID, as the real one gives
static struct {
    int cn, ID;
    char data[4096];
} block[16];

void *set_data(int cn, int ID, int size) {
    int n;

    for (n = 0; n < 16; n++) {
        if (block[n].cn == cn && block[n].ID == ID) return block[n].data;
        if (!block[n].cn) break;
    }
    if (n == 16 || size > (int)sizeof(block[n].data)) abort();
    block[n].cn = cn;
    block[n].ID = ID;
    return block[n].data;
}

void *get_data(int cn, int ID, int size) {
    return set_data(cn, ID, size);
}

int create_item(char *name) {
    int in = ++items;

    memset(it + in, 0, sizeof(*it));
    it[in].flags = IF_USED;
    snprintf(it[in].name, sizeof(it[in].name), "%s", name);
    if (!strcmp(name, "essence")) { // zones/generic/essence.itm
        it[in].ID = IID_ESSENCE;
        it[in].driver = IDR_ESSENCE;
    }
    return in;
}

int killshare_mission(int victim, int killer, int (*wants)(int cn, int victim)) {
    return killer_counts && wants(killer, victim) ? killer : 0;
}

char *bignumber(int val) {
    static char buf[20];

    snprintf(buf, sizeof(buf), "%d", val);
    return buf;
}

int log_char(int cn, int type, int dat1, char *format, ...) {
    va_list args;

    va_start(args, format);
    vsnprintf(told, sizeof(told), format, args);
    va_end(args);
    return 1;
}

void tel(const char *event, const char *format, ...) {
}
int dlog(int cn, int in, char *format, ...) {
    return 0;
}
int elog(const char *format, ...) {
    printf("FAIL error in the server log: %s\n", format);
    failures++;
    return 0;
}
void econ_gold(int cn, enum econ_source src, int amount) {
}
void stats_update(int cn, int onl, int gold) {
}
int party_id(int cn) {
    return 0;
}
void give_exp_bonus(int cn, int val) {
}
void army_promotion(int cn, int co) {
}
void loot_mark(int in, int cn, int kind, int tmp) { // the others of a party: lootshare_test.c
}

// ----- the test -----

// The first numbers of struct lord_data and struct lord_ppd in missionlord.c.
// The checks on the stones notice if they move.
static void slay(int count, int by) {
    int *dat, *ppd, n;

    memset(block, 0, sizeof(block));
    memset(ch, 0, sizeof(*ch) * maxchars);
    items = 0;
    for (n = LORD; n <= THIEF; n++) {
        ch[n].flags = CF_USED | (n == LORD ? 0 : CF_PLAYER);
        ch[n].level = 20;
        ch[n].ID = 100 + n;
        ch[n].x = ch[n].y = 10;
    }
    dat = set_data(LORD, DRD_LORDDRIVER, 1);
    dat[0] = HUNTED, dat[1] = charID(HUNTED), dat[2] = count, dat[3] = 8;
    ppd = set_data(HUNTED, DRD_LORD_PPD, 1);
    ppd[0] = count, ppd[1] = 20, ppd[2] = 8;
    killer_counts = 1;
    missionlord_died(LORD, by);
}

// how many essences the lord carries, which is what his body will hold
static int essences(void) {
    int n, in, sum = 0;

    for (n = 0; n < INVENTORYSIZE; n++) {
        if (!(in = ch[LORD].item[n]) || !essence_in(in)) continue;
        sum += essence_in(in);
        expect("it knows who carries it", it[in].carried, LORD);
        expect("in the backpack", n >= 30, 1);
        expect("and says how many", strcmp(it[in].description, "1 Demon Essence."), 0);
    }
    return sum;
}

int main(void) {
    int n, cnt;

    ch = calloc(maxchars, sizeof(*ch));
    it = calloc(maxitem, sizeof(*it));

    slay(500, HUNTED);
    expect("the lord counts as slain", !!strstr(told, "You have slain the demon lord"), 1);
    expect("after 500 demons always one", essences(), 1);
    expect("beside ten stones", items, 11);

    slay(500, THIEF);
    expect("none if somebody else slew him", essences(), 0);
    expect("and no stones", items, 0);

    srand(1);
    for (n = cnt = 0; n < 20000; n++) {
        slay(50, HUNTED);
        cnt += essences();
    }
    expect("after 50 demons one in ten", cnt > 1800 && cnt < 2200, 1);

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
