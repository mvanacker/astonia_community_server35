"""Lightning Balls and Flash against the game's own code: ef_ball, check_strike_near and add_strike are cut out of
src/effect.c and run next to fight.c, several balls and a Flash at once. Then what aiming past somebody brings.
Run: python tools/meta/ball_test.py"""

import ctypes
import os
import re
import subprocess
import sys
import tempfile

import engine as e

sys.path.insert(0, os.path.join(e.HERE, '..', 'builds'))
import combat as k

SRC = open(os.path.join(e.HERE, '..', '..', 'src', 'effect.c'), encoding='latin-1').read().replace('\r\n', '\n')


FROST = open(os.path.join(e.HERE, '..', '..', 'src', 'classfight.c'), encoding='latin-1').read().replace('\r\n', '\n')


def cut(name, src=SRC): return re.search(rf'^(?:static )?\w+ {name}\([^\n]*\) \{{\n.*?^\}}\n', src, re.M | re.S)[0]


CODE = r'''
#include <stdio.h>
#include <stdlib.h>
static unsigned char walls[64][64];
#define WALL(x, y) walls[y][x]
#include "fight.c"
#define shot_tile game_shot_tile
#define MAXMAP 64
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define STRIKE_RANGE 3
enum { EF_BALL = 1, EF_STRIKE, MF_TMOVEBLOCK = 1, MF_FIRETHRU = 2, MF_MOVEBLOCK = 4, AC_WALK = 1, CF_EDEMON = 2, V_DEMON = 0, CF_PLAYER = 4, MF_ARENA = 8, MF_CLAN = 16 };
struct { int flags, serial, x, y, tox, toy, action, ef[4], value[2][1]; } ch[8];
struct { int type, cn, sercn, stop, x, y, lx, ly, frx, fry, tox, toy, strength, light, field_cnt, m[64], number_of_enemies, show; } ef[4096];
struct { int flags, ch; } map[MAXMAP * MAXMAP];
static int ticker, raw, lost;
static int alloc_effect(int t) { for (int n = 1; n < 4096; n++) if (!ef[n].type) return memset(&ef[n], 0, sizeof(ef[n])), ef[n].type = t, n; return 0; }
static void free_effect(int n) { ef[n].type = 0; }
static void remove_effect(int n) { (void)n; }
static void set_effect_map(int n, int x, int y) { (void)n, (void)x, (void)y; }
static void set_sector(int x, int y) { (void)x, (void)y; }
static void sound_area(int x, int y, int s) { (void)x, (void)y, (void)s; }
static void add_effect_char(int fn, int cn) { for (int n = 0; n < 4; n++) if (!ch[cn].ef[n]) { ch[cn].ef[n] = fn; return; } }
static int lordbody_is(int co) { (void)co; return 0; }
static int lordbody_next(int *n) { (void)n; return 0; }
static int lordbody_reached(int co, int x, int y, int r) { (void)co, (void)x, (void)y, (void)r; return 0; }
static int lordbody_crossed(int cn, int co, int a, int b, int c, int d) { (void)cn, (void)co, (void)a, (void)b, (void)c, (void)d; return 0; }
static int lordbody_stops(int cn, int a, int b, int c, int d) { (void)cn, (void)a, (void)b, (void)c, (void)d; return 0; }
static int may_strike(int cn, int co) { return cn != co; }
static int can_attack(int cn, int co) { return cn != co; }
static int party_spares(int cn, int co) { (void)cn, (void)co; return 0; }
static int los_can_see(int cn, int x, int y, int tx, int ty, int m) { (void)cn; return imax(iabs(x - tx), iabs(y - ty)) < m - 1; }
static int strike_damage(int a, int b, int s) { (void)a, (void)b, (void)s; return raw; }
#define hurt(cn, dam, cc, div, per, shield) (lost += (dam))
'''
FLY = r'''
struct aura { int had; };
static struct aura one;
static int bolts, ended;
static struct aura *aura_of(int fn) { (void)fn; return &one; }
static int aura_hits(struct aura *a, int co) { (void)co; return !a->had++; }
static void aura_passes(struct aura *a, int cn, int x, int y) { (void)a, (void)cn, (void)x, (void)y; }
static void aura_chills(struct aura *a, int fn, int x, int y, int end) { (void)a, (void)fn, (void)x, (void)y; ended |= end; }
static void game_frost_hit(int fn, int co, int percent) { (void)fn; if (co == 2 && percent == 100) bolts = ticker; }
static void remove_effect_map(int fn, int m) { (void)fn, (void)m; }
static int fire_map_block(int m) { return map[m].flags & (MF_TMOVEBLOCK | MF_MOVEBLOCK); }
static void ef_fireball_set(int fn, int x, int y) { (void)fn; if (map[x + y * MAXMAP].ch == 2) bolts = ticker; }
static int lordbody_blast(int co, int x, int y, int a, int b) { (void)co, (void)x, (void)y, (void)a, (void)b; return 0; }
static void ef_fireball_hit(int fn, int co) { (void)fn, (void)co; }
static int create_explosion(int a, int b) { (void)a, (void)b; return 0; }
static void add_explosion(int fn, int x, int y) { (void)fn, (void)x, (void)y; }
static int bolt_target(int fn, int lord, int m) { (void)fn, (void)lord; return map[m].ch; }
#define frost_hit game_frost_hit
'''
MAIN = r'''
#undef hurt
#undef frost_hit
#undef shot_tile
/* n throws of one or more balls, and a Flash, at somebody who stands still: largest difference in damage */
int compare(const int32_t *r, const Fighter *a, const Fighter *b, int n, int *most) {
    int worst = 0;
    srand(7);
    *most = 0;
    for (int q = 0; q < n; q++) {
        static Fight g;
        memset(&g, 0, sizeof(g)), memset(ch, 0, sizeof(ch)), memset(ef, 0, sizeof(ef)), memset(map, 0, sizeof(map));
        g.r = r, g.strike = r[R_STRIKE], g.n = 2;
        static double st[2 * NS];
        g.stat = st;
        int size = r[R_SIZE];
        memset(walls, 0, sizeof(walls));
        for (int k = rand() % 2 * rand() % 12; k > 0; k--) walls[1 + rand() % size][1 + rand() % size] = 1;
        for (int y = 0; y < MAXMAP; y++) for (int x = 0; x < MAXMAP; x++) if (x < 1 || y < 1 || x > size || y > size || walls[y][x]) map[x + y * MAXMAP].flags = MF_MOVEBLOCK;
        for (int i = 0; i < 2; i++) {
            Char *c = &g.c[i];
            c->f = i ? b : a, c->team = i, c->act = IDLE, c->hp = 1000000000;
            do c->x = 1 + rand() % size, c->y = 1 + rand() % size; while (walls[c->y][c->x] || (i && c->x == g.c[0].x && c->y == g.c[0].y));
            ch[i + 1].flags = 1 | (i && r[R_PIERCE] ? 0 : CF_PLAYER), ch[i + 1].tox = ch[i + 1].toy = 0, ch[i + 1].x = c->x, ch[i + 1].y = c->y, map[c->x + c->y * MAXMAP].ch = i + 1, map[c->x + c->y * MAXMAP].flags = MF_TMOVEBLOCK;
        }
        if (rand() % 2) { // he is on his way to a tile beside him
            Char *o = &g.c[1];
            int x = o->x + rand() % 3 - 1, y = o->y + rand() % 3 - 1;
            if (x >= 1 && y >= 1 && x <= size && y <= size && !walls[y][x] && !(x == o->x && y == o->y) && !(x == g.c[0].x && y == g.c[0].y))
                o->act = WALK, o->tox = ch[2].tox = x, o->toy = ch[2].toy = y, map[x + y * MAXMAP].flags |= MF_TMOVEBLOCK;
        }
        Char *c = &g.c[0];
        int walks = rand() % 2, balls = 1 + rand() % 5, flash = rand() % 2, fn2 = 0, near = 0;
        c->act = walks ? WALK : IDLE, c->tox = c->x, c->toy = c->y, ch[1].action = walks ? AC_WALK : 0;
        raw = spell_raw((*a)[0][FLASH], immunity(&g.c[1]), r[R_FLASHDMG]), lost = 0;
        g.tick = ticker = 1000 + rand() % 8;
        if (flash) fn2 = alloc_effect(99), ef[fn2].strength = 0, ef[fn2].cn = 1;
        for (int t = 0; t < 400; t++, g.tick++, ticker++) {
            if (t % 24 == 0 && t / 24 < balls) {
                do c->ax = c->x + rand() % 17 - 8, c->ay = c->y + rand() % 17 - 8; while (c->ax == c->x && c->ay == c->y);
                if (rand() % 2) ball_past(&g, 0, c->x, c->y, g.c[1].x, g.c[1].y, &c->ax, &c->ay);
                shoot(&g, 0, 1, 0);
                int f = alloc_effect(EF_BALL);
                ef[f].cn = 1, ef[f].strength = 7, ef[f].frx = c->x, ef[f].fry = c->y, ef[f].tox = c->ax, ef[f].toy = c->ay, ef[f].stop = ticker + 120;
                ef[f].x = c->x * 1024 + 512, ef[f].y = c->y * 1024 + 512;
            }
            for (int f = 1; f < 64; f++) {
                if (ef[f].type == EF_BALL) ef_ball(f);
                else if (ef[f].type == EF_STRIKE && ticker >= ef[f].stop) {
                    for (int s = 0; s < 4; s++) if (ch[2].ef[s] == f) ch[2].ef[s] = 0;
                    free_effect(f);
                }
            }
            if (flash && t < 120) check_strike_near(fn2, c->x, c->y), strikes(&g, 0, c->x, c->y, (*a)[0][FLASH], &near);
            shots(&g);
        }
        worst = imax(worst, iabs(lost - (1000000000 - g.c[1].hp)));
        *most = imax(*most, lost);
    }
    return worst;
}
// Frostbolts: how many of n hit at another tick than classfight.c says, or hit when they shouldn't; *most: how many hit
int compare_bolts(const int32_t *r, const Fighter *a, const Fighter *b, int n, int *most, int frost) { // frost 0: Fireballs, effect.c
    int worst = 0;
    srand(8);
    *most = 0;
    for (int q = 0; q < n; q++) {
        static Fight g;
        static double st[2 * NS];
        int size = r[R_SIZE];
        memset(&g, 0, sizeof(g)), memset(ch, 0, sizeof(ch)), memset(ef, 0, sizeof(ef)), memset(map, 0, sizeof(map)), memset(walls, 0, sizeof(walls));
        g.r = r, g.strike = r[R_STRIKE], g.n = 2, g.stat = st;
        for (int k = rand() % 2 * rand() % 12; k > 0; k--) walls[1 + rand() % size][1 + rand() % size] = 1;
        for (int y = 0; y < MAXMAP; y++) for (int x = 0; x < MAXMAP; x++) if (x < 1 || y < 1 || x > size || y > size || walls[y][x]) map[x + y * MAXMAP].flags = MF_MOVEBLOCK;
        for (int i = 0; i < 2; i++) {
            Char *c = &g.c[i];
            c->f = i ? b : a, c->team = i, c->act = IDLE, c->hp = 1000000000;
            do c->x = 1 + rand() % size, c->y = 1 + rand() % size; while (walls[c->y][c->x] || (i && c->x == g.c[0].x && c->y == g.c[0].y));
            ch[i + 1].flags = 1 | (i && r[R_PIERCE] ? 0 : CF_PLAYER), ch[i + 1].x = c->x, ch[i + 1].y = c->y, map[c->x + c->y * MAXMAP].ch = i + 1, map[c->x + c->y * MAXMAP].flags = MF_TMOVEBLOCK;
        }
        Char *c = &g.c[0];
        c->ax = g.c[1].x + (rand() % 3 ? 0 : rand() % 5 - 2), c->ay = g.c[1].y + (rand() % 3 ? 0 : rand() % 5 - 2);
        if (c->ax == c->x && c->ay == c->y) continue;
        g.tick = ticker = 1000;
        shoot(&g, 0, 0, frost);
        int f = alloc_effect(99), mine = 0, had = 1000000000;
        ef[f].cn = 1, ef[f].frx = c->x, ef[f].fry = c->y, ef[f].tox = c->ax, ef[f].toy = c->ay, ef[f].stop = ticker + (frost ? FROST_RANGE + 1 : TICKS), ef[f].x = c->x * 1024 + 512, ef[f].y = c->y * 1024 + 512;
        bolts = one.had = 0;
        for (int t = 0; t < 30; t++, g.tick++, ticker++) {
            if (ef[f].type && frost) ef_frostbolt(f);
            else if (ef[f].type) ef_fireball(f);
            shots(&g);
            if (!mine && g.c[1].hp < had) mine = ticker;
        }
        worst += mine != bolts, *most += bolts > 0;
    }
    return worst;
}
int past(const int32_t *r, int dx, int dy) {
    static Fight g;
    int ax, ay;
    g.r = r, g.strike = r[R_STRIKE], g.n = 2;
    g.c[0].x = g.c[0].y = 11, g.c[1].x = 11 + dx, g.c[1].y = 11 + dy;
    return ball_past(&g, 0, 11, 11, 11 + dx, 11 + dy, &ax, &ay);
}
'''
bad = 0


