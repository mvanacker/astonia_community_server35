/*
 * Demon lords as targets of spells (src/lordbody.h): the real fireballs,
 * lightning balls and Flash (src/effect.c) and the real sight (src/los.c) on
 * an empty map, everything around them stubbed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "server.h"
#include "effect.h"
#include "los.h"
#include "lordbody.h"

enum { MAGE = 1,
       LORD,
       LORD2,
       DEMON,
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
static int hits[CHARS], failed, checks;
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
void ef_frostbolt(int fn) {}
int edemon_reduction(int cn, int str) { return str; }
int get_char_clan(int cn) { return 0; }
int clan_alliance_self(int c1, int c2) { return 0; }
int is_visible(int cn, int co) { return 1; }
int char_see_char(int cn, int co) { return 1; }
int char_see_char_nolos(int cn, int co) { return 1; }
int can_attack(int cn, int co) { return cn != co; }
int party_spares(int cn, int co) { return co == PARTY; }
int fireball_damage(int cn, int co, int str) { return 1000; }
int strike_damage(int cn, int co, int str) { return 100000; }
int hurt(int cn, int dam, int cc, int armordiv, int armorper, int shieldper) {
    hits[cn]++;
    return 0;
}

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
    memset(hits, 0, sizeof(hits));
    reset_los_for_char(0);
    put(LORD, X, Y);
    lordbody_add(LORD);
}

// throws it, and returns how many ticks it flew
static int fly(int fn, int most) {
    int serial = ef[fn].serial, t;

    memset(hits, 0, sizeof(hits));
    for (t = 0; t < most && ef[fn].type && ef[fn].serial == serial; t++) {
        ticker++;
        tick_effect();
    }
    return t;
}

// where something aimed from fx,fy at tx,ty first touches the 3x3, 0: nowhere
static int touch(int fx, int fy, int tx, int ty, int *px, int *py) {
    int dx = tx - fx, dy = ty - fy, most = max(abs(dx), abs(dy)), x = fx * 1024 + 512, y = fy * 1024 + 512, n;

    for (n = 0; n < 48; n++) {
        x += dx * 512 / most;
        y += dy * 512 / most;
        if (abs(x / 1024 - X) <= 1 && abs(y / 1024 - Y) <= 1) {
            *px = x / 1024, *py = y / 1024;
            return n + 1;
        }
    }
    return 0;
}

static int fire(int fx, int fy, int tx, int ty) {
    put(MAGE, fx, fy);
    fly(create_fireball(MAGE, fx, fy, tx, ty, 50), 30);
    return hits[LORD];
}

static int everybody(int cn, int co) { return 1; }

static void test_fireball(void) {
    int x, y, tx, ty, px, py, n, seen = 0;

    // from everywhere around at him and past him: what flies over his body hits him once, what doesn't goes on
    for (y = -7; y <= 7; y++) {
        for (x = -7; x <= 7; x++) {
            if (max(abs(x), abs(y)) < 4) continue;
            for (ty = -3; ty <= 3; ty++) {
                for (tx = -3; tx <= 3; tx++) {
                    if (tx == x && ty == y) continue;
                    clear();
                    n = touch(X + x, Y + y, X + tx, Y + ty, &px, &py) ? 1 : 0;
                    holds("a fireball hits what it flies over, once", x * 100 + y, tx * 100 + ty, fire(X + x, Y + y, X + tx, Y + ty) == n);
                    if (max(abs(tx - x), abs(ty - y)) < 2) continue; // it aims at nobody that close
                    holds("and the driver knows", x * 100 + y, tx * 100 + ty, ishit_fireball(MAGE, X + x, Y + y, X + tx, Y + ty, everybody) == n);
                    seen += n;
                }
            }
        }
    }
    holds("many of them hit", seen, 0, seen > 2000);

    // at himself from everywhere, as close as today: two tiles
    for (y = -10; y <= 10; y++) {
        for (x = -10; x <= 10; x++) {
            if (!x && !y) continue;
            clear();
            holds("aimed at him", x, y, fire(X + x, Y + y, X, Y) == (max(abs(x), abs(y)) >= 2));
        }
    }
}

static void test_near(void) {
    int x, y;

    // whoever stands in the body or beside it can still shoot at others
    for (y = -2; y <= 2; y++) {
        for (x = -2; x <= 2; x++) {
            if (!x && !y) continue;
            clear();
            put(DEMON, X + x * 4, Y + y * 4);
            fire(X + x, Y + y, X + x * 4, Y + y * 4);
            holds("away from him", x, y, hits[DEMON] == 1 && !hits[LORD]);
        }
    }
    clear();
    put(DEMON, X + 1, Y + 6);
    fire(X + 1, Y, X + 1, Y + 6);
    expect("out of his body along his edge", hits[DEMON], 1);
    clear();
    expect("past his centre from beside him", fire(X + 2, Y + 1, X - 6, Y + 1), 1);

    // the blast reaches one tile further than the body
    clear();
    put(DEMON, X + 2, Y);
    expect("a fireball on his neighbour hits him too", fire(X + 9, Y, X + 2, Y), 1);
    expect("and the neighbour", hits[DEMON], 1);
    clear();
    put(DEMON, X + 3, Y);
    expect("one tile further it does not", fire(X + 9, Y, X + 3, Y), 0);
    expect("but the other one", hits[DEMON], 1);

    clear();
    put(PARTY, X + 2, Y);
    fire(X + 9, Y, X + 2, Y);
    expect("the party is spared", hits[PARTY], 0);
}

static void test_walls(void) {
    int n, x, y;

    // he stands right behind a wall: nothing of him shows on the other side
    clear();
    for (n = -10; n <= 10; n++) wall(X + 1, Y + n);
    expect("no tile of him in the wall", lordbody_has(LORD, X + 1, Y, LORD_HITBOX), 0);
    for (y = -2; y <= 2; y++) expect("nor behind it", lordbody_has(LORD, X + 2, Y + y, LORD_HITBOX), 0);
    expect("he still has his own side", lordbody_has(LORD, X - 2, Y + 2, LORD_HITBOX), 1);
    for (x = 2; x <= 5; x++) {
        for (y = -3; y <= 3; y++) {
            holds("no spell reaches him through it", x, y, !lordbody_reached(LORD, X + x, Y + y, STRIKE_RANGE));
            holds("no fireball along it", x, y, !fire(X + x, Y + 9, X + x, Y - 9) && !fire(X + 9, Y + y, X + 2, Y + y));
        }
    }

    // and in front of it: only from his side
    clear();
    for (n = -10; n <= 10; n++) wall(X + 1, Y + n);
    expect("from his own side", fire(X - 1, Y + 9, X - 1, Y - 9), 1);

    // two walls that meet at a corner have no gap
    clear();
    wall(X + 1, Y);
    wall(X, Y + 1);
    expect("not between two walls", lordbody_has(LORD, X + 1, Y + 1, LORD_BODY), 0);
    expect("round one wall", lordbody_has(LORD, X + 1, Y - 1, LORD_BODY), 1);

    // in a corridor one tile wide he is one tile wide
    clear();
    for (n = -10; n <= 10; n++) wall(X + n, Y + 1), wall(X + n, Y - 1);
    expect("down a corridor", fire(X + 9, Y, X, Y), 1);
    expect("he fills none of its walls", lordbody_has(LORD, X + 1, Y + 1, LORD_BODY), 0);
}

static void test_lightning(void) {
    int x, y, fn, d;

    for (y = -7; y <= 7; y++) {
        for (x = -7; x <= 7; x++) {
            d = max(abs(x), abs(y));
            if (!d) continue;
            clear();
            put(MAGE, X + x, Y + y);
            put(DEMON, X + x + 20, Y + y);
            fly(create_flash(MAGE, 50, 9), 8);
            holds("Flash reaches his 5x5 from three tiles", x, y, hits[LORD] == (d <= STRIKE_RANGE + LORD_HITBOX ? 2 : 0));
            put(LORD, X + 50, Y);
            put(DEMON, X + x, Y + y + 3);
            fly(create_flash(MAGE, 50, 9), 8);
            holds("and others from three", x, y, hits[DEMON] == 2);
            put(DEMON, X + x - 4, Y + y);
            fly(create_flash(MAGE, 50, 9), 8);
            holds("not from four", x, y, hits[DEMON] == 0);
        }
    }

    // a ball ends at his body, also past his centre, and strikes him on its way
    clear();
    put(MAGE, X + 9, Y + 1);
    fn = create_ball(MAGE, X + 9, Y + 1, X - 9, Y + 1, 50);
    expect("a ball ends at his edge", fly(fn, 200), 7 * 8 + 4 + 1);
    holds("and strikes once a strike", hits[LORD], 0, hits[LORD] >= 8 && hits[LORD] <= 10);
    holds("the driver counts half tiles up to him", 0, 0, calc_steps_ball(MAGE, X + 9, Y, X, Y) > 9 * 2 - 5 && calc_steps_ball(MAGE, X + 9, Y, X, Y) < 9 * 2 - 2);
    clear();
    put(MAGE, X + 9, Y + 3);
    expect("one that passes flies on", fly(create_ball(MAGE, X + 9, Y + 3, X - 9, Y + 3, 50), 200), 120);
    clear();
    put(MAGE, X + 1, Y);
    expect("from inside him too", fly(create_ball(MAGE, X + 1, Y, X + 9, Y, 50), 200), 120);
}

static void test_others(void) {
    int n, co, cnt;

    // his own fireball leaves him, and hits another lord
    clear();
    put(LORD2, X + 8, Y + 1);
    lordbody_add(LORD2);
    fly(create_fireball(LORD, X, Y, X + 12, Y, 50), 30);
    expect("a lord's own body doesn't stop him", hits[LORD2], 1);
    expect("nor does he hit himself", hits[LORD], 0);

    // both in one blast, each once
    put(LORD2, X + 3, Y);
    put(MAGE, X + 1, Y + 9);
    fly(create_fireball(MAGE, X + 1, Y + 9, X + 1, Y, 50), 30);
    expect("two lords: the first", hits[LORD], 1);
    expect("and the one beside him", hits[LORD2], 1);

    for (n = cnt = 0; (co = lordbody_next(&n));) cnt++;
    expect("two are alive", cnt, 2);
    ch[LORD].flags |= CF_DEAD;
    for (n = cnt = 0; (co = lordbody_next(&n));) cnt += co;
    expect("one dies", cnt, LORD2);
    fire(X + 9, Y + 1, X - 9, Y + 1);
    expect("nothing stops at the dead", hits[LORD], 0);
    ch[LORD2].serial++;
    for (n = cnt = 0; (co = lordbody_next(&n));) cnt++;
    expect("a number used again is no lord", cnt, 0);

    // an ordinary demon stays one tile big
    clear();
    put(DEMON, X + 30, Y);
    fire(X + 39, Y + 1, X + 21, Y + 1);
    expect("past a demon", hits[DEMON], 0);

    // for the eye only: flies over him
    clear();
    expect("a show missile", fly(create_show_missile(EF_FIREBALL, MAGE, X + 9, Y, X - 9, Y, 12), 30), 12);
    expect("hurts nobody", hits[LORD], 0);
}

int main(void) {
    map = calloc(MAXMAP * MAXMAP, sizeof(struct map));
    ch = calloc(CHARS, sizeof(struct character));
    it = calloc(2, sizeof(struct item));
    init_los();
    init_effect();

    test_fireball();
    test_near();
    test_walls();
    test_lightning();
    test_others();

    printf("lordbody: %d checks, %d failures\n", checks, failed);
    return failed ? 1 : 0;
}
