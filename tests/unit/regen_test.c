/*
 * Regeneration out of combat (src/regen.h), in the real server: everything
 * the Makefile links, except the network and the database, on an empty map
 * (an area without zone files). Monsters run their real driver
 * (runtime/generic/simple_baddy.dll), players do what plan() says.
 * Built by tests/unit/regen_test.sh, needs a finished `make`.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "server.h"
#include "act.h"
#include "create.h"
#include "database.h"
#include "date.h"
#include "death.h"
#include "direction.h"
#include "do.h"
#include "drdata.h"
#include "drvlib.h"
#include "effect.h"
#include "fight.h"
#include "libload.h"
#include "log.h"
#include "los.h"
#include "map.h"
#include "mem.h"
#include "notify.h"
#include "path.h"
#include "poison.h"
#include "sector.h"
#include "timer.h"
#include "tool.h"
#include "regen.h"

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

// ----- the world -----

enum { STAND,
       WALK, // up and down between two columns
       AWAY }; // straight on

static int plan[TOTAL_MAXCHARS], heading[TOTAL_MAXCHARS];

int __real_char_driver(int nr, int type, int cn, int ret, int lastact);
int __wrap_char_driver(int nr, int type, int cn, int ret, int lastact) {
    if (type != CDT_DRIVER || !(ch[cn].flags & CF_PLAYER)) return __real_char_driver(nr, type, cn, ret, lastact);

    if (plan[cn] == WALK && (!heading[cn] || ch[cn].x > 40)) heading[cn] = DX_LEFT;
    if (plan[cn] == WALK && ch[cn].x < 20) heading[cn] = DX_RIGHT;
    if (plan[cn] == AWAY) heading[cn] = DX_RIGHT;
    if (plan[cn] != STAND && do_walk(cn, heading[cn])) return 1;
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
    strcpy(ch[cn].name, name);
    ch[cn].dir = DX_RIGHT;
    for (v = V_WIS; v <= V_STR; v++) ch[cn].value[1][v] = 20;
    ch[cn].value[1][V_HP] = ch[cn].value[1][V_MANA] = ch[cn].value[1][V_ENDURANCE] = 100;
    ch[cn].value[1][V_REGENERATE] = 20;
    ch[cn].value[1][V_MEDITATE] = 30;
    update_char(cn);
    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
    ch[cn].mana = ch[cn].value[0][V_MANA] * POWERSCALE;
    ch[cn].endurance = ch[cn].value[0][V_ENDURANCE] * POWERSCALE;
    ch[cn].last_regen = ch[cn].regen_ticker = ticker;
    plan[cn] = STAND;
    heading[cn] = 0;
    if (!drop_char(cn, x, y, 0)) {
        printf("no room for %s at %d,%d\n", name, x, y);
        exit(1);
    }
    ch[cn].tmpx = x;
    ch[cn].tmpy = y;
    return cn;
}

// at rest, wounded, out of mana and out of combat
static int player_at(int x, int y) {
    int cn = spawn("Player", x, y, CF_PLAYER | CF_WARRIOR | CF_MAGE);

    ch[cn].hp = ch[cn].mana = 10 * POWERSCALE;
    return cn;
}

static int monster_at(int x, int y, char *arg) {
    int cn = spawn("Monster", x, y, 0);

    ch[cn].driver = CDR_SIMPLEBADDY;
    ch[cn].arg = arg;
    notify_char(cn, NT_CREATE, ticker, 0, 0);
    return cn;
}

static void put(int cn, int x, int y) {
    remove_char(cn);
    ch[cn].action = ch[cn].step = ch[cn].duration = 0;
    drop_char(cn, x, y, 0);
}

static void block(int x, int y, unsigned long long flags) {
    map[x + y * MAXMAP].flags |= flags;
    reset_los(x, y);
}

static void begin(const char *name) {
    int n, next, x, y;

    where = name;
    for (n = getfirst_char(); n; n = next) {
        next = getnext_char(n);
        remove_destroy_char(n);
    }
    for (y = 2; y < MAXMAP - 2; y++) {
        for (x = 2; x < MAXMAP - 2; x++) {
            if (!map[x + y * MAXMAP].flags) continue;
            if (map[x + y * MAXMAP].it) remove_item_map(map[x + y * MAXMAP].it);
            map[x + y * MAXMAP].flags = 0;
            reset_los(x, y);
        }
    }
    areaID = 99;
    tick(REGEN_TIME_PVP);
}

// hp and mana (POWERSCALE) that came back in so many ticks, starting far below full
static int hp_in(int cn, int ticks) {
    int was = ch[cn].hp = 10 * POWERSCALE;

    tick(ticks);
    return ch[cn].hp - was;
}
static int mana_in(int cn, int ticks) {
    int was = ch[cn].mana = 10 * POWERSCALE;

    tick(ticks);
    return ch[cn].mana - was;
}
static int hp_rate(int cn) { return ch[cn].value[0][V_REGENERATE] * 15; }
static int mana_rate(int cn) { return ch[cn].value[0][V_MEDITATE] * 15; }
static int regenerates(int cn) { return hp_in(cn, 1) > 0; }

// ----- the tests -----

static void rate(void) {
    int cn, n, was;

    begin("rate");
    cn = player_at(30, 30);
    check(hp_in(cn, 48) == 48 * hp_rate(cn), "standing: full rate, 48 ticks are 48 ticks");
    check(mana_in(cn, 48) == 48 * mana_rate(cn), "standing: mana too");
    plan[cn] = WALK;
    check(hp_in(cn, 48) == 48 * hp_rate(cn), "walking: the same");
    check(ch[cn].x != 30, "he did walk");
    check(mana_in(cn, 48) == 48 * mana_rate(cn), "walking: mana too");
    for (n = 1; n < 30; n++) check(hp_in(cn, n) == n * hp_rate(cn), "any number of ticks, wherever the steps end");

    // an order cuts an idle action short (wake() in player_driver.c)
    plan[cn] = STAND;
    tick(10);
    was = ch[cn].hp = 10 * POWERSCALE;
    for (n = 0; n < 40; n++) {
        if (ch[cn].action == AC_IDLE && ch[cn].step + 1 < ch[cn].duration) ch[cn].act1 = ch[cn].duration = ch[cn].step + 1;
        tick(1);
    }
    check(ch[cn].hp - was == 40 * hp_rate(cn), "orders during idling: paid once, never twice");

    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE - 1;
    tick(1);
    check(ch[cn].hp == ch[cn].value[0][V_HP] * POWERSCALE, "stops at full");

    tick(REGEN_TIME + 4);
    was = ch[cn].endurance = 10 * POWERSCALE;
    tick(24);
    check(ch[cn].endurance > was, "endurance comes back standing");
    plan[cn] = WALK;
    tick(10);
    was = ch[cn].endurance;
    tick(48);
    check(ch[cn].endurance == was, "endurance doesn't come back walking, as in 3.5");

    cn = monster_at(100, 100, NULL);
    ch[cn].hp = 10 * POWERSCALE;
    ch[cn].regen_ticker = ticker - REGEN_TIME - 1;
    ch[cn].action = AC_WALK;
    regen_tick(cn);
    check(ch[cn].hp == 10 * POWERSCALE, "monsters don't regenerate on the move");
    ch[cn].action = AC_IDLE;
    tick(48);
    check(ch[cn].hp > 10 * POWERSCALE, "but standing, as in 3.5");
}

static void places(void) {
    int cn, x, was;

    begin("places");
    cn = player_at(30, 30);
    for (x = 25; x <= 35; x++) block(x, 30, MF_NOREGEN);
    check(!regenerates(cn), "not standing on MF_NOREGEN");
    plan[cn] = WALK;
    check(!regenerates(cn), "nor walking there");
    while (ch[cn].x > 24) tick(1);
    tick(1);
    check(regenerates(cn), "but beside it");

    areaID = 33;
    check(!regenerates(cn), "no hp in the Long Tunnel");
    was = ch[cn].mana;
    tick(24);
    check(ch[cn].mana > was, "mana there comes back");
}

static void wait_after_a_blow(void) {
    int cn, co;

    begin("a monster hits you");
    cn = player_at(30, 30);
    co = spawn("Dummy", 200, 200, 0);
    plan[cn] = WALK;
    check(regenerates(cn), "before");
    hurt(cn, 1, co, 1, 0, 0);
    check(!hp_in(cn, 2 * TICKS), "nothing two seconds after");
    check(!hp_in(cn, 2 * TICKS), "nothing up to four seconds after");
    check(regenerates(cn), "from then on");
    tick(2 * TICKS);
    check(regenerates(cn), "and two seconds later");

    hurt(cn, 0, co, 1, 0, 0);
    check(!regenerates(cn), "a blow that misses counts");

    begin("you hit a monster");
    cn = player_at(30, 30);
    co = spawn("Dummy", 200, 200, 0);
    hurt(co, 1, cn, 1, 0, 0);
    check(!hp_in(cn, 4 * TICKS), "nothing for four seconds");
    check(regenerates(cn), "then he regenerates");

    begin("you kill it");
    cn = player_at(30, 30);
    co = spawn("Dummy", 200, 200, 0);
    hurt(co, 100000, cn, 1, 0, 0);
    check(!ch[co].flags || (ch[co].flags & CF_DEAD), "it is dead");
    check(!hp_in(cn, 4 * TICKS), "nothing for four seconds");
    check(regenerates(cn), "then he regenerates");

    begin("poison and traps");
    cn = player_at(30, 30);
    hurt(cn, 1, 0, 1, 0, 0);
    check(!hp_in(cn, 4 * TICKS) && regenerates(cn), "stop it for four seconds, as in 3.5");
}

static void pvp(void) {
    int a, b;

    begin("players fight");
    a = player_at(30, 30);
    b = player_at(34, 30);
    hurt(b, 1, a, 1, 0, 0);
    check(!hp_in(a, 5 * TICKS) && !hp_in(b, 3 * TICKS), "nothing after eight seconds, for neither");
    tick(2 * TICKS);
    check(regenerates(a) && regenerates(b), "ten seconds, then both regenerate");
}

static void actions(void) {
    static const int hostile[] = {AC_ATTACK1, AC_ATTACK2, AC_ATTACK3, AC_FIREBALL1, AC_BALL1, AC_FLASH, AC_FREEZE, AC_WARCRY, AC_FIRERING};
    static const int peaceful[] = {AC_IDLE, AC_WALK, AC_USE, AC_TAKE, AC_DROP, AC_GIVE, AC_MAGICSHIELD, AC_BLESS_SELF, AC_HEAL_SELF};
    int cn, co, c2, n, was;

    for (n = 0; n < ARRAYSIZE(hostile); n++) {
        begin("your own attacks");
        cn = player_at(30, 30);
        ch[cn].action = hostile[n];
        was = ch[cn].hp;
        regen_tick(cn);
        check(ch[cn].hp == was, "stop it while they last");
        ch[cn].action = AC_IDLE;
        check(!hp_in(cn, 4 * TICKS) && regenerates(cn), "and four seconds more");
    }
    for (n = 0; n < ARRAYSIZE(peaceful); n++) {
        begin("what is not fighting");
        cn = player_at(30, 30);
        ch[cn].action = peaceful[n];
        ch[cn].act1 = cn;
        was = ch[cn].hp;
        regen_tick(cn);
        check(ch[cn].hp > was, "doesn't stop it");
        ch[cn].action = AC_IDLE;
    }

    begin("healing a friend");
    cn = player_at(30, 30);
    co = player_at(32, 30);
    c2 = spawn("Dummy", 200, 200, 0);
    ch[cn].action = AC_HEAL1;
    ch[cn].act1 = co;
    was = ch[cn].hp;
    regen_tick(cn);
    check(ch[cn].hp > was, "who is out of combat: goes on");
    hurt(co, 1, c2, 1, 0, 0);
    tick(1);
    ch[cn].action = AC_HEAL1;
    ch[cn].act1 = co;
    was = ch[cn].hp;
    regen_tick(cn);
    check(ch[cn].hp == was, "who is in combat: stops");
    ch[cn].action = AC_IDLE;
    tick(3 * TICKS);
    ch[co].action = AC_HEAL1; // and he heals back
    ch[co].act1 = cn;
    regen_tick(co);
    ch[co].action = AC_IDLE;
    tick(TICKS);
    check(regenerates(cn) && regenerates(co), "two healers don't hold each other in combat");
}

static struct fight_driver_data *mind(int cn) { return set_data(cn, DRD_FIGHTDRIVER, sizeof(struct fight_driver_data)); }

static void chased(void) {
    int cn, co, n, hits = 0;

    begin("a monster is after you");
    cn = player_at(20, 100);
    plan[cn] = AWAY;
    co = monster_at(12, 100, "aggressive=1;startdist=0;stopdist=0;");
    ch[co].value[1][V_SPEEDSKILL] = 0;
    tick(5 * TICKS);
    for (n = 0; n < 15; n++) hits += hp_in(cn, TICKS) != 0;
    check(!hits, "never touched, nothing for 15 seconds");
    check(char_dist(cn, co) > 2 && ch[co].x > 40, "it ran after him");

    // out of sight: it still goes to where it saw him last
    ch[cn].flags |= CF_INVISIBLE;
    n = ticker;
    check(!hp_in(cn, 6), "it lost sight of him: still in combat");
    while (mind(co)->enemy[0].cn && ticker - n < 60 * TICKS) {
        if (hp_in(cn, 1)) break;
    }
    check(!mind(co)->enemy[0].cn, "until it gets there and gives up");
    check(!hp_in(cn, 4 * TICKS), "and exactly four seconds more");
    check(regenerates(cn), "then he regenerates");

    ch[cn].flags &= ~CF_INVISIBLE;
    plan[cn] = STAND;
    put(cn, ch[co].x + 10, ch[co].y);
    tick(2 * TICKS);
    check(!regenerates(cn), "it sees him again: combat again");

    begin("it gives up because you are too far from its home");
    cn = player_at(20, 100);
    plan[cn] = AWAY;
    co = monster_at(12, 100, "aggressive=1;startdist=40;stopdist=60;");
    tick(4 * TICKS);
    check(!regenerates(cn), "in combat first");
    for (n = 0; n < 60 && mind(co)->enemy[0].cn; n++) tick(6);
    check(!mind(co)->enemy[0].cn, "it turns back");
    tick(4 * TICKS + 1);
    check(regenerates(cn), "four seconds later he regenerates");

    begin("it is killed");
    cn = player_at(20, 100);
    plan[cn] = AWAY;
    co = monster_at(12, 100, "aggressive=1;startdist=0;stopdist=0;");
    tick(4 * TICKS);
    check(!regenerates(cn), "in combat first");
    remove_destroy_char(co);
    tick(4 * TICKS + 1);
    check(regenerates(cn), "four seconds later he regenerates");
}

static void breaks_off(void) {
    int cn, co;

    begin("it breaks off to regenerate");
    cn = player_at(40, 100);
    co = monster_at(20, 100, "aggressive=1;startdist=0;stopdist=0;");
    tick(2 * TICKS);
    check(!regenerates(cn), "in combat first");
    // wounded and not hit for a while, its fight driver prefers to rest
    ch[co].hp = POWERSCALE;
    ch[co].value[1][V_REGENERATE] = 1;
    update_char(co);
    while (ch[co].action != AC_IDLE || !ch[co].step) {
        ch[co].regen_ticker = ticker - REGEN_TIME - 1;
        tick(1);
        if (ch[co].x > 38) break;
    }
    check(ch[co].action == AC_IDLE, "it stands there and rests");
    check(!regenerates(cn), "his four seconds start now");
    tick(2 * TICKS);
    check(!regenerates(cn), "two seconds: not yet");
    tick(2 * TICKS);
    check(ch[co].action == AC_IDLE && mind(co)->enemy[0].cn == cn && mind(co)->enemy[0].visible, "it rests on, with him in sight and on its list");
    check(regenerates(cn), "and he regenerates");
    ch[co].hp = ch[co].value[0][V_HP] * POWERSCALE;
    ch[co].mana = ch[co].value[0][V_MANA] * POWERSCALE;
    tick(TICKS);
    check(ch[co].action != AC_IDLE && !regenerates(cn), "it comes back at him: combat again");
}

static void not_after_you(void) {
    int cn, co, c2, n, in;

    begin("it sees you but can't get to you");
    cn = player_at(40, 100);
    co = monster_at(30, 100, "aggressive=1;startdist=0;stopdist=0;");
    for (n = 0; n < MAXMAP; n++) block(35, n, MF_MOVEBLOCK);
    tick(8 * TICKS);
    check(mind(co)->enemy[0].cn == cn && mind(co)->enemy[0].visible, "on its list");
    check(regenerates(cn), "not in combat");

    begin("a weak demon in the pentagrams");
    cn = player_at(40, 100);
    ch[cn].level = 60;
    co = monster_at(34, 100, "aggressive=1;startdist=0;stopdist=0;");
    areaID = 4;
    tick(8 * TICKS);
    check(mind(co)->enemy[0].cn == cn, "on its list");
    check(regenerates(cn), "it keeps its distance: not in combat");
    plan[cn] = AWAY;
    put(cn, ch[co].x - 4, ch[co].y);
    n = ch[co].x;
    check(hp_in(cn, 2 * TICKS) == 2 * TICKS * hp_rate(cn) && ch[co].x > n, "he walks at it and it runs: not in combat");
    ch[cn].flags |= CF_INVISIBLE;
    tick(5 * TICKS);
    check(mind(co)->enemy[0].cn == cn && regenerates(cn), "out of sight it stays on the list for good: not in combat");

    begin("it is after somebody else");
    cn = player_at(34, 100);
    c2 = player_at(100, 100);
    ch[c2].flags |= CF_IMMORTAL;
    co = monster_at(32, 100, "aggressive=1;startdist=0;stopdist=0;");
    ch[co].dir = DX_RIGHT;
    tick(TICKS);
    fight_driver_add_enemy(co, c2, 1, 1);
    tick(6 * TICKS);
    check(!regenerates(cn), "the one it hits is in combat");
    check(regenerates(c2), "the other one on its list isn't");

    begin("a door it can't open");
    cn = player_at(40, 100);
    plan[cn] = AWAY;
    co = monster_at(34, 100, "aggressive=1;startdist=0;stopdist=0;");
    for (n = 0; n < MAXMAP; n++) block(60, n, MF_MOVEBLOCK | MF_SIGHTBLOCK);
    while (ch[cn].x < 59) tick(1);
    put(cn, 63, 100);
    in = alloc_item();
    it[in].flags = IF_USED | IF_USE;
    it[in].driver = 1000; // does nothing
    map[60 + 100 * MAXMAP].flags &= ~MF_MOVEBLOCK;
    set_item_map(in, 60, 100);
    map[60 + 100 * MAXMAP].flags |= MF_DOOR | MF_TMOVEBLOCK;
    plan[cn] = STAND;
    fight_driver_add_enemy(co, cn, 1, 0); // it heard where he went
    tick(10 * TICKS);
    check(ch[co].action == AC_USE, "it rattles at the door");
    check(!regenerates(cn), "in combat for now");
    tick(REGEN_CHASE_UNSEEN - 10 * TICKS + REGEN_TIME + 24);
    check(mind(co)->enemy[0].cn == cn && ch[co].action == AC_USE, "it is still at it");
    check(regenerates(cn), "but that doesn't hold him in combat for good");
}

static void marks(void) {
    int cn, co, nr;

    begin("marks");
    cn = player_at(30, 30);
    co = spawn("Dummy", 200, 200, 0);
    hurt(cn, 1, co, 1, 0, 0);
    nr = cn;
    remove_destroy_char(cn);
    cn = player_at(30, 30);
    check(cn == nr && regenerates(cn), "somebody new with the same number doesn't inherit one");
    regen_reset(cn);
    check(!hp_in(cn, 4 * TICKS) && regenerates(cn), "logging in starts with the usual wait");

    // over a paired border: saved on one side, loaded on the other
    begin("over a border");
    time_now = 1000; // the game loop sets it
    cn = player_at(30, 30);
    tick(REGEN_TIME + 10);
    regen_carry(cn);
    regen_reset(cn);
    regen_arrive(cn, 1);
    check(hp_in(cn, TICKS) > 0, "out of combat it goes on without a wait");
    regen_reset(cn);
    regen_arrive(cn, 1);
    check(!hp_in(cn, TICKS), "a carried mark is good for one login");

    tick(REGEN_TIME + 10);
    co = player_at(33, 30);
    regen_fight(cn, co);
    tick(2 * TICKS);
    regen_carry(cn);
    regen_reset(cn);
    regen_arrive(cn, 1);
    check(!hp_in(cn, REGEN_TIME_PVP - 2 * TICKS - 2), "the ten seconds after a player fight go on, not four");
    check(hp_in(cn, TICKS) > 0, "and end when they would have");

    regen_fight(cn, co);
    regen_carry(cn);
    regen_reset(cn);
    regen_arrive(cn, 0);
    check(!hp_in(cn, REGEN_TIME - 2) && hp_in(cn, TICKS) > 0, "any other login starts with the usual wait");
}

int main(void) {
    maxchars = 384;
    maxitem = 20480;
    maxeffect = 1024;
    areaID = 99;
    areaM = 1;
    srand(1);
    ticker = 100000;

    if (!init_mem() || !init_prof() || !init_log() || !init_sector() || !init_los() || !init_timer() || !init_notify() || !init_create() || !init_lib() || !init_path() || !init_effect() || !init_container()) {
        printf("FAIL the world didn't start\n");
        return 1;
    }

    rate();
    places();
    wait_after_a_blow();
    pvp();
    actions();
    chased();
    breaks_off();
    not_after_you();
    marks();

    printf("regeneration: %d of %d checks passed\n", checks - failures, checks);
    return failures != 0;
}