def check(name, ok, got=''):
    global bad
    if not ok: bad += 1
    print('ok  ' if ok else 'FAIL', name, got)


d = tempfile.mkdtemp()
src, lib = os.path.join(e.HERE, '_ball_test.c'), os.path.join(d, 'ball.so')
open(src, 'w', newline='\n').write(CODE + '\n'.join(cut(x) for x in ('ball_map_block', 'shot_by_player', 'shot_tile', 'shot_meets', 'shot_wall', 'shot_corner', 'shot_ends', 'add_strike', 'check_strike_near', 'ball_ends', 'ef_ball')) + FLY + '\n'.join(cut(x) for x in ('fire_char', 'ef_fireball_explode', 'ef_fireball')) + cut('bolt_pierces', FROST) + cut('ef_frostbolt', FROST) + MAIN)
cc = e._compiler()
try: subprocess.run([cc, '-O1', '-w', '-shared', '-o', lib, src] + ([] if os.name == 'nt' else ['-fPIC']), check=True, env=dict(os.environ, PATH=os.path.dirname(cc) + os.pathsep + os.environ['PATH']))
finally: os.remove(src)
LIB = ctypes.CDLL(lib)


def flat(**v):
    row = [v.get(s, 0) for s in e.STATS]
    return e.ints(row * e.ROWS)


