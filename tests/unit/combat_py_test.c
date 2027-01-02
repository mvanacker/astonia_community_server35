/*
 * Prints what the real combat code does for thousands of random inputs, one
 * "name inputs = results" line each; tests/unit/combat_py_check.py then asks
 * tools/builds/combat.py the same questions. See combat_py_test.sh.
 *
 * The game's own source files run here (act.c is included for its static
 * functions, the rest is linked) in a small world: a player, some monsters,
 * an empty map, the real timers and effects. Only what talks to clients, the
 * database or the disk is stubbed below; the linker drops the rest.
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/act.c"

#undef calloc // the server bans it in favour of xcalloc

#include "timer.h"
#include "combat.h"
#include "see.h"
#include "impact.h"
#include "terrain.h"
#include "do.h"
#include "regen.h"
#include "craft.h"
#include "nolimit.h"

#define ME 1
#define FOE 2
#define CHARS 16
#define ITEMS 256
#define EFFECTS 512

// ----- the world -----

struct character *ch;
struct item *it;
struct map *map;
struct effect *ef;
struct container *con;
int maxchars = CHARS, maxitem = ITEMS, maxeffect = EFFECTS;
int ticker = 100000, areaID = 1, dlight, sercn = 1, serin = 1, mem_usage, realtime, shutdown_at;
int showattack, showspell, showhurt, error;

// ----- stubs -----

int gearcap(int cn) { // only in the lab and the dungeons
    (void)cn;
    return 0;
}
void *xcalloc(int size, int ID) {
    (void)ID;
    return calloc(1, size);
}
void elog(char *format, ...) {
    va_list args;

    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fprintf(stderr, "\n");
    exit(1); // the harness must never reach an error path of the game
}
void xlog(char *format, ...) {
}
int say(int cn, char *format, ...) {
    return 0;
}
int log_char(int cn, int type, int dat1, char *format, ...) {
    return 0;
}
int dlog(int cn, int in, char *format, ...) {
    return 0;
}
void btrace(char *msg) {
}
static int dense; // FOE is a demon of dense pentagrams

int demonkind_of(int cn) {
    return cn == FOE && dense;
}

int pents_dense_here(void) {
    return dense;
}

void pentstat_swing(int cn, int co, int dam, int direct) {
}

void party_help(int cn, int co) {
}

void set_sector(int x, int y) {
}
int sound_area(int x, int y, int type) {
    return 0;
}
void notify_area(int x, int y, int type, int d1, int d2, int d3) {
}
void notify_char(int cn, int type, int d1, int d2, int d3) {
}
void killshare_record(int cn, int cc, int dam) {
}
int get_char_clan(int cn) {
    return 0;
}
// the class picks are off (src/classfight.c)
int classfight_stun(int co, int duration) {
    return 1;
}
int classfight_heals(int cn) {
    return 0;
}
int classfight_bonus(int cn) {
    return 0;
}
int party_spares(int cn, int co) {
    return 0;
}
int clan_alliance_self(int c1, int c2) {
    return 0;
}
int clan_preservation_bonus(int cn) {
    return 0;
}
unsigned long long prof_start(int task) {
    return 0;
}
void prof_stop(int task, unsigned long long cycle) {
}
int pathfinder(int fx, int fy, int tx, int ty, int mindist, int (*check)(int), int maxstep) {
    return 1;
}
int teleport_char_driver(int cn, int x, int y) {
    return 1;
}
int change_area(int cn, int area, int x, int y) {
    return 1;
}
void remove_all_poison(int cn) {
}
void *set_data(int cn, int ID, int size) {
    return NULL;
}
void add_effect_light(int x, int y, int light) {
}
void remove_effect_light(int x, int y, int light) {
}
void add_char_light(int cn) {
}
void remove_char_light(int cn) {
}
void missionlord_won(int cn) {
}
void tel_death(int cn, int co, const char *kind) {
}
void tel_death_loss(int cn, int loss) {
}

// ----- wrapped game functions (ld --wrap) -----

// spells come from the zone files in the game; the drivers overwrite the values
int __wrap_create_item(char *name) {
    int in, n;

    for (in = 1; in < ITEMS; in++)
        if (!it[in].flags) break;
    if (in == ITEMS) {
        printf("out of items\n");
        exit(1);
    }
    memset(it + in, 0, sizeof(*it));
    it[in].flags = IF_USED;
    it[in].serial = serin++;
    if (!strcmp(name, "bless_spell")) {
        static const int v[4] = {V_INT, V_WIS, V_AGI, V_STR};
        for (n = 0; n < 4; n++) it[in].mod_index[n] = v[n], it[in].mod_value[n] = 1;
    } else if (!strcmp(name, "warcry_spell")) {
        static const int v[5] = {V_SPEED, V_WIS, V_INT, V_AGI, V_STR};
        for (n = 0; n < 5; n++) it[in].mod_index[n] = v[n], it[in].mod_value[n] = 1;
    } else if (!strcmp(name, "freeze_spell")) it[in].mod_index[0] = V_SPEED, it[in].mod_value[0] = 1;
    else if (!strcmp(name, "flash_spell")) it[in].mod_index[0] = V_LIGHT, it[in].mod_value[0] = 1;
    return in;
}
void __wrap_free_item(int in) {
    it[in].flags = 0;
}
void __wrap_destroy_item(int in) {
    it[in].flags = 0;
}
void destroy_item(int in) {
    it[in].flags = 0;
}

static int real_update;
void __real_update_char(int cn);
void __wrap_update_char(int cn) {
    if (real_update) __real_update_char(cn);
}

int __wrap_los_can_see(int cn, int xc, int yc, int tx, int ty, int maxdist) {
    return 1;
}

// every hurt() of the game code, kept for the tests
static struct {
    int cn, dam, armordiv, armorper, shieldper;
} hit[4096];
static int hits, hurt_real;
int __real_hurt(int cn, int dam, int cc, int armordiv, int armorper, int shieldper);
int __wrap_hurt(int cn, int dam, int cc, int armordiv, int armorper, int shieldper) {
    if (hits < 4096) {
        hit[hits].cn = cn;
        hit[hits].dam = dam;
        hit[hits].armordiv = armordiv;
        hit[hits].armorper = armorper;
        hit[hits].shieldper = shieldper;
        hits++;
    }
    return hurt_real ? __real_hurt(cn, dam, cc, armordiv, armorper, shieldper) : 1;
}

// ----- helpers -----

static unsigned int seed = 12345;
static int rnd(int lo, int hi) { // lo..hi
    seed = seed * 1103515245u + 12345u;
    return lo + (int)((seed >> 8) % (unsigned int)(hi - lo + 1));
}

static int atleast(int lo, int n) { // max() evaluates its arguments twice
    return n < lo ? lo : n;
}

static void place(int cn, int x, int y) {
    ch[cn].x = x;
    ch[cn].y = y;
    map[x + y * MAXMAP].ch = cn;
    map[x + y * MAXMAP].flags |= MF_TMOVEBLOCK;
}

static void tick(int n);

// a player at 100,100 and one monster next to him
static void reset(void) {
    int cn, n;

    for (n = 1; n < EFFECTS; n++) ef[n].stop = 0;
    tick(400); // let old timers and effects run out before the slots are reused
    for (cn = 1; cn < CHARS; cn++) {
        memset(ch + cn, 0, sizeof(*ch));
        ch[cn].serial = sercn++;
    }
    memset(it, 0, sizeof(*it) * ITEMS);
    memset(map, 0, sizeof(*map) * MAXMAP * MAXMAP);
    ch[ME].flags = CF_USED | CF_PLAYER | CF_NONOTIFY;
    ch[FOE].flags = CF_USED | CF_NONOTIFY;
    ch[FOE].group = 5;
    ch[ME].dir = DX_RIGHT;
    ch[FOE].dir = DX_LEFT;
    place(ME, 100, 100);
    place(FOE, 101, 100);
    dlight = 256;
    for (n = 0; n < MAXMAP * MAXMAP; n++) map[n].light = 255;
    hits = 0;
    hurt_real = 0;
    ch[ME].hp = ch[FOE].hp = 1000 * POWERSCALE;
}

static void tick(int n) {
    while (n-- > 0) {
        ticker++;
        tick_timer();
        tick_effect();
    }
}

static int spell_item(int cn, int driver) {
    int n = has_spell(cn, driver);
    return n ? ch[cn].item[n] : 0;
}

static int skill_in(int cn, int v, int raised, int hi) {
    ch[cn].value[1][v] = raised ? 1 : 0;
    return ch[cn].value[0][v] = raised ? rnd(1, hi) : 0;
}

// ----- tests -----

static void test_tables(void) {
    int n, k;

    for (n = -300; n <= 300; n++) printf("skill_percent %d = %d\n", n, skilldiff2percent(n));
    for (n = -300; n <= 300; n++) printf("hit_chance %d = %d\n", n, combat_hit_chance(n));
    for (n = -300; n <= 300; n++) printf("hit_percent %d = %d\n", n, hitchance_percent(combat_hit_chance(n)));
    for (n = 0; n < 4; n++) printf("position_bonus %d %d = %d\n", n & 1, n >> 1, combat_position_bonus(n & 1, n >> 1));
    for (n = 0; n < TERRAIN_COUNT; n++) printf("terrain %s = %d %d\n", terrain_name(n), terrain_walk_cost(n), terrain_fight_penalty(n));
    for (n = 0; n <= 300; n++) printf("tactics_bonus %d = %d\n", n, tactics2skill(n));
    // every speed in every mode for every action length in do.c
    for (n = -400; n <= 900; n++) {
        static const int base[] = {6, 8, 12, 16, 18, 24, 36, 48, 54, 72};
        for (k = 0; k < 10; k++) {
            printf("action_ticks %d normal %d = %d\n", n, base[k], speed(n, SM_NORMAL, base[k]));
            printf("action_ticks %d fast %d = %d\n", n, base[k], speed(n, SM_FAST, base[k]));
            printf("action_ticks %d stealth %d = %d\n", n, base[k], speed(n, SM_STEALTH, base[k]));
        }
    }
}

static void test_values(void) {
    int n, v, f, a, p, s, b, h, z, m, l, i;

    reset();
    for (n = 0; n < 4000; n++) {
        ch[ME].level = l = rnd(1, 120);
        f = skill_in(ME, V_HAND, 1, 250); // no weapon in hand: what a monster has
        a = skill_in(ME, V_ATTACK, rnd(0, 1), 250);
        p = skill_in(ME, V_PARRY, rnd(0, 1), 250);
        s = skill_in(ME, V_SURROUND, rnd(0, 1), 250);
        b = skill_in(ME, V_BLESS, rnd(0, 2), 250);
        h = skill_in(ME, V_HEAL, rnd(0, 2), 250);
        z = skill_in(ME, V_FREEZE, rnd(0, 2), 250);
        m = skill_in(ME, V_MAGICSHIELD, rnd(0, 1), 250);
        v = skill_in(ME, V_FLASH, rnd(0, 2), 250);
        i = skill_in(ME, V_FIRE, rnd(0, 2), 250);
        printf("melee_values %d %d %d %d %d %d %d %d %d %d %d = %d %d %d\n", f, a, p, s, l, b, h, z, m, v, i,
               get_attack_skill(ME), get_parry_skill(ME), get_surround_attack_skill(ME));
    }
    real_update = 1;
    for (n = 0; n < 1000; n++) { // Strength and Speed skill onto Weapon and Speed, through update_char
        memset(ch[ME].value, 0, sizeof(ch[ME].value));
        ch[ME].value[1][V_HP] = 100;
        ch[ME].value[1][V_WEAPON] = rnd(0, 500);
        ch[ME].value[1][V_STR] = rnd(1, 200);
        ch[ME].value[1][V_AGI] = rnd(1, 200);
        ch[ME].value[1][V_SPEEDSKILL] = rnd(0, 120);
        __real_update_char(ME);
        printf("weapon_value %d %d = %d\n", ch[ME].value[1][V_WEAPON], ch[ME].value[0][V_STR], ch[ME].value[0][V_WEAPON] - fist_weapon_value(ME)); // she holds nothing
        printf("speed_total %d %d %d = %d\n", ch[ME].value[0][V_AGI], ch[ME].value[0][V_STR], ch[ME].value[0][V_SPEEDSKILL],
               ch[ME].value[0][V_SPEED]);
    }
    real_update = 0;
}

static void test_melee(void) {
    static const int dirs[4] = {DX_RIGHT, DX_LEFT, DX_UP, DX_DOWN};
    struct impact_fighter me, foe;
    struct hitchance h;
    int n, k, held, fists;

    for (n = 0; n < 6000; n++) { // the whole gathering, from the map to the chance
        if (n % 50 == 0) reset();
        ch[ME].value[0][V_OFFENSE] = rnd(0, 700);
        ch[FOE].value[0][V_DEFENSE] = rnd(0, 700);
        ch[ME].rage = rnd(0, 150000);
        ch[FOE].rage = rnd(0, 150000);
        ch[FOE].dir = dirs[rnd(0, 3)];
        dlight = 0;
        map[100 + 100 * MAXMAP].light = rnd(0, 3);
        map[101 + 100 * MAXMAP].light = rnd(0, 3);
        map[100 + 100 * MAXMAP].terrain = rnd(0, TERRAIN_COUNT - 1);
        map[101 + 100 * MAXMAP].terrain = rnd(0, TERRAIN_COUNT - 1);
        ch[FOE].flags = CF_USED | CF_NONOTIFY | (rnd(0, 1) ? CF_PLAYER : 0);
        ch[ME].flags = CF_USED | CF_NONOTIFY | CF_PLAYER | (rnd(0, 3) ? 0 : CF_INFRARED);
        hitchance_melee(ME, FOE, &h);
        printf("melee_diff %d %d %d %d %d %d %d %d %d %d %d %d = %d %d\n", ch[ME].value[0][V_OFFENSE], ch[FOE].value[0][V_DEFENSE],
               ch[ME].rage, ch[FOE].rage, ch[FOE].dir == DX_LEFT, ch[FOE].dir == DX_RIGHT, map[100 + 100 * MAXMAP].light,
               map[101 + 100 * MAXMAP].light, (ch[ME].flags & CF_INFRARED) != 0, map[100 + 100 * MAXMAP].terrain,
               (ch[FOE].flags & CF_PLAYER) ? map[101 + 100 * MAXMAP].terrain : 0, 0, h.diff, h.chance);
    }

    for (n = 0; n < 2000; n++) { // real swings: what reaches hurt()
        if (n % 50 == 0) reset();
        ch[ME].value[0][V_OFFENSE] = 300;
        memset(it + 1, 0, sizeof(struct item)); // a sword, or bare hands
        it[1].flags = IF_USED | IF_WNRHAND | IF_SWORD;
        it[1].mod_index[0] = V_ATTACK, it[1].mod_value[0] = 7;
        it[1].mod_index[1] = V_WEAPON, it[1].mod_value[1] = rnd(1, 2140);
        it[1].mod_index[2] = -V_SWORD, it[1].mod_value[2] = 1;
        fists = n % 3 == 0;
        ch[ME].flags |= CF_PLAYER;
        ch[ME].item[WN_RHAND] = fists ? 0 : 1;
        ch[ME].value[1][V_HAND] = 1;
        ch[ME].value[0][V_HAND] = rnd(1, 200);
        held = fists ? fist_weapon_value(ME) : it[1].mod_value[1];
        ch[ME].value[0][V_WEAPON] = held + rnd(0, 700);
        dense = n % 2;
        printf("weapon_against %d %d %d %d = %d\n", ch[ME].value[0][V_WEAPON], held, fists, dense, weapon_against(ME, FOE));
        hits = 0;
        ch[ME].act1 = FOE;
        ch[ME].value[1][V_RAGE] = 1;
        ch[ME].value[0][V_RAGE] = rnd(1, 150);
        ch[ME].rage = rnd(0, 150000);
        k = ch[ME].rage;
        act_attack(ME);
        printf("swing %d %d %d %d = %d %d %d %d\n", ch[ME].value[0][V_WEAPON], held, fists, dense, hit[0].dam, hit[0].armordiv, hit[0].armorper, hit[0].shieldper);
        printf("rage_after_swing %d %d = %d\n", k, ch[ME].value[0][V_RAGE], ch[ME].rage);
        k = ch[ME].rage;
        reduce_rage(ME);
        printf("rage_after_other %d = %d\n", k, ch[ME].rage);
    }

    reset(); // surround: three neighbours, no position bonus, the surround value
    ch[ME].value[0][V_HAND] = 60;
    ch[ME].value[1][V_HAND] = 1;
    ch[ME].value[1][V_SURROUND] = 1;
    ch[ME].value[0][V_SURROUND] = 400;
    ch[ME].value[0][V_WEAPON] = 100;
    for (n = 3; n < 7; n++) {
        ch[n].flags = CF_USED | CF_NONOTIFY;
        ch[n].group = 5;
    }
    place(3, 100, 101);
    place(4, 100, 99);
    place(5, 99, 100);
    place(6, 101, 101); // diagonal, out of reach
    ch[ME].act1 = FOE;
    act_attack(ME);
    printf("surround_targets = %d\n", hits);

    for (n = 0; n < 3000; n++) {
        me.offense = rnd(0, 600), me.defense = rnd(0, 600), me.surround = 0;
        me.weapon = rnd(0, 900), me.armor = rnd(0, 900), me.speed = rnd(-100, 300), me.rage = 0, me.hp = 100;
        foe = me;
        foe.defense = me.offense + rnd(-200, 200), foe.armor = rnd(0, 900);
        printf("melee_hit_avg %d %d = %.9f\n", me.weapon, foe.armor, impact_hit_damage(me.weapon, foe.armor));
        printf("melee_dps %d %d %d %d %d = %.9f\n", me.offense, foe.defense, me.weapon, foe.armor, me.speed,
               impact_dps(&me, me.offense, &foe, 0));
    }
}

static void test_hurt(void) {
    static const int kinds[5][3] = {{10, 75, 90}, {10, 60, 85}, {10, 50, 80}, {8, 60, 85}, {1, 0, 0}};
    int n, k, dam;

    reset();
    for (n = 0; n < 10000; n++) {
        k = rnd(0, 4);
        dam = rnd(0, rnd(0, 1) ? 2000 : 30000);
        ch[FOE].value[0][V_ARMOR] = rnd(0, 1200);
        ch[FOE].lifeshield = rnd(0, 2) * rnd(0, 20000);
        ch[FOE].hp = 1000 * POWERSCALE;
        printf("hurt_raw %d %d %d %d = ", dam, ch[FOE].value[0][V_ARMOR], ch[FOE].lifeshield, k);
        {
            int before = ch[FOE].lifeshield;
            __real_hurt(FOE, dam, ME, kinds[k][0], kinds[k][1], kinds[k][2]);
            printf("%d %d\n", 1000 * POWERSCALE - ch[FOE].hp, before - ch[FOE].lifeshield);
        }
    }

    for (n = 0; n < 1000; n++) { // dying: the threshold and the exp, through a shutdown save
        int exp, used, hp, level;

        reset();
        shutdown_at = realtime = 5000;
        exp = rnd(0, 1) ? rnd(0, 3000) : rnd(0, 100000000);
        used = exp + (rnd(0, 1) ? rnd(0, 1 + exp / 3) : 0);
        hp = rnd(0, 1000);
        level = rnd(1, 120);
        ch[ME].level = level;
        ch[ME].exp = exp;
        ch[ME].exp_used = used;
        ch[ME].hp = 5000 + hp;
        ch[ME].resta = 2; // reborn in another area: change_area() ends it
        __real_hurt(ME, 5000, FOE, 1, 0, 0);
        printf("death %d %d %d %d = %d %d\n", level, exp, used, hp, ch[ME].hp == POWERSCALE && hp != POWERSCALE, exp - (int)ch[ME].exp);
    }
    shutdown_at = 0;
    for (n = 0; n < 1000; n++) {
        k = rnd(0, 200000000);
        printf("level_of %d = %d\n", k, exp2level(k));
    }
    for (n = 1; n <= 200; n++) printf("exp_for %d = %d\n", n, level2exp(n));
}

// everything of one kind that hit FOE since hits was cleared
static int foe_hits(int *dam) {
    int n, cnt = 0;

    for (n = *dam = 0; n < hits; n++)
        if (hit[n].cn == FOE) cnt++, *dam += hit[n].dam;
    return cnt;
}

static int nobody, automatics;
void pulse_nobody(int cn) { nobody++; }

static void test_spells(void) {
    int n, k, pwr, imm, rage, raised, in, dam, cnt, dur, m;

    reset();
    for (n = 0; n < 8000; n++) {
        ch[ME].value[0][V_FREEZE] = pwr = rnd(1, 300);
        ch[FOE].value[0][V_IMMUNITY] = imm = atleast(0, pwr + rnd(-90, 90));
        ch[FOE].value[1][V_RAGE] = raised = rnd(0, 1);
        ch[FOE].rage = rage = rnd(0, 150000);
        printf("resist_raw %d %d %d = %d\n", pwr, imm, raised * rage, immunity_reduction(ME, FOE, pwr));
        printf("fireball_raw %d %d %d = %d\n", pwr, imm, raised * rage, fireball_damage(ME, FOE, pwr));
        printf("strike_raw %d %d %d = %d\n", pwr, imm, raised * rage, strike_damage(ME, FOE, pwr));
        if (!raised) { // a demon of dense pents
            ch[FOE].level = k = rnd(60, 110);
            dense = 1;
            printf("pentfire_raw %d %d %d = %d\n", pwr, imm, k, fireball_damage(ME, FOE, pwr));
            dense = 0;
        }
    }

    for (n = 0; n < 2000; n++) { // the staff bonus: a mage's, with a staff, with crafts on; nobody else's
        static const struct item none;
        int tier = rnd(1, 10), level = rnd(1, 130), player = rnd(0, 1), why = rnd(0, 5), same;

        reset();
        it[ITEMS - 1] = none;
        it[ITEMS - 1].flags = why == 1 ? IF_DAGGER : IF_STAFF;
        it[ITEMS - 1].mod_index[1] = -V_STAFF;
        it[ITEMS - 1].mod_value[1] = tier == 1 ? 1 : tier * 10 - 10;
        ch[ME].item[WN_RHAND] = why == 2 ? 0 : ITEMS - 1;
        ch[ME].flags = why == 3 ? CF_USED | CF_PLAYER | CF_MAGE | CF_WARRIOR : why == 4 ? CF_USED | CF_MAGE : CF_USED | CF_PLAYER | CF_MAGE;
        ch[ME].level = level;
        if (player) ch[FOE].flags |= CF_PLAYER;
        else ch[FOE].flags &= ~CF_PLAYER;
        crafts_on = why != 5;
        ch[FOE].value[0][V_IMMUNITY] = imm = rnd(0, 200);
        pwr = rnd(1, 250);
        if (why) {
            same = fireball_damage(ME, FOE, pwr);
            crafts_on = 0;
            if (same != fireball_damage(ME, FOE, pwr)) printf("FAILED staff bonus %d\n", why);
        } else printf("staff %d %d %d %d %d = %d %d\n", tier, level, player, pwr, imm, fireball_damage(ME, FOE, pwr), strike_damage(ME, FOE, pwr));
        crafts_on = 0;
        ch[ME].item[WN_RHAND] = 0;
        reset();
    }

    for (n = 0; n < 1500; n++) { // warcry and freeze as cast: the slow, its time, the damage
        reset();
        ch[ME].value[0][V_WARCRY] = ch[ME].value[0][V_FREEZE] = pwr = rnd(1, 250);
        ch[FOE].value[0][V_IMMUNITY] = imm = atleast(0, pwr + rnd(-90, 90));
        ch[ME].value[1][V_DURATION] = 1;
        ch[ME].value[0][V_DURATION] = rnd(1, 200); // changes neither
        act_warcry(ME);
        in = spell_item(FOE, IDR_WARCRY);
        dam = hits ? hit[0].dam : 0;
        for (dur = 0; spell_item(FOE, IDR_WARCRY); dur++) tick(1);
        printf("warcry %d %d = %d %d %d %d\n", pwr, imm, in ? it[in].mod_value[0] : 0, in ? it[in].mod_value[4] : 0, dam, dur);
        act_freeze(ME);
        in = spell_item(FOE, IDR_FREEZE);
        for (dur = 0; spell_item(FOE, IDR_FREEZE); dur++) tick(1);
        printf("freeze %d %d = %d %d\n", pwr, imm, in ? it[in].mod_value[0] : 0, dur);
    }

    // a second, equal warcry or freeze after 5 or 3 s: does it start the time again?
    reset();
    ch[ME].value[0][V_WARCRY] = ch[ME].value[0][V_FREEZE] = ch[FOE].value[0][V_IMMUNITY] = 100;
    act_warcry(ME);
    tick(120);
    act_warcry(ME);
    for (dur = 0; spell_item(FOE, IDR_WARCRY); dur++) tick(1);
    act_freeze(ME);
    tick(72);
    act_freeze(ME);
    for (n = 0; spell_item(FOE, IDR_FREEZE); n++) tick(1);
    printf("recast_left = %d %d\n", dur, n);

    // reach: how far each area goes along the four directions
    for (k = 0; k < 4; k++) {
        for (m = 1; m <= 12; m++) {
            int x = 100 + (k == 0) * m - (k == 1) * m, y = 100 + (k == 2) * m - (k == 3) * m, r[4];

            reset();
            map[101 + 100 * MAXMAP].ch = 0;
            map[101 + 100 * MAXMAP].flags = 0;
            place(FOE, x, y);
            ch[ME].value[0][V_WARCRY] = ch[ME].value[0][V_FREEZE] = ch[ME].value[0][V_FIRE] = ch[ME].value[0][V_FLASH] = 100;
            act_warcry(ME);
            r[0] = hits > 0;
            act_freeze(ME);
            r[1] = spell_item(FOE, IDR_FREEZE) != 0;
            hits = 0;
            act_firering(ME);
            r[2] = hits > 0;
            hits = 0;
            act_flash(ME);
            tick(20);
            r[3] = hits > 0;
            printf("reach %d %d = %d %d %d %d\n", k, m, r[0], r[1], r[2], r[3]);
        }
    }

    for (n = 0; n < 600; n++) { // fireball in flight and fire ring: damage and arguments
        reset();
        ch[ME].value[0][V_FIRE] = pwr = rnd(1, 250);
        ch[FOE].value[0][V_IMMUNITY] = imm = atleast(0, pwr + rnd(-90, 90));
        raised = rnd(0, 1) * rnd(60, 110); // the level of a demon of dense pents, 0: somebody else
        if ((dense = raised > 0)) ch[FOE].level = raised;
        else ch[FOE].level = 100;
        map[101 + 100 * MAXMAP].ch = 0;
        map[101 + 100 * MAXMAP].flags = 0;
        k = rnd(1, 20);
        place(FOE, 100 + k, 100);
        ch[ME].act1 = 100 + k;
        ch[ME].act2 = 100;
        act_fireball(ME);
        for (dur = 0; !hits && dur < 60; dur++) tick(1);
        cnt = foe_hits(&dam);
        printf("fireball %d %d %d %d = %d %d %d %d %d %d\n", pwr, imm, k, raised, cnt, dam, hit[0].armordiv, hit[0].armorper, hit[0].shieldper, dur);
        reset();
        ch[ME].value[0][V_FIRE] = pwr;
        ch[FOE].value[0][V_IMMUNITY] = imm;
        ch[FOE].level = raised ? raised : 100;
        act_firering(ME);
        dense = 0;
        cnt = foe_hits(&dam);
        printf("firering %d %d %d = %d %d %d %d %d\n", pwr, imm, raised, cnt, dam, hit[0].armordiv, hit[0].armorper, hit[0].shieldper);
    }

    for (n = 0; n < 3000; n++) { // Pulse from the cast to what it hits, does and brings
        int life, has, mana, cost, far, player, shown, automatic;

        reset();
        dense = rnd(0, 9) != 0;
        if ((player = !rnd(0, 9))) ch[FOE].flags |= CF_PLAYER, dense = 0;
        ch[ME].value[0][V_PULSE] = pwr = rnd(1, 300);
        ch[FOE].value[0][V_IMMUNITY] = imm = atleast(0, pwr + rnd(-60, 60));
        ch[FOE].value[0][V_HP] = life = rnd(1, 120);
        ch[FOE].hp = has = rnd(1, life * POWERSCALE);
        ch[ME].value[0][V_MANA] = 100;
        ch[ME].mana = mana = rnd(POWERSCALE, 100 * POWERSCALE);
        map[101 + 100 * MAXMAP].ch = 0;
        far = rnd(1, 3);
        place(FOE, 100 - far, 100 + rnd(-far, far));
        cnt = dense; // a player casts nothing where it can't work
        dense = cnt;
        shown = pulse_finishes(ME, FOE, pulse_cast(ME)) && pulse_reaches(ME, FOE);
        automatic = fight_driver_pulse_value(ME);
        dense = 1;
        do_pulse(ME);
        dense = cnt;
        cost = mana - ch[ME].mana;
        nobody = 0;
        act_pulse(ME);
        cnt = foe_hits(&dam);
        if (shown != (cnt > 0) || nobody != !cnt) {
            fprintf(stderr, "FAIL Pulse: the client would show %d, the spell slew %d, and said %d times that it slew nobody\n", shown, cnt, nobody);
            exit(1);
        }
        if (automatic && (!cnt || ch[ME].mana < mana)) {
            fprintf(stderr, "FAIL Auto-Pulse wasted mana: %d before, %d after, %d slain\n", mana, ch[ME].mana, cnt);
            exit(1);
        }
        automatics += automatic > 0;
        printf("pulse %d %d %d %d %d %d %d = %d %d %d %d %d %d %d\n", pwr, imm, mana, life, has, far, dense, cost, cnt, cnt ? dam : 0,
               cnt ? hit[0].armordiv : 1, cnt ? hit[0].armorper : 0, cnt ? hit[0].shieldper : 100, ch[ME].mana);
        dense = 0;
    }
    if (automatics < 30) {
        fprintf(stderr, "FAIL Auto-Pulse cast only %d times of 3000\n", automatics);
        exit(1);
    }

    for (n = 0; n < 300; n++) { // a whole flash on 1..6 targets, standing or walking
        int walking = rnd(0, 1), duration = rnd(0, 1) * rnd(1, 200), pulse;

        reset();
        m = rnd(1, 6);
        ch[ME].value[0][V_FLASH] = pwr = rnd(1, 250);
        ch[ME].value[1][V_DURATION] = duration != 0;
        ch[ME].value[0][V_DURATION] = duration;
        for (k = 0; k < m; k++) {
            ch[FOE + k].flags = CF_USED | CF_NONOTIFY;
            ch[FOE + k].group = 5;
            ch[FOE + k].value[0][V_IMMUNITY] = imm = atleast(0, pwr + (k ? 0 : rnd(-90, 90)));
            if (k) place(FOE + k, 100 - k % 4, 98 + k);
        }
        imm = ch[FOE].value[0][V_IMMUNITY];
        ch[ME].action = walking ? AC_WALK : AC_IDLE;
        act_flash(ME);
        for (dur = 0; spell_item(ME, IDR_FLASH); dur++) tick(1);
        cnt = foe_hits(&dam);
        for (k = hits - 1, pulse = 0; k >= 0 && !pulse; k--)
            if (hit[k].cn == FOE) pulse = hit[k].dam;
        printf("flash %d %d %d %d %d = %d %d %d %d %d %d\n", pwr, imm, m, walking, duration, dur, cnt, pulse, hit[0].armordiv, hit[0].armorper, hit[0].shieldper);
    }

    for (k = 2; k <= 25; k++) { // a ball flying at a target n tiles away: how many pulses, a player's and a monster's
        int stops = k > 13;

        n = stops ? k - 12 : k;
        reset();
        if (stops) ch[ME].flags &= ~CF_PLAYER, ch[ME].group = 1;
        ch[ME].value[0][V_FLASH] = 100;
        map[101 + 100 * MAXMAP].ch = 0;
        map[101 + 100 * MAXMAP].flags = 0;
        place(FOE, 100 - n, 100);
        ch[ME].act1 = 100 - n;
        ch[ME].act2 = 100;
        act_ball(ME);
        tick(130);
        printf("ball %d %d = %d\n", n, stops, hits);
    }

    for (n = 0; n < 1000; n++) { // bless: strength and time
        int bless = rnd(1, 250), duration = rnd(0, 1) * rnd(1, 200);

        reset();
        ch[ME].value[0][V_BLESS] = bless;
        ch[ME].value[1][V_DURATION] = duration != 0;
        ch[ME].value[0][V_DURATION] = duration;
        ch[ME].act1 = ME;
        act_bless(ME, 0);
        in = spell_item(ME, IDR_BLESS);
        printf("bless %d %d = %d %d\n", bless, duration, it[in].mod_value[0], *(int *)it[in].drdata - ticker);
    }

    for (n = 0; n < 600; n++) { // heal and magic shield, from the cast to the last tick
        int heal = rnd(1, 200), mana = rnd(0, 250000), ms = rnd(1, 200), have = rnd(0, 100) * ms * 5, ok, hp;

        reset();
        ch[ME].value[0][V_HP] = 2000;
        ch[ME].value[0][V_HEAL] = heal;
        ch[ME].value[0][V_MAGICSHIELD] = ms;
        ch[ME].mana = mana;
        ok = do_heal(ME, ME);
        k = mana - ch[ME].mana;
        hp = ch[ME].hp;
        if (ok) act_heal(ME, 0);
        tick(200);
        printf("heal %d %d = %d %d\n", heal, mana, k, ch[ME].hp - hp);
        ch[ME].mana = mana;
        ch[ME].lifeshield = have;
        ok = do_magicshield(ME);
        k = mana - ch[ME].mana;
        if (ok) act_magicshield(ME);
        printf("magicshield %d %d %d = %d %d\n", ms, mana, have, k, ch[ME].lifeshield - have);
        // a potion over a running one
        dam = rnd(1, 64) * 1000;
        cnt = rnd(1, 64) * 1000;
        heal_someone(ME, dam, 0, 0);
        tick(20);
        heal_someone(ME, cnt, 0, 0);
        printf("heal_replaces %d %d = %d\n", cnt, dam, *(int *)(it[spell_item(ME, IDR_HEAL)].drdata + 8) == cnt);
    }
}

static void test_actions(void) {
    static const char *mode[3] = {"normal", "fast", "stealth"};
    int n, s, m, dx, t;

    for (n = 0; n < 600; n++) { // what each action costs and how long it takes
        s = rnd(-150, 400);
        m = n % 3;
#define ACTION(name, call)                                                                                        \
    do {                                                                                                          \
        reset();                                                                                                  \
        ch[ME].value[0][V_SPEED] = s;                                                                             \
        ch[ME].speed_mode = m;                                                                                    \
        ch[ME].mana = ch[ME].endurance = 100000;                                                                  \
        ch[ME].value[0][V_BLESS] = ch[ME].value[0][V_FREEZE] = ch[ME].value[0][V_FIRE] = 50;                      \
        ch[ME].value[0][V_FLASH] = ch[ME].value[0][V_WARCRY] = 50;                                                \
        if (!(call)) printf("FAILED %s\n", name);                                                                 \
        printf("action %s %d %s = %d %d %d\n", name, s, mode[m], ch[ME].duration, 100000 - ch[ME].mana, 100000 - ch[ME].endurance); \
    } while (0)
        ACTION("attack", do_attack(ME, DX_RIGHT, FOE));
        ACTION("bless", do_bless(ME, ME));
        ACTION("freeze", do_freeze(ME));
        ACTION("fireball", do_fireball(ME, 110, 100));
        ACTION("firering", do_fireball(ME, 100, 100));
        ACTION("flash", do_flash(ME));
        ACTION("ball", do_ball(ME, 100, 110)); // with an enemy right beside him, past whom it flies
        ACTION("warcry", do_warcry(ME));
        dense = 1;
        ACTION("pulse", (ch[ME].value[0][V_PULSE] = 50, do_pulse(ME)));
        dense = 0;
        for (t = 0; t < TERRAIN_COUNT; t++) {
            for (dx = 0; dx < 2; dx++) {
                reset();
                ch[ME].value[0][V_SPEED] = s;
                ch[ME].speed_mode = m;
                ch[ME].endurance = 100000;
                map[100 + 100 * MAXMAP].terrain = t;
                if (!do_walk(ME, dx ? DX_LEFTUP : DX_LEFT)) printf("FAILED walk\n");
                printf("step %d %s %d %s = %d %d\n", s, mode[m], dx, terrain_name(t), ch[ME].duration, 100000 - ch[ME].endurance);
            }
        }
    }

    for (n = 0; n < 200; n++) { // fireballs or fire rings as fast as the game lets one cast
        int start = 0, shots = 0, ring = n & 1;

        reset();
        s = rnd(-150, 700);
        ch[ME].value[0][V_SPEED] = s;
        ch[ME].value[0][V_FIRE] = 50;
        ch[ME].mana = 10000000;
        for (t = 0; shots < 11 && t < 5000; t++) {
            ticker++;
            tick_timer();
            if (ch[ME].duration && ++ch[ME].step >= ch[ME].duration) { // as in tick_char
                m = ch[ME].action;
                act(ME);
                if ((m == AC_FIREBALL1 || m == AC_FIRERING) && !shots++) start = t;
                if (ch[ME].step) ch[ME].duration = ch[ME].step = ch[ME].action = 0;
            }
            if (!ch[ME].duration) do_fireball(ME, 100, ring ? 100 : 90);
        }
        printf("fireball_period %d %d = %d\n", s, ring, (t - 1 - start) / 10);
    }

    for (n = 0; n < 500; n++) { // regeneration
        reset();
        ch[ME].value[0][V_HP] = ch[ME].value[0][V_MANA] = ch[ME].value[0][V_ENDURANCE] = 2000;
        ch[ME].hp = 1000;
        ch[ME].value[0][V_REGENERATE] = rnd(0, 1) * rnd(1, 200);
        ch[ME].value[0][V_MEDITATE] = rnd(0, 1) * rnd(1, 200);
        do_idle(ME, TICKS);
        t = rnd(90, 102); // 96 ticks of waiting are not enough, 97 are
        ch[ME].regen_ticker = ticker - t;
        act_idle(ME); // endurance
        ticker -= t;
        regen_reset(ME);
        ticker += t;
        for (m = 0; m < TICKS; m++) regen_tick(ME); // hp and mana, regen.h
        printf("rest %d %d %d = %d %d %d\n", ch[ME].value[0][V_REGENERATE], ch[ME].value[0][V_MEDITATE], t, ch[ME].hp - 1000, ch[ME].mana, ch[ME].endurance);
    }
}

static void test_stealth(void) {
    int n, k, per, ste, dx, dy, light, infra, mode, cnt, foes, slow;

    for (n = 0; n < 12000; n++) {
        if (n % 100 == 0) reset();
        per = rnd(0, 300);
        dx = rnd(-15, 15);
        dy = rnd(-15, 15);
        ste = atleast(1, per + 65 - rnd(-80, 250));
        light = rnd(0, 3) ? rnd(0, 40) : 255;
        infra = !rnd(0, 4);
        mode = rnd(0, 5) ? SM_STEALTH : SM_NORMAL;
        dlight = 0;
        ch[FOE].x = 100 + dx;
        ch[FOE].y = 100 + dy;
        map[ch[FOE].x + ch[FOE].y * MAXMAP].light = light;
        ch[ME].value[0][V_PERCEPT] = per;
        ch[FOE].value[0][V_STEALTH] = ste;
        ch[FOE].speed_mode = mode;
        ch[ME].flags = CF_USED | CF_PLAYER | CF_NONOTIFY | (infra ? CF_INFRAVISION : 0);
        printf("sees %d %d %d %d %d %d = %d\n", per, mode == SM_STEALTH ? ste : 0, dx, dy, light, infra, char_see_char_nolos(ME, FOE));
    }

    for (n = 0; n < 60; n++) { // walking away, 4000 tries each
        int p[4] = {0};

        reset();
        foes = rnd(1, 4);
        slow = rnd(0, 1);
        ch[ME].value[0][V_STEALTH] = ste = rnd(1, 200);
        for (k = 0; k < foes; k++) ch[FOE + k].value[0][V_PERCEPT] = p[k] = rnd(5, 100);
        if (slow) {
            ch[ME].item[12] = __wrap_create_item("freeze_spell");
            it[ch[ME].item[12]].driver = IDR_FREEZE;
        }
        for (k = cnt = 0; k < 4000; k++) {
            int i;
            for (i = 0; i < foes; i++) {
                ch[FOE + i].flags = CF_USED;
                ch[FOE + i].action = AC_ATTACK1;
                ch[FOE + i].act1 = ME;
                ch[ME].enemy[i] = FOE + i;
            }
            ch[ME].escape_timer = 0;
            cnt += char_can_flee(ME);
        }
        printf("escape %d %d %d %d %d %d = %d\n", ste, slow, p[0], p[1], p[2], p[3], cnt);
    }
}

int main(void) {
    ch = calloc(CHARS, sizeof(*ch));
    it = calloc(ITEMS, sizeof(*it));
    map = calloc(MAXMAP * MAXMAP, sizeof(*map));
    con = calloc(4, sizeof(*con));
    srand(1);
    nolimit_on = getenv("NOLIMIT") != NULL; // then the check wants SKILL_SCALE=250
    init_effect();
    init_timer();

    test_tables();
    test_values();
    test_melee();
    test_hurt();
    test_spells();
    test_actions();
    test_stealth();
    printf("end = 1\n");
    return 0;
}
