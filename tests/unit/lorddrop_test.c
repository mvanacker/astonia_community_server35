/*
 * Unit test for what a slain demon lord leaves: missionlord_died() of
 * src/missionlord.c together with src/essence.c, src/skillorb.c, src/rareluck.c
 * and src/mission.c, all the server's own. The rest of the server is stubbed here.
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
#include "hardcore.h"
#include "item_id.h"
#include "lootshare.h"
#include "military.h"
#include "mission.h"
#include "missionlord.h"
#include "rareluck.h"
#include "skillorb.h"
#include "tool.h"

#undef calloc // the server bans it in favour of xcalloc

#define LORD 1
#define HUNTED 2
#define THIEF 3

struct character *ch;
struct item *it;
struct map *map;
int new_dungeons; // off: demon lords have the skill orbs, on: the bosses of random dungeons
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

static struct rareluck_ppd luck; // the hunted's, not wiped with the rest

void *set_data(int cn, int ID, int size) {
    int n;

    if (ID == (int)DRD_RARELUCK_PPD) return cn == HUNTED ? &luck : NULL;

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

void stone_from(int in, int level) {
    (void)in, (void)level;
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
    if (!strcmp(name, "skillorb")) { // zones/generic/skillorb.itm
        it[in].ID = IID_SKILLORB;
        it[in].driver = IDR_SKILLORB;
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

int get_support_prof(int cn, int p) { return 0; }
int clan_enhance_bonus(int cn) { return 0; }

int log_char(int cn, int type, int dat1, char *format, ...) {
    va_list args;

    va_start(args, format);
    vsnprintf(told, sizeof(told), format, args);
    va_end(args);
    return 1;
}

void tel(const char *event, const char *format, ...) {
}
int trade_locked(int cn, int in) { return 0; }
int trade_refuses(int cn, int in) { return 0; }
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

static int orbs(void) {
    int n, sum = 0;

    for (n = 30; n < INVENTORYSIZE; n++) sum += skillorb_stat(ch[LORD].item[n]) != -1;
    return sum;
}

// Hardcore's 35%, for chances as small as an elite's 1 in 300
static void test_hardcore(void) {
    int num, n, got[2], hard;

    hardcore_on = 1;
    for (num = 1; num <= 4; num++) {
        for (hard = 0; hard < 2; hard++) {
            memset(&luck, 0, sizeof(luck));
            ch[HUNTED].flags = CF_USED | CF_PLAYER | (hard ? CF_HARDCORE : 0);
            for (n = got[hard] = 0; n < 300000; n++) got[hard] += rare_roll(HUNTED, RARE_ANYSLOT, num, 300);
        }
        expect("everybody's rare things", abs(got[0] - 1000 * num) <= 2, 1);
        expect("35% more for hardcore", abs(got[1] - 1350 * num) <= 2, 1);
    }
    for (n = got[1] = 0; n < 1000000; n++) got[1] += rare_dice(HUNTED, 1, 100);
    expect("with plain dice", abs(got[1] - 13500) < 700, 1);
    hardcore_on = 0;
}

// Lords of level 20 after 400 demons, for a player of level 20: on average one
// orb in so many, never twice as long without one, the first one neither
// early nor late.
static void test_orbs(void) {
    double mean = (double)LORD_ORB_PARTS / mission_lord_orb(400, 20, 20);
    int n, k, last, cnt = 0, longest = 0, first = 0, early = 1 << 30, late = 0, twice = 0, stolen = 0;

    for (n = 1, last = 0; n <= 200000; n++) {
        slay(400, HUNTED);
        if (!(k = orbs())) continue;
        twice += k > 1;
        cnt++;
        if (n - last > longest) longest = n - last;
        last = n;
    }
    expect("as many orbs as the chance says", abs(cnt - (int)(200000 / mean)) <= 2, 1);
    expect("one at most", twice, 0);
    expect("never twice the average without", longest <= (int)(2 * mean) + 1, 1);

    for (k = 0; k < 4000; k++) { // new characters
        memset(&luck, 0, sizeof(luck));
        for (n = 1; slay(400, HUNTED), !orbs(); n++);
        first += n;
        if (n < early) early = n;
        if (n > late) late = n;
    }
    expect("a new character waits as long as others on average", abs(first / 4000 - (int)mean) <= 1, 1);
    expect("at least half of it", early >= (int)(mean / 2), 1);
    expect("at most one and a half", late <= (int)(mean * 3 / 2) + 2, 1);

    new_dungeons = 1;
    for (n = cnt = 0; n < 5000; n++) slay(400, HUNTED), cnt += orbs();
    expect("no orb from a demon lord while the dungeons have them", cnt, 0);
    new_dungeons = 0;

    for (n = 0; n < 2000; n++) slay(400, THIEF), stolen += orbs();
    expect("none if somebody else slew him", stolen, 0);
}

int main(void) {
    int n, k, cnt;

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

    for (n = 0; n < 4; n++) { // each area's own stone
        static const int area[] = {4, 7, 9, 27};
        char name[20];

        areaID = area[n];
        slay(500, HUNTED);
        snprintf(name, sizeof(name), "alc_stone%d", n + 1);
        for (cnt = 0, k = 30; k < INVENTORYSIZE; k++) cnt += !strcmp(it[ch[LORD].item[k]].name, name);
        expect(name, cnt, 10);
    }
    areaID = 4;

    test_orbs();
    test_hardcore();

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