mage, still = flat(hp=900, mana=5000, lightning=100), flat(hp=900, immunity=100, endurance=10)
most = ctypes.c_int()
for size in (7, 21):
    for pierce in (0, 1):
        who = 'a monster' if pierce else 'a player'
        worst = LIB.compare(e.rules(size=size, pierce=pierce), mage, still, 3000, ctypes.byref(most))
        check(f'balls and Flash at {who}, field of {size}, with walls: damage as in effect.c', worst == 0 and most.value > 0, f'(most {most.value / 1000:.1f} hp, largest difference {worst / 1000})')
        cold = flat(hp=900, mana=5000, freeze=300)
        worst = LIB.compare_bolts(e.rules(size=size, pierce=pierce, frost_aura=0), cold, still, 3000, ctypes.byref(most), 1)
        check(f'Frostbolts at {who}: they hit when classfight.c says', worst == 0 and most.value > 500, f'({most.value} of 3000 hit, {worst} otherwise)')
    worst = LIB.compare_bolts(e.rules(size=size), flat(hp=900, mana=5000, fire=300), still, 3000, ctypes.byref(most), 0)
    check(f'Fireballs, field of {size}: they hit when effect.c says', worst == 0 and most.value > 500, f'({most.value} of 3000 hit, {worst} otherwise)')
