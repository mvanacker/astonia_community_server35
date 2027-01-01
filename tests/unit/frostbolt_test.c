/*
 * Frostbolt and its aura: ef_frostbolt() and what belongs to it, cut out of
 * src/classfight.c, with the real effect.c, los.c, lordbody.c and
 * classskill.c on an empty map. What its slow does is in classskill_test.c.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "server.h"
#include "effect.h"
#include "los.h"
#include "lordbody.h"
#include "classskill.h"
#include "classfight.h"

enum { MAGE = 1,
       LORD,
       LORD2,
       DEMON,
       DEMON2,
       PARTY,
       CHARS };
#define EFFECTS 20
#define X 100 // where the lord stands
#define Y 100

struct map *map;
struct character *ch;
struct effect *ef;
struct item *it;
int maxchars = CHARS, maxeffect = EFFECTS, ticker = 1000, areaID = 4;
int mem_usage;
static int hits[CHARS], lost[CHARS], slows[CHARS], failed, checks;
#undef calloc // server.h forbids it

int init_effect(void);

// ---- what effect.c and los.c need ----
void *xcalloc(size_t size, int ID) { return calloc(1, size); }
int elog(const char *format, ...) { return printf("FAIL elog: %s\n", format), failed++, 0; }
int xlog(const char *format, ...) { return 0; }
int dlog(int cn, int in, const char *format, ...) { return 0; }
int log_char(int cn, int type, int dat1, const char *format, ...) { return 0; }
unsigned long long prof_start(int task) { return 0; }
void prof_stop(int task, unsigned long long cycle) {}
void add_effect_light(int fn) {}
void remove_effect_light(int fn) {}
void set_sector(int x, int y) {}
void sound_area(int x, int y, int type) {}
void update_char(int cn) {}
void destroy_item(int in) {}
int edemon_reduction(int cn, int str) { return str; }
int get_char_clan(int cn) { return 0; }
int clan_alliance_self(int c1, int c2) { return 0; }
int is_visible(int cn, int co) { return 1; }
int char_see_char(int cn, int co) { return 1; }
int char_see_char_nolos(int cn, int co) { return 1; }
int can_attack(int cn, int co) { return cn != co; }
void regen_fight(int cn, int co) {}
static int immunity_of(int cn) { return 50; }
static int slowed(int co) { return 0; } // so that every full hit is as strong
static void frost(int co, int str) { slows[co]++; }
int party_spares(int cn, int co) { return co == PARTY; }
int fireball_damage(int cn, int co, int str) { return 1000; }
int strike_damage(int cn, int co, int str) { return 100000; }
int staff_damage(int cn, int co, int dam) { return dam; }
int hurt(int cn, int dam, int cc, int armordiv, int armorper, int shieldper) {
    hits[cn]++;
    lost[cn] += dam;
    return 0;
}

#include "frost_cut.inc" // sees_tile() and everything from frost_may() to ef_frostbolt()

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    failed++;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
}

static void holds(const char *what, int x, int y, int ok) {
    checks++;
    if (ok) return;
    failed++;
    printf("FAIL %s (%d,%d)\n", what, x, y);
}

static void put(int cn, int x, int y) {
    if (ch[cn].x) {
        map[ch[cn].x + ch[cn].y * MAXMAP].ch = 0;
        map[ch[cn].x + ch[cn].y * MAXMAP].flags &= ~MF_TMOVEBLOCK;
    }
    ch[cn].x = x;
    ch[cn].y = y;
    ch[cn].serial = cn + 50;
    ch[cn].flags = CF_USED;
    if (!x) return;
    map[x + y * MAXMAP].ch = cn;
    map[x + y * MAXMAP].flags |= MF_TMOVEBLOCK;
}

static void wall(int x, int y) { map[x + y * MAXMAP].flags |= MF_MOVEBLOCK | MF_SIGHTBLOCK; }

static void clear(void) {
    int cn;

    for (cn = 1; cn < CHARS; cn++) put(cn, 0, 0);
    memset(map, 0, sizeof(struct map) * MAXMAP * MAXMAP);
    reset_los_for_char(0);
}

// throws it, and returns how many ticks it flew
static int fly(int fn, int most) {
    int serial = ef[fn].serial, t;

    memset(hits, 0, sizeof(hits));
    memset(lost, 0, sizeof(lost));
    memset(slows, 0, sizeof(slows));
    for (t = 0; t < most && ef[fn].type && ef[fn].serial == serial; t++) {
        ticker++;
        tick_effect();
    }
    return t;
}

static int bolt(int fx, int fy, int tx, int ty) {
    int fn;

    put(MAGE, fx, fy);
    fn = create_fireball(MAGE, fx, fy, tx, ty, 50);
    ef[fn].type = EF_FROSTBOLT;
    ef[fn].stop = ticker + FROST_RANGE + 1;

    return fly(fn, 30);
}

static int full(void) { return frost_damage(50, 50, 0); }
static int part(void) { return full() * FROST_AURA / 100; }

// 2: hit by the bolt, 1: chilled by its aura, 0: nothing, -1: something that must not be
static int got(int cn) {
    if (!hits[cn]) return slows[cn] ? -1 : 0;
    if (hits[cn] != 1 || slows[cn] != 1) return -1;
    return lost[cn] == full() ? 2 : lost[cn] == part() ? 1
                                                       : -1;
}

// one demon everywhere, a bolt past him or at him: he gets the hit, the aura or nothing, never two
static void test_once(void) {
    int x, y, ty, n, dx, dy, px, py, want, seen[3] = {0, 0, 0};

    for (ty = -4; ty <= 4; ty += 2) {
        for (y = -7; y <= 7; y++) {
            for (x = -3; x <= 14; x++) {
                if (!x && !y) continue;
                clear();
                put(DEMON, X + x, Y + y);
                bolt(X, Y, X + 8, Y + ty);

                want = 0;
                px = X * 1024 + 512, py = Y * 1024 + 512;
                for (n = 0; n < 2 * FROST_RANGE && want < 2; n++) {
                    px += 512, py += ty * 512 / 8;
                    dx = abs(px / 1024 - X - x), dy = abs(py / 1024 - Y - y);
                    if (px / 1024 == X) continue; // still over its caster
                    if (!dx && !dy) want = 2;
                    else if (max(dx, dy) <= FROST_AURA_RANGE) want = 1;
                }
                holds("hit, chilled or neither, once", x * 100 + y, ty, got(DEMON) == want);
                seen[want]++;
            }
        }
    }
    holds("all three happened", seen[2], seen[1], seen[0] > 100 && seen[1] > 100 && seen[2] > 20);
}

static void test_who(void) {
    clear();
    put(DEMON, X + 4, Y); // in its way
    put(DEMON2, X + 3, Y + 2);
    put(PARTY, X + 3, Y - 1);
    bolt(X, Y, X + 8, Y);
    expect("the first in its way is hit", got(DEMON), 2);
    expect("who stands beside gets the aura", got(DEMON2), 1);
    expect("the party is spared", hits[PARTY] + slows[PARTY], 0);
    expect("its caster too", hits[MAGE] + slows[MAGE], 0);

    clear();
    put(DEMON, X + 4, Y);
    put(DEMON2, X + 8, Y);
    bolt(X, Y, X + 8, Y);
    expect("it stops at the first", got(DEMON), 2);
    expect("and never comes to who stands behind", got(DEMON2), 0);

    clear();
    put(PARTY, X + 4, Y);
    put(DEMON, X + 5, Y + 1);
    put(DEMON2, X + 7, Y);
    bolt(X, Y, X + 8, Y);
    expect("friends stop it as today", hits[PARTY], 0);
    expect("the aura came as far as the friend", got(DEMON), 1);
    expect("and no further", got(DEMON2), 0);

    clear();
    put(DEMON, X + 4, Y + 1);
    bolt(X, Y, X + 8, Y);
    expect("one bolt", got(DEMON), 1);
    bolt(X, Y, X + 8, Y);
    expect("the next one chills him again", got(DEMON), 1);
}

static void test_walls(void) {
    int n;

    clear();
    for (n = 0; n < 15; n++) wall(X + n, Y + 1);
    put(DEMON, X + 4, Y + 2);
    bolt(X, Y, X + 8, Y);
    expect("not through a wall", got(DEMON), 0);

    clear();
    wall(X + 5, Y);
    put(DEMON, X + 4, Y + 1);
    put(DEMON2, X + 7, Y);
    bolt(X, Y, X + 8, Y);
    expect("a wall stops it, those before it had the aura", got(DEMON), 1);
    expect("those behind it nothing", got(DEMON2), 0);
}

static void test_lord(void) {
    clear();
    put(LORD, X + 6, Y);
    lordbody_add(LORD);
    bolt(X, Y, X + 6, Y);
    expect("a lord is hit, without the aura", got(LORD), 2);
    bolt(X, Y, X + 6, Y + 1);
    expect("also past his centre", got(LORD), 2);
    bolt(X, Y - 4, X + 9, Y - 4);
    expect("the aura reaches his 5x5", got(LORD), 1);
    bolt(X, Y - 5, X + 9, Y - 5);
    expect("no further", got(LORD), 0);
}

int main(void) {
    map = calloc(MAXMAP * MAXMAP, sizeof(struct map));
    ch = calloc(CHARS, sizeof(struct character));
    it = calloc(2, sizeof(struct item));
    init_los();
    init_effect();

    test_once();
    test_who();
    test_walls();
    test_lord();

    printf("frostbolt: %d checks, %d failures\n", checks, failed);
    return failed ? 1 : 0;
}
