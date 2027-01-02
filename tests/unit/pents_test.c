/*
 * Dense pents (docs/pentagram_quest.md) in the real server: everything the
 * Makefile links, except the network and the database, on an empty map with
 * the demons of all three areas (zones/99). What a group carries, how its
 * demons find their way with their real driver (runtime/generic/pents.dll),
 * and the step a fireball caster makes to the side for a clear line
 * (drvlib.c). Built by tests/unit/pents_test.sh, needs a finished `make`.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

// pents.c is a library with static functions: this program has its own copy.
// Its entry points have the same names in every library, so not these.
#define driver pents_driver
#define ch_driver pents_ch_driver
#define it_driver pents_it_driver
#define ch_died_driver pents_ch_died_driver
#define ch_respawn_driver pents_ch_respawn_driver
#include "../../src/pents.c"
#undef driver
#undef ch_driver
#undef it_driver
#undef ch_died_driver
#undef ch_respawn_driver

#include "database.h"
#include "effect.h"
#include "killshare.h"
#include "los.h"
#include "mem.h"
#include "notify.h"
#include "path.h"
#include "sector.h"
#include "timer.h"
#include "quiet.h"

extern int maxchars, maxitem, maxeffect;
extern int dlight;
void tick_char(void);
int init_container(void);
int init_prof(void);

static int failures, checks;
static const char *where = "";

static void check(int ok, const char *what) {
    checks++;
    if (ok) return;
    failures++;
    printf("FAIL %s: %s\n", where, what);
}

static int gear_told, item_told;
void __wrap_tel(const char *event, const char *format, ...) {
    if (strcmp(event, "pentitem")) return;
    if (strstr(format, "gear=1")) gear_told++;
    else item_told++;
}

// ----- parties: the real ones need a database -----
static int party_of[4096], fought[4096]; // by character: his party, and the tick of his last blow

int __wrap_party_id(int cn) {
    return cn > 0 && cn < (int)ARRAYSIZE(party_of) ? party_of[cn] : 0;
}

int __wrap_party_fighting(int ID, int x, int y, int who[PARTY_MAX]) {
    int cn, cnt = 0;

    for (cn = getfirst_char(); cn && cnt < PARTY_MAX; cn = getnext_char(cn))
        if ((ch[cn].flags & CF_PLAYER) && party_of[cn] == ID && ticker - fought[cn] <= PARTY_FIGHT_SECONDS * TICKS && killshare_place_near(x, y, cn)) who[cnt++] = cn;
    return cnt;
}

// ----- the world -----

static int way[8][2], ways, on_way; // where the player walks to, one after the other

int __real_char_driver(int nr, int type, int cn, int ret, int lastact);
int __wrap_char_driver(int nr, int type, int cn, int ret, int lastact) {
    if (type != CDT_DRIVER || !(ch[cn].flags & CF_PLAYER)) return __real_char_driver(nr, type, cn, ret, lastact);

    if (on_way < ways && ch[cn].x == way[on_way][0] && ch[cn].y == way[on_way][1]) on_way++;
    if (on_way < ways && move_driver(cn, way[on_way][0], way[on_way][1], 0)) return 1;
    return do_idle(cn, 4);
}

static void tick(int n) {
    while (n-- > 0) {
        ticker++;
        dlight = 255;
        tick_timer();
        tick_char();
        tick_effect();
    }
}

static int spawn(const char *name, int x, int y, unsigned long long flags) {
    static int serial = 1000;
    int cn = alloc_char(), v;

    ch[cn].flags = CF_USED | CF_ALIVE | flags;
    ch[cn].serial = serial++;
    ch[cn].ID = serial;
    ch[cn].group = serial;
    ch[cn].level = 20;
    ch[cn].speed_mode = SM_NORMAL;
    snprintf(ch[cn].name, sizeof(ch[cn].name), "%s", name);
    ch[cn].dir = DX_RIGHTDOWN;
    for (v = V_WIS; v <= V_STR; v++) ch[cn].value[1][v] = 20;
    ch[cn].value[1][V_HP] = 30000;
    ch[cn].value[1][V_MANA] = ch[cn].value[1][V_ENDURANCE] = 100;
    update_char(cn);
    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
    ch[cn].mana = ch[cn].value[0][V_MANA] * POWERSCALE;
    ch[cn].endurance = ch[cn].value[0][V_ENDURANCE] * POWERSCALE;
    ch[cn].regen_ticker = ticker;
    if (!drop_char(cn, x, y, 0)) {
        printf("FAIL no room for %s at %d,%d\n", name, x, y);
        exit(1);
    }
    ch[cn].tmpx = x;
    ch[cn].tmpy = y;
    return cn;
}

static void block(int x, int y, unsigned long long flags) {
    map[x + y * MAXMAP].flags |= flags;
    reset_los(x, y);
}

static void begin(const char *name) {
    int n, next, x, y;

    where = name;
    ways = on_way = 0;
    for (n = getfirst_char(); n; n = next) {
        next = getnext_char(n);
        remove_destroy_char(n);
    }
    for (y = 0; y < MAXMAP; y++) {
        for (x = 0; x < MAXMAP; x++) {
            if (!map[x + y * MAXMAP].flags && !map[x + y * MAXMAP].it) continue;
            if ((n = map[x + y * MAXMAP].it)) {
                remove_item_map(n);
                destroy_item(n);
            }
            map[x + y * MAXMAP].flags = 0;
            if (x > 1 && y > 1 && x < MAXMAP - 2 && y < MAXMAP - 2) reset_los(x, y);
        }
    }
    areaID = 4;
    pents_dense = 1;
    tick(TICKS);
}

static int pentagram(int x, int y, int level) {
    int in = create_item("pentlvl1c");

    it[in].drdata[0] = level;
    if (!in || !set_item_map(in, x, y)) {
        printf("FAIL no pentagram at %d,%d\n", x, y);
        exit(1);
    }
    return in;
}

// ----- the step to the side for a clear line -----

static int stepx, stepy;

// What a fireball caster at 100,100 does about an enemy on the other side of
// a pillar. The direction of the step is in stepx, stepy.
static void beside_pillar(int cn, int co) {
    fight_driver_add_enemy(cn, co, 1, 1);
    fight_driver_update(cn);
    ch[co].regen_ticker = ticker;
    if (!fight_driver_attack_visible(cn, 0) || ch[cn].action != AC_WALK) stepx = stepy = 0;
    else {
        stepx = ch[cn].tox - ch[cn].x;
        stepy = ch[cn].toy - ch[cn].y;
    }
}

static int mage_at(int x, int y) {
    int cn = spawn("Mage", x, y, 0);

    ch[cn].value[1][V_FIRE] = 100;
    update_char(cn);
    return cn;
}

static void side_step(void) {
    int cn, co, n;

    begin("a pillar in the line of fire, enemy in the north");
    cn = mage_at(100, 100);
    co = spawn("Enemy", 100, 90, 0);
    block(100, 98, MF_MOVEBLOCK);
    beside_pillar(cn, co);
    check(stepx == 1 && !stepy, "a step to the right");

    begin("the same in an area with a wall around it, as the pentagrams have");
    cn = mage_at(100, 100);
    co = spawn("Enemy", 100, 90, 0);
    block(100, 98, MF_MOVEBLOCK);
    for (n = 0; n < MAXMAP; n++) {
        map[n].flags |= MF_MOVEBLOCK;
        map[n + MAXMAP].flags |= MF_MOVEBLOCK;
    }
    beside_pillar(cn, co);
    check(stepx == 1 && !stepy, "a step to the right");

    // fire flies over a railing, but nobody can step on it
    begin("a railing on the right");
    cn = mage_at(100, 100);
    co = spawn("Enemy", 100, 90, 0);
    block(100, 98, MF_MOVEBLOCK);
    block(101, 100, MF_MOVEBLOCK | MF_FIRETHRU);
    beside_pillar(cn, co);
    check(stepx == -1 && !stepy, "a step to the left");

    begin("a railing below, enemy in the east");
    cn = mage_at(100, 100);
    co = spawn("Enemy", 110, 100, 0);
    block(102, 100, MF_MOVEBLOCK);
    block(100, 101, MF_MOVEBLOCK | MF_FIRETHRU);
    beside_pillar(cn, co);
    check(!stepx && stepy == -1, "a step up");

    begin("railings on both sides");
    cn = mage_at(100, 100);
    co = spawn("Enemy", 100, 90, 0);
    block(100, 98, MF_MOVEBLOCK);
    block(101, 100, MF_MOVEBLOCK | MF_FIRETHRU);
    block(99, 100, MF_MOVEBLOCK | MF_FIRETHRU);
    beside_pillar(cn, co);
    check(stepx || stepy, "he does something else");
}

// ----- what they carry -----

static int stone[4], gear[3];

static int is_one_of(int in, const int *list, int cnt) {
    int n;

    for (n = 0; n < cnt; n++)
        if (it[in].ID == it[list[n]].ID) return 1;
    return 0;
}

// not one of 3.5's rings, earrings, belts, amulets and boots
static int other_slot(int in) {
    return (it[in].flags & (IF_WNHEAD | IF_WNARMS | IF_WNLHAND | IF_WNRHAND | IF_WNBODY | IF_WNLEGS)) && !(it[in].flags & (IF_WNRRING | IF_WNLRING));
}

static int worn_at(int in) {
    return (it[in].flags & IF_WEAR) != 0;
}

static int mod(int in, int v) {
    int n;

    for (n = 0; n < MAXMOD; n++)
        if (it[in].mod_index[n] == v) return it[in].mod_value[n];
    return 0;
}

static struct drops {
    int demons, stones, magic, other, gear, potions, by_others;
} got;

// calls n groups and counts what they carry
static void call_groups(int in, int level, int groups) {
    int n, m, slot, co, item;

    memset(&got, 0, sizeof(got));
    while (groups-- > 0) {
        pent_call(in, level, NULL, DENSE_RESERVE);
        for (n = 0; n < DEMONKIND_GROUP; n++) {
            if (!(co = pent_demon(in, n))) continue;
            got.demons++;
            for (slot = 30, m = 0; slot < INVENTORYSIZE; slot++) {
                if (!(item = ch[co].item[slot])) continue;
                m++;
                if (is_one_of(item, stone, 4)) got.stones++;
                else if (is_one_of(item, gear, 3)) got.gear++;
                else if (it[item].ID == IID_GENERIC_SPECIAL) {
                    got.magic++;
                    if (other_slot(item)) got.other++;
                } else got.potions++;
            }
            if (n && m) got.by_others++;
            remove_destroy_char(co);
        }
    }
}

static int between(int value, int low, int high) {
    return value >= low && value <= high;
}

static int empty_pack(int co) {
    int n, in, cnt = 0;

    for (n = 30; n < INVENTORYSIZE; n++) {
        if (!(in = ch[co].item[n])) continue;
        remove_item_char(in);
        destroy_item(in);
        cnt++;
    }
    return cnt;
}

// a piece, without waiting for the 1 in DENSE_GEAR
static int pent_gear(int level) {
    int in;

    while (!(in = demonkind_armor(level)));
    return in;
}

static void drops(void) {
    static const char *const piece[] = {"sleeves", "leggings", "helmet", "armor", "bracelet", "trousers", "hat", "vest", "earrings", "boots"};
    static const char *const weapon[] = {"sword", "twohanded", "dagger", "staff"}, *const metal[] = {"sleeves", "leggings", "helmet", "armor"};
    static const int levels[] = {7, 9, 10, 38, 39, 66, 70, 71, 102, 118}, sets[] = {1, 1, 1, 1, 2, 2, 2, 3, 3, 3}, tiers[] = {1, 1, 2, 6, 6, 10, 10, 10, 10, 10};
    char name[200];
    int in, co, n, m, k, item, set, seen, value, ok, replaced, other, tries;

    begin("demon armor");
    for (set = 1; set <= 3; set++) {
        for (n = 0; n < ARRAYSIZE(piece); n++) {
            snprintf(name, sizeof(name), "demon_%s%d", piece[n], set);
            item = create_item(name);
            check(item && worn_at(item) && (it[item].flags & IF_NOENHANCE) && it[item].ID != IID_GENERIC_SPECIAL, name);
            if (item) destroy_item(item);
        }
        snprintf(name, sizeof(name), "demon_armor%d", set);
        gear[set - 1] = create_item(name);
        snprintf(name, sizeof(name), "alc_stone%d", set);
        stone[set - 1] = create_item(name);
    }
    stone[3] = create_item("alc_stone4");
    for (n = 0; n < ARRAYSIZE(levels); n++) {
        for (k = seen = 0, ok = 1; k < 400; k++) {
            item = pent_gear(levels[n]);
            if (!item || it[item].ID != it[gear[sets[n] - 1]].ID) ok = 0;
            for (m = 0; item && m < 12; m++)
                if (worn_at(item) && (it[item].flags & (IF_WNHEAD << m))) seen |= 1 << m;
            if (item) destroy_item(item);
        }
        snprintf(name, sizeof(name), "a level %d demon carries set %d", levels[n], sets[n]);
        check(ok, name);
        for (m = k = 0; m < 12; m++) k += (seen >> m) & 1;
        check(k >= 6, "all its places on the body, head to feet");
    }

    begin("any slot");
    co = spawn("Demon", 100, 100, 0);
    for (n = 0; n < ARRAYSIZE(levels); n++) {
        ch[co].level = levels[n];
        check(demonkind_tier(levels[n]) == tiers[n], "tier by level");
        for (replaced = other = seen = tries = 0, ok = 1; tries < 2000; tries++) {
            item = ch[co].item[30] = create_special_item_any(1, 10000, 50);
            if (!item) break;
            it[item].carried = co;
            k = it[item].serial;
            pent_loot(co);
            item = ch[co].item[30];
            if (it[item].carried != co || it[item].ID != IID_GENERIC_SPECIAL || !worn_at(item)) ok = 0;
            if (it[item].serial != k) {
                replaced++;
                other += other_slot(item);
                for (m = 0; m < 4; m++) {
                    snprintf(name, sizeof(name), "%s%dq3", weapon[m], tiers[n]);
                    in = create_item(name);
                    if (mod(item, V_WEAPON) && mod(item, V_WEAPON) == mod(in, V_WEAPON)) seen |= 1;
                    destroy_item(in);
                    snprintf(name, sizeof(name), "%s%dq3", metal[m], tiers[n]);
                    in = create_item(name);
                    if (mod(item, V_ARMOR) && mod(item, V_ARMOR) == mod(in, V_ARMOR)) seen |= 2;
                    destroy_item(in);
                }
            }
            empty_pack(co);
        }
        check(tries == 2000 && ok, "every one is a magic item to wear, in his pack");
        snprintf(name, sizeof(name), "level %d: 1 in 4 is a new one (%d of 2000)", levels[n], replaced);
        check(between(replaced, 420, 580), name);
        snprintf(name, sizeof(name), "level %d: 14 in 21 of them for another place than 3.5's (%d of %d)", levels[n], other, replaced);
        check(between(other * 100, replaced * 56, replaced * 77), name);
        snprintf(name, sizeof(name), "level %d: weapons and armor of tier %d", levels[n], tiers[n]);
        check(seen == 3, name);
    }

    begin("how often");
    co = spawn("Demon", 100, 100, 0);
    ch[co].level = 50;
    gear_told = item_told = value = 0;
    for (n = 0; n < 400000; n++) {
        pent_loot(co);
        if (ch[co].item[30]) value += empty_pack(co);
    }
    snprintf(name, sizeof(name), "demon armor 1 in 2,000 (%d of 400,000 groups)", value);
    check(between(value, 150, 250), name);
    check(gear_told == value && !item_told, "every piece is in the telemetry");
    remove_destroy_char(co);

    in = pentagram(100, 100, 1);
    call_groups(in, 5, 6000);
    snprintf(name, sizeof(name), "6,000 groups are 2.95 demons each (%d)", got.demons);
    check(between(got.demons, 17200, 18200), name);
    check(!got.by_others, "only the first of a group carries anything");
    snprintf(name, sizeof(name), "stones 7%% (%d), magic items 1 in 50 with potions (%d and %d), %d for another place", got.stones, got.magic, got.potions, got.other);
    check(between(got.stones, 340, 500) && between(got.magic + got.potions, 80, 165) && got.magic, name);

    pents_dense = 0;
    call_groups(in, 5, 6000);
    snprintf(name, sizeof(name), "the same number with /pents old: %d demons, %d stones, %d magic items, %d potions, %d demon armor", got.demons, got.stones, got.magic, got.potions, got.gear);
    check(got.demons == 6000 && between(got.stones, 340, 500) && between(got.magic + got.potions, 80, 165) && !got.other && !got.gear, name);
}

// Hell: every demon and boss is of his level, carries Hell's stones only, and fights with fire and ice.
static void hell(void) {
    char name[120];
    int nr, co, in, n, stones = 0, ok = 1;

    begin("Hell");
    areaID = HELL_AREA;
    for (nr = 98; nr <= 113; nr++) {
        snprintf(name, sizeof(name), "penter%d", nr);
        co = create_char(name, 0);
        if (!co || ch[co].level != nr + PENTER_LEVEL || ch[co].class != 290 + nr || ch[co].sprite != HELL_DEMON_SPRITE || !ch[co].value[1][V_FIRE] || !ch[co].value[1][V_FREEZE] || !ch[co].value[1][V_FLASH]) {
            printf("    %s is level %d\n", name, ch[co].level);
            ok = 0;
        }
        if (co) destroy_char(co);
    }
    check(ok, "sixteen demons of level 103 to 118, each of his own class");

    // what tools/builds/demons.py reckons with zones/27/hell_strength.itm: change them together
    for (nr = 98, ok = 1; nr <= 113; nr += 15) {
        static const int model[2][5] = {{1091, 1082, 377, 327, 247}, {1304, 1295, 448, 378, 283}};
        const int *want = model[nr == 113];

        snprintf(name, sizeof(name), "penter%d", nr);
        co = create_char(name, 0);
        update_char(co);
        if (ch[co].value[0][V_OFFENSE] != want[0] || ch[co].value[0][V_DEFENSE] != want[1] || ch[co].value[0][V_IMMUNITY] != want[2] || ch[co].value[0][V_FIRE] != want[3] || ch[co].value[0][V_FREEZE] != want[4]) {
            printf("    %s: offense %d, defense %d, Immunity %d, Fire %d, Freeze %d\n", name, ch[co].value[0][V_OFFENSE], ch[co].value[0][V_DEFENSE], ch[co].value[0][V_IMMUNITY], ch[co].value[0][V_FIRE], ch[co].value[0][V_FREEZE]);
            ok = 0;
        }
        n = ch[co].value[0][V_IMMUNITY];
        ch[co].flags |= CF_PLAYER;
        update_char(co);
        if (ch[co].value[0][V_IMMUNITY] >= n) ok = 0;
        ch[co].flags &= ~CF_PLAYER;
        destroy_char(co);
    }
    check(ok, "as strong as hell_strength.itm says, which no player could use");

    for (nr = 99, ok = 1; nr <= 113; nr += 2) {
        snprintf(name, sizeof(name), "penter_boss%d", nr);
        co = create_char(name, 0);
        if (!co || !drop_char(co, 100, 100, 0) || ch[co].level != nr + PENTER_LEVEL || ch[co].class != HELLBOSS_CLASS + (nr - 99) / 2) ok = 0;
        update_char(co);
        n = ch[co].value[1][V_HP];
        penter_kind(co);
        if (demonkind_of(co) != DEMONKIND_BIG || ch[co].value[1][V_HP] < n * 4 || ch[co].hp != ch[co].value[0][V_HP] * POWERSCALE) ok = 0;
        for (n = 30; n < INVENTORYSIZE; n++) stones += ch[co].item[n] && it[ch[co].item[n]].ID == it[stone[3]].ID;
        remove_destroy_char(co);
    }
    check(ok, "eight bosses, big ones with three times their health");
    check(stones >= 7, "who carry a stone each");

    in = pentagram(100, 100, 56);
    check(!strcmp(it[stone[3]].name, "Hell Stone"), "Hell's stone");
    call_groups(in, 56, 6000);
    snprintf(name, sizeof(name), "stones 13%% (%d)", got.stones);
    check(between(got.stones, 680, 880), name);
}

// ----- finding their way -----

static int member[DEMONKIND_GROUP], demons;

static void call_kinds(int in, int nr, int k1, int k2, int k3) {
    const int kind[3] = {k1, k2, k3};
    int n, co;

    // lit and not solved yet: it calls nobody else, who would only stand in the way
    it[in].drdata[1] = solve_ser;
    it[in].drdata[4] = areaser[it[in].drdata[0]];

    for (n = demons = 0; n < 3; n++) {
        if (kind[n] == DEMONKIND_NONE) continue;
        if (!(co = pent_spawn(in, nr, kind[n], demons))) {
            check(0, "there is room for the group");
            return;
        }
        member[demons++] = co;
    }
    demonkind_mates(member, demons);
}

static int walled; // times a demon stood in a wall

// Ticks until so many of them stood beside the player, -1: not in time.
static int beside(int cn, int many, int limit) {
    int n, t, there = 0, cnt;

    for (t = 1; t <= limit; t++) {
        tick(1);
        ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
        for (n = 0; n < demons; n++) {
            if (map[ch[member[n]].x + ch[member[n]].y * MAXMAP].flags & MF_MOVEBLOCK) walled++;
            if (abs(ch[member[n]].x - ch[cn].x) + abs(ch[member[n]].y - ch[cn].y) == 1) there |= 1 << n;
        }
        for (n = cnt = 0; n < demons; n++) cnt += (there >> n) & 1;
        if (cnt >= many) return t;
    }
    for (n = 0; n < demons; n++) printf("FAIL %s: demon %d is at %d,%d, the player at %d,%d\n", where, n, ch[member[n]].x, ch[member[n]].y, ch[cn].x, ch[cn].y);
    return -1;
}

static void walk_way(int cn, int limit) {
    while (on_way < ways && limit-- > 0) {
        tick(1);
        ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
    }
    if (on_way != ways) printf("FAIL %s: he is at %d,%d\n", where, ch[cn].x, ch[cn].y);
    check(on_way == ways, "the player got to where he went");
}

// A demon attacks whoever comes within 10 tiles of its place (startdist 20)
// and follows up to 20 tiles from there (stopdist 40).
static void find_the_way(void) {
    int cn, in, door, n, t;
    char text[120];

    walled = 0;
    begin("three small ones, round a fence they see him over");
    in = pentagram(32, 100, 5);
    for (n = 90; n <= 110; n++) block(35, n, MF_MOVEBLOCK);
    cn = spawn("Player", 39, 100, CF_PLAYER | CF_WARRIOR);
    call_kinds(in, 15, DEMONKIND_SMALL, DEMONKIND_SMALL, DEMONKIND_SMALL);
    t = beside(cn, demons, 20 * TICKS);
    snprintf(text, sizeof(text), "all beside him in 20 seconds (%d ticks)", t);
    check(t > 0, text);

    begin("three small ones, after him round the corner of a wall");
    in = pentagram(27, 96, 5);
    for (n = 90; n <= 130; n++) block(35, n, MF_MOVEBLOCK | MF_SIGHTBLOCK);
    cn = spawn("Player", 33, 91, CF_PLAYER | CF_WARRIOR);
    call_kinds(in, 15, DEMONKIND_SMALL, DEMONKIND_SMALL, DEMONKIND_SMALL);
    way[0][0] = 34, way[0][1] = 89;
    way[1][0] = 36, way[1][1] = 89;
    way[2][0] = 40, way[2][1] = 100;
    ways = 3;
    walk_way(cn, 30 * TICKS);
    t = beside(cn, demons, 10 * TICKS);
    snprintf(text, sizeof(text), "all beside him behind the wall (%d ticks after he stopped)", t);
    check(t > 0, text);

    begin("three small ones, through the door he shut behind him");
    in = pentagram(26, 100, 5);
    for (n = 1; n < MAXMAP - 1; n++)
        if (n != 100) block(35, n, MF_MOVEBLOCK | MF_SIGHTBLOCK);
    door = create_item("grave_large_door_ds");
    check(door && set_item_map(door, 35, 100), "there is a door");
    map[35 + 100 * MAXMAP].flags |= MF_DOOR;
    reset_los(35, 100);
    cn = spawn("Player", 34, 100, CF_PLAYER | CF_WARRIOR);
    call_kinds(in, 15, DEMONKIND_SMALL, DEMONKIND_SMALL, DEMONKIND_SMALL);
    way[0][0] = 37, way[0][1] = 100;
    ways = 1;
    walk_way(cn, 10 * TICKS);
    check(it[door].drdata[0], "he opened it");
    item_driver(IDR_DOOR, door, cn); // they saw him beyond it; those who only see him reach it lose him, as all of 3.5's monsters do
    for (n = t = 0; n < demons; n++) t += ch[member[n]].x < 35;
    check(!it[door].drdata[0] && t == demons, "it is shut before any of them is through");
    way[1][0] = 41, way[1][1] = 100;
    ways = 2;
    walk_way(cn, 10 * TICKS);
    t = beside(cn, 1, 20 * TICKS); // a demon that lost him before searches elsewhere
    snprintf(text, sizeof(text), "whoever saw him go on opens it and is beside him (%d ticks)", t);
    check(t > 0, text);

    begin("a big and a small one together, through a gap");
    in = pentagram(32, 100, 5);
    for (n = 1; n < MAXMAP - 1; n++)
        if (n != 100) {
            block(35, n, MF_MOVEBLOCK);
            block(36, n, MF_MOVEBLOCK);
        }
    cn = spawn("Player", 39, 103, CF_PLAYER | CF_WARRIOR);
    call_kinds(in, 15, DEMONKIND_BIG, DEMONKIND_SMALL, DEMONKIND_NONE);
    t = beside(cn, demons, 20 * TICKS);
    snprintf(text, sizeof(text), "both beside him in 20 seconds (%d ticks)", t);
    check(t > 0, text);

    begin("a big and a small one together, round a fence");
    in = pentagram(32, 100, 5);
    for (n = 94; n <= 106; n++) block(35, n, MF_MOVEBLOCK);
    cn = spawn("Player", 39, 100, CF_PLAYER | CF_WARRIOR);
    call_kinds(in, 15, DEMONKIND_BIG, DEMONKIND_SMALL, DEMONKIND_NONE);
    t = beside(cn, demons, 25 * TICKS);
    snprintf(text, sizeof(text), "both beside him in 25 seconds (%d ticks)", t);
    check(t > 0, text);

    where = "all of them";
    check(!walled, "nobody ever stood in a wall");
}

// ----- more demons for a party -----

static int hero[PARTY_MAX];

static void fighters(int cnt) {
    for (int n = 0; n < cnt; n++) {
        hero[n] = spawn("Hero", 96 + n, 104, CF_PLAYER);
        party_of[hero[n]] = 7;
        fought[hero[n]] = ticker;
    }
}

static void all_gone(void) {
    for (int n = getfirst_char(), next; n; n = next) {
        next = getnext_char(n);
        if (!(ch[n].flags & CF_PLAYER)) remove_destroy_char(n);
    }
}

static int base_here(int in) {
    for (int n = 0; n < DEMONKIND_GROUP; n++)
        if (pent_demon(in, n)) return 1;
    return 0;
}

static int heads(void) {
    int cnt = 0;

    for (int n = getfirst_char(); n; n = getnext_char(n)) cnt += !(ch[n].flags & CF_PLAYER);
    return cnt;
}

static void touch(int in, int cn) {
    all_gone();
    if (more_of && more_of[in]) memset(more_of[in], 0, sizeof(struct pent_more));
    pent_call(in, 7, NULL, DENSE_RESERVE);
    more_touch(in, 7, cn, NULL);
}

static void more_demons(void) {
    int in, n, m, size, stranger, counts, want, cnt, near;
    long long total, sum;
    static const int more[] = PARTY_MORE;

    for (size = 1; size <= PARTY_MAX; size++) {
        begin("more demons for a party");
        memset(party_of, 0, sizeof(party_of));
        in = pentagram(100, 100, 7);
        fighters(size);
        want = size < 2 ? 0 : more[size - 2];
        for (n = 0, total = 0; n < 40; n++) {
            touch(in, hero[0]);
            check(base_here(in), "the usual group comes");
            total += more_groups(in); // all in the same tick
            for (m = getfirst_char(), near = 1; m; m = getnext_char(m))
                if (!(ch[m].flags & CF_PLAYER) && (abs(ch[m].x - 100) > SPAWN_RADIUS || abs(ch[m].y - 100) > SPAWN_RADIUS)) near = 0;
            check(near, "close together");
            cnt = heads();
            more_timer(in);
            check(heads() == cnt, "nobody comes later");
        }
        sum = total * 100 / 40;
        check(!size || want <= MORE_GROUPS * 100, "room for all groups");
        check(between(sum, want - 30, want + 30), "a touch brings the groups of the table");
        if (!between(sum, want - 30, want + 30)) printf("%d members: %lld, not %d\n", size, sum, want);
    }

    begin("who counts");
    memset(party_of, 0, sizeof(party_of));
    in = pentagram(100, 100, 7);
    fighters(3);
    touch(in, hero[0]);
    check(more_groups(in) >= 1, "three who fight");
    for (n = cnt = counts = 0; n < MORE_GROUPS; n++) { // every group is one for a mission, with its last demon
        for (m = 0; m < DEMONKIND_GROUP; m++) {
            int co = more_demon(more_of[in]->group + n, m);
            if (!co) continue;
            counts += demonkind_counts(co);
            remove_destroy_char(co);
        }
        cnt += more_of[in]->group[n].cn[0] != 0;
    }
    check(cnt && counts == cnt, "each group counts once for a mission");

    fought[hero[1]] = fought[hero[2]] = ticker - 31 * TICKS;
    touch(in, hero[0]);
    check(more_groups(in) == 0 && base_here(in), "nobody more for two who watch");
    fought[hero[1]] = ticker;
    touch(in, hero[0]);
    check(more_groups(in) >= 1, "but for two of three who fight");
    ch[hero[1]].level = 60;
    ch[hero[2]].level = 60;
    fought[hero[2]] = ticker;
    touch(in, hero[0]);
    check(more_groups(in) >= 2, "whatever their level");
    ch[hero[1]].level = ch[hero[2]].level = 20;
    party_of[hero[1]] = party_of[hero[2]] = 8;
    remove_destroy_char(hero[2]);
    touch(in, hero[0]);
    check(more_groups(in) == 0, "nor for somebody in another party");
    party_of[hero[1]] = 7;

    where = "strangers";
    stranger = spawn("Stranger", 100, 94, CF_PLAYER);
    touch(in, hero[0]);
    check(more_groups(in) >= 1, "one beside them changes nothing");
    remove_destroy_char(stranger);

    where = "a party that leaves";
    fought[hero[0]] = fought[hero[1]] = ticker;
    touch(in, hero[0]);
    n = more_groups(in);
    remove_destroy_char(hero[1]);
    for (m = 0; m < 20; m++) {
        ticker += TICKS * 5;
        more_timer(in);
    }
    check(n && more_groups(in) == n, "they stay while one is there");
    remove_char(hero[0]);
    drop_char(hero[0], 100, 150, 0);
    for (m = 0; m < 5; m++) {
        ticker += TICKS * 5;
        more_timer(in);
    }
    check(more_groups(in) == n, "and a while longer");
    for (m = 0; m < 5; m++) {
        ticker += TICKS * 5;
        more_timer(in);
    }
    check(more_groups(in) == 0 && base_here(in), "then only the usual group is left");

    begin("touched again while some are left"); // the real driver: nobody it called is ever forgotten
    memset(party_of, 0, sizeof(party_of));
    in = pentagram(100, 100, 7);
    fighters(4);
    init_done = 1;
    solve = 1000;
    it[in].drdata[1] = 0;
    ch[hero[0]].level = 110; // no level is too high to touch one
    pent_driver(in, hero[0]);
    check(it[in].drdata[1] && base_here(in) && more_groups(in) >= 3, "the touch calls them");
    for (n = 0; n < DEMONKIND_GROUP; n++)
        if ((m = pent_demon(in, n))) remove_destroy_char(m);
    for (n = 1; n < MORE_GROUPS; n++)
        for (m = 0; m < DEMONKIND_GROUP; m++)
            if ((cnt = more_demon(more_of[in]->group + n, m))) remove_destroy_char(cnt);
    for (m = 0; !(cnt = more_demon(more_of[in]->group, m)); m++);
    remove_char(cnt); // led away
    drop_char(cnt, 120, 120, 0);
    n = heads();
    it[in].drdata[1] = 0;
    fought[hero[0]] = fought[hero[1]] = fought[hero[2]] = fought[hero[3]] = ticker;
    pent_driver(in, hero[1]);
    check(n && heads() == n && more_groups(in) == 1, "no others come while one of them lives");
    for (n = 0; n < 4; n++) remove_destroy_char(hero[n]);
    for (n = 0; n < 10; n++) {
        ticker += TICKS * 5;
        more_timer(in);
    }
    check(heads() == 0, "and the one who was led away goes with the rest");

    begin("a full area");
    memset(party_of, 0, sizeof(party_of));
    in = pentagram(100, 100, 7);
    fighters(4);
    touch(in, hero[0]);
    all_gone();
    cnt = maxchars - MORE_RESERVE - DEMONKIND_GROUP - used_chars;
    used_chars += cnt;
    pent_call(in, 7, NULL, idle_reserve());
    check(!base_here(in), "a pentagram nobody touches leaves room");
    pent_call(in, 7, NULL, DENSE_RESERVE);
    more_touch(in, 7, hero[0], NULL);
    check(base_here(in) && more_groups(in) == 0, "the usual groups go first");
    used_chars -= cnt;
    touch(in, hero[0]);
    check(more_groups(in) >= 1, "the others come when there is room");

    where = "the switches";
    party_pents = 0;
    touch(in, hero[0]);
    check(more_groups(in) == 0, "party_pents 0");
    party_pents = 1;
    touch(in, hero[0]);
    check(more_groups(in) >= 1, "party_pents 1");
    pents_dense = 0;
    check(pent_switch(in, 7) && more_groups(in) == 0 && heads() == 1, "/pents old: one demon");
    pents_dense = 1;
    memset(party_of, 0, sizeof(party_of));
}

// ----- a quiet place for tests, quiet.h -----

static void quiet_place(void) {
    int in, god, player, co, x, y;

    begin("a quiet place");
    in = pentagram(100, 100, 7);
    god = spawn("god", 104, 100, CF_PLAYER | CF_GOD | CF_INVISIBLE);
    player = spawn("player", 120, 120, CF_PLAYER | CF_INVISIBLE);
    pent_call(in, 7, NULL, DENSE_RESERVE);
    co = pent_demon(in, 0);
    ch[co].flags |= CF_RESPAWN; // as one the map places

    check(!quiet_command(god, " on") && heads() && !quiet_on, "not on a server with players, not even for a god");
    quiet_allowed = 1;
    check(!quiet_command(player, " on") && heads() && !quiet_on, "on a test server only for gods");
    check(quiet_command(god, " on") && !heads() && ch[god].flags && ch[player].flags, "all monsters leave, the players stay");
    pent_call(in, 7, NULL, DENSE_RESERVE);
    tick(TICKS * 5);
    check(!heads(), "nobody comes back or is called");
    demonkind_choose(1, 0);
    pent_call(in, 7, demonkind_chosen(), DENSE_RESERVE);
    check(heads() == 3, "but for the group a god chose");
    demonkind_choose(0, 0);

    co = pent_demon(in, 0);
    quiet_command(god, " hold");
    x = ch[co].x;
    y = ch[co].y;
    ch[god].flags &= ~CF_INVISIBLE;
    tick(TICKS * 5);
    check(ch[co].x == x && ch[co].y == y && ch[god].hp == ch[god].value[0][V_HP] * POWERSCALE, "they stand still on hold");
    ch[god].flags |= CF_INVISIBLE;

    quiet_command(god, " on 110 110 1");
    check(!heads(), "said again it sends those away too");
    quiet_command(god, " off");
    tick(TICKS * 2);
    check(heads() == 1, "off: whom the map places is back");
    quiet_allowed = 0;
}

int main(void) {
    maxchars = 384;
    maxitem = 20480;
    maxeffect = 1024;
    areaID = 99;
    areaM = 1;
    srand(getenv("SEED") ? atoi(getenv("SEED")) : 1); // SEED=7: another run of the dice
    ticker = 100000;

    if (!init_mem() || !init_prof() || !init_log() || !init_sector() || !init_los() || !init_timer() || !init_notify() || !init_create() || !init_lib() || !init_path() || !init_effect() || !init_container()) {
        printf("FAIL the world didn't start\n");
        return 1;
    }

    side_step();
    drops();
    hell();
    find_the_way();
    more_demons();
    quiet_place();

    printf("dense pents: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