DUMMY = e.policy(dist=-1)
rule = dict(size=21, near=4, far=4, limit=20 * 24, react=0)


def deal(ball, **change):
    x = e.fight(mage, e.policy(ball=ball, dist=4, swing=0, hold=0), still, DUMMY, 300, 1, e.rules(**dict(rule, **change)), True)
    return x['a']['hp'] / x['a']['balls']


one = k.strike_raw(100, 100) * 100 / (25 * 24) / 1000  # hp each 4 ticks, no armor
check('a ball at somebody 4 tiles away', abs(deal(1) / one - 6) < 1, round(deal(1), 2))
check('thrown straight at a monster it flies on and strikes about 14 times', 12.5 < deal(1, pierce=1) / one < 14.5, round(deal(1, pierce=1) / one, 1))
check('past him it strikes for 6.5 to 7 tiles, 8 ticks each', 11 < deal(2) / one < 15, (round(deal(2), 2), 'hits', round(deal(2) / one, 1)))
reach = [LIB.past(e.rules(), x, y) / 4 for x, y in ((1, 0), (1, 1), (4, 0))]  # strikes of the best throw in the open, and of one along a map diagonal from beside him
check('a ball thrown past somebody: 7 strikes from straight beside, more from further off', 6.5 <= reach[0] <= 7.5 and reach[0] < reach[1] < reach[2], reach)
x = [e.fight(mage, e.policy(ball=2, dist=0, swing=0, hold=0), flat(hp=900, immunity=100, endurance=10), DUMMY, 200, 1, e.rules(**dict(rule, near=1, far=1, ball_beside=r)), True)['a'] for r in (0, 1)]
check('from beside him he throws without the old rule, and takes no step', x[0]['balls'] < x[1]['balls'] - 2 and x[1]['steps'] == 0, (x[0]['balls'], x[1]['balls']))
sys.exit(bad > 0)
