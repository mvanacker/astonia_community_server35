/*
 * The fight engine of the metagame simulator: two teams on an open square
 * field, 24 ticks a second, with the rules of the 3.5 server (each function
 * names its source). Loaded by engine.py. What is simplified is listed in
 * README.md. Values are raw (1000 = 1 point) unless said otherwise.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/classskill.h" // the class picks play by the server's own numbers

#define TICKS 24
#ifndef MAXC // support.c needs more
#define MAXC 16 // fighters in one fight
#endif
#define MAXP 64 // fireballs and lightning balls in the air
#ifndef WALL // islena.c has a room
#define WALL(x, y) 0
#endif
#define ROWS 13 // finals with 0..12 points off WIS INT AGI STR (Warcry)

// finals of a fighter, one row each; the order is engine.STATS
enum { HP, END, MANA, ARMOR, WEAPON, OFFENSE, DEFENSE, SPEED, IMMUNITY, SHIELD, FLASH, FIRE, FREEZE, WARCRY, HEAL,
       DURATION, MEDITATE, REGEN, STEALTH, PERCEPT, RAGE, WHIRL, CHARGE, BANNER, FIGHT, SURROUND, NSTAT };
// how a fighter plays; the order is engine.POLICY
enum { P_SHIELD, P_HEAL, P_FREEZE, P_WARCRY, P_FLASH, P_FIRE, P_BALL, P_RING, P_DIST, P_RESERVE, P_FAST, P_SWING, P_HOLD, P_FROST, P_WHIRL, P_CHARGE, P_BANNER,
       P_ORDER, P_COLDORDER, P_COLDDIST, P_DRINKHP, P_DRINKMANA, P_REFILL, P_RESTDIST, P_SHMANA, P_POOL, NPOL }; // see decide(); 0 is always the plain way
// the rules of the fight; the order is engine.RULES
enum { R_SIZE, R_NEAR, R_FAR, R_LIMIT, R_REACT, R_POTIONS, R_POTHP, R_POTMANA, R_POTEND, R_FIRECOST, R_FLASHCOST,
       R_FREEZECOST, R_WARCRYCOST, R_FIREDMG, R_FLASHDMG, R_HEALPART, R_HEALSLOT, R_FREEZETIME, R_WARCRYTIME,
       R_HP, R_HOLD, R_REGENWAIT, R_CLASS, R_FROSTAURA, R_STRIKE, R_BALLBESIDE, R_PIERCE, R_SCALE, R_ESCAPE, NRULE };

typedef int32_t Fighter[ROWS][NSTAT];
enum { IDLE, WALK, ATTACK, FIRE1, FIRE2, BALL1, BALL2, FLASHC, RING, FREEZEC, WARCRYC, SHIELDC, HEALC, FROST1, FROST2, WHIRLC, CHARGEC, BANNERC, DEAD };

typedef struct {
    const Fighter *f;
    const int32_t *p;
    int team, x, y, tox, toy, dx, dy, act, end, start, target, ax, ay, aim;
    int hp, mana, endu, shield, rage;
    int fslow, fend, wslow, watt, wend;  // Freeze and Warcry on me
    int hstr, mstr, estr, hleft, hnext;  // the one heal or potion slot
    int hstr2, mstr2, estr2, hleft2, hnext2; // potions, if heals have a slot of their own
    int flash_end, flash_near, fire_block, ball_block, regen_from, fought, escape, engaged, idled, potions;
    // with the class picks: Frostbolt's slow, no new stun or freeze before resist, when Charge and Battle Standard are ready again
    int fstack, frslow, frend, resist, charge_at, plant_at, spins, bonus, bend, bx, by, resting; // resting: spent, until his mana is back to P_REFILL
    unsigned char bag[10];
    int next;
} Char;
typedef struct { int on, ball, owner, x, y, dx, dy, stop, str, near, frost; uint64_t met, done; int fx, fy; } Shot; // met: a Frostbolt's aura was near him, done: he has had it
typedef struct {
    Char c[MAXC];
    Shot s[MAXP];
    int n, tick, flying;
    int claim, held[2]; // the spawner in the middle: whose it is, and for how long it was each team's
    const int32_t *r;
    int strike;
    uint64_t rng;
    double *stat;
} Fight;

enum { S_HP, S_SHIELD, S_SWING, S_HIT, S_FIRE, S_FLASH, S_BALL, S_RING, S_FREEZE, S_WARCRY, S_SHIELDS, S_HEAL, S_POTION, S_STEP, S_FROST, S_SPIN, S_CHARGE, S_BANNER, NS };

static int rnd(Fight *g, int n) {
    g->rng ^= g->rng << 13;
    g->rng ^= g->rng >> 7;
    g->rng ^= g->rng << 17;
    return (int)((g->rng >> 33) % (uint64_t)n);
}
static int iabs(int a) { return a < 0 ? -a : a; }
static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }

// combat.c skilldiff2percent
int percent(int d) {
    static const int near[9] = {40, 42, 44, 47, 50, 53, 56, 59, 60};
    if (d >= -4 && d <= 4) return near[d + 4];
    if (d > 0) return imin(90, 58 + (d + 1) / 2);
    return imax(10, 42 - (-d + 1) / 2);
}

int skilldiff2percent(int d) { return percent(d); } // for classskill.c

// nolimit.c skill_difference
int scale = 0; // set for each fight; meta_test.py sets it itself
static int difference(int a, int b, int times) {
    int both = a + b, most = 2 * scale * times;
    return !most || both <= most ? a - b : (int)((int64_t)(a - b) * most / both);
}
int skill_difference(int a, int b) { return difference(a, b, 1); }

// combat.c speed
int ticks_of(int speed, int fast, int base) {
    int n = speed > 0 ? speed / 2 : (int)(speed * 0.75);
    long double f = 0.75L + (n + (fast ? 40 : 0)) / 288.0L;
    if (f < 0.2L) f = 0.2L;
    if (f > 2.0L) f = 2.0L;
    return imin(255, imax(2, (int)(base / f + 1e-9L))); // the server rounds this to 64 bits: 6 stays 6
}

// combat.c combat_after_armor
int after_armor(int dam, int armor, int div, int per) {
    int64_t most = (int64_t)dam * per / 100, flat = (int64_t)armor * 1000 / 20 / div;
    return imax(0, dam - (int)(most > flat ? flat : most));
}

// balance.c fireball_damage, strike_damage
int spell_raw(int str, int imm, int base) {
    return (int)((long double)(percent(skill_difference(str, imm)) * 10) * base * (1.0L + str / 400.0L) + 1e-9L);
}

// luck.c luck_d100
static int d100(Fight *g, Char *c) {
    if (c->next >= 10) {
        for (int i = 0; i < 10; i++) c->bag[i] = (unsigned char)i;
        for (int i = 9; i > 0; i--) {
            int j = rnd(g, i + 1);
            unsigned char t = c->bag[i];
            c->bag[i] = c->bag[j], c->bag[j] = t;
        }
        c->next = 0;
    }
    return c->bag[c->next++] * 10 + rnd(g, 10) + 1;
}

// create.c update_char: the finals under Warcry; only the stronger slow counts
static const int32_t *row(const Char *c) { return (*c->f)[c->watt]; }
static int speed_of(const Char *c) { return row(c)[SPEED] + imin(imin(c->fslow, c->wslow), c->frslow); }
static int immunity(const Char *c) { return row(c)[IMMUNITY] + c->bonus + c->rage / 1000 / 4; }
static int parry_of(const Char *c) { return row(c)[DEFENSE] + 2 * c->bonus; } // from Parry, or Magic Shield without it
static int shield_max(const Char *c) { return row(c)[SHIELD] ? (row(c)[SHIELD] + c->bonus) * 500 : 0; }
static int power_of(const Char *c, int v) { return classskill_power(row(c)[v], row(c)[FIGHT]); }
static double *stats(Fight *g, int i) { return g->stat + g->c[i].team * NS; }

static int harder = 100; // support.c: percent of the damage team 0 takes

// death.c hurt
static void hurt(Fight *g, int i, int dam, int from, int div, int per, int shieldper) {
    Char *c = &g->c[i];
    if (c->act == DEAD) return;
    dam = after_armor(dam, row(c)[ARMOR], div, per);
    if (!c->team) dam = dam * harder / 100;
    if (dam > 0) {
        int a = c->shield > 0 && shieldper ? imin((int)((int64_t)dam * shieldper / 100), c->shield) : 0;
        c->shield -= a;
        c->hp -= dam - a;
        stats(g, from)[S_HP] += (dam - a) / 1000.0;
        stats(g, from)[S_SHIELD] += a / 1000.0;
    }
    c->regen_from = c->fought = g->c[from].fought = g->tick;
}

static int enemy(const Fight *g, int i, int j) { return g->c[i].team != g->c[j].team && g->c[j].act != DEAD; }
static int cheb(const Char *a, const Char *b) { return imax(iabs(a->x - b->x), iabs(a->y - b->y)); }

// tool.c is_facing, is_back
static int facing(const Char *a, const Char *b) { return a->x + a->dx == b->x && a->y + a->dy == b->y; }
static int back(const Char *a, const Char *b) { return a->x - a->dx == b->x && a->y - a->dy == b->y; }

// act.c sub_attack
static void swing(Fight *g, int i, int j, int offense, int position, int part) { // part: percent of the damage; offense -1: always hits
    Char *a = &g->c[i], *b = &g->c[j];
    int diff = difference(offense + a->rage / 4 / 1000, parry_of(b) + b->rage / 4 / 1000 - position, 3), dam = 0;
    if (offense < 0 || d100(g, a) < percent(diff / 3)) {
        dam = (row(a)[WEAPON] * 1000 / 20 + (rnd(g, 6) + rnd(g, 6) + rnd(g, 6) + 3) * 1000) * part / 100;
        stats(g, i)[S_HIT]++;
    }
    stats(g, i)[S_SWING]++;
    hurt(g, j, imax(0, dam) / 10, i, 10, 75, 90);
}

// effect.c check_strike_near + add_strike: it looks 5 tiles far, but los.c los_can_see(.., 5) only says yes up to 3
static void strikes(Fight *g, int owner, int x, int y, int str, int *near) {
    int cnt = 0, m = imin(280, imax(1, *near)), multi = m == 1 ? 100 : m == 2 ? 90 : m == 3 ? 80 : m == 4 ? 70 : 280 / m;
    if (g->c[owner].act == WALK) multi = multi * 75 / 100;
    for (int j = 0; j < g->n; j++) {
        Char *c = &g->c[j];
        if (!enemy(g, owner, j) || iabs(c->x - x) > g->strike || iabs(c->y - y) > g->strike) continue;
        if (!(g->tick & 3))
            hurt(g, j, spell_raw(str, immunity(c), g->r[R_FLASHDMG]) * multi / (25 * TICKS), owner, 8, 60, 85);
        cnt++;
    }
    *near = cnt;
}

// classfight.c frost_hit
// effect.c shot_tile: the tile of a position, for a shot that started on the tile fr
static inline int shot_tile(int fr, int pos) {
    int back = fr * 1024 + 512 - pos;
    return back <= 0 ? pos >> 10 : fr - (back + 512) / 1024;
}
static inline int wall(const Fight *g, int x, int y) { return x < 1 || y < 1 || x > g->r[R_SIZE] || y > g->r[R_SIZE] || WALL(x, y); }
// effect.c shot_ends: a wall, or two walls that meet at the corner it goes through
static inline int corner(const Fight *g, int ox, int oy, int x, int y) { return ox != x && oy != y && wall(g, x, oy) && wall(g, ox, y); }
static inline int walled(const Fight *g, int ox, int oy, int x, int y) { return wall(g, x, y) || corner(g, ox, oy, x, y); }
static inline int stands(const Char *c, int x, int y) { return c->act != DEAD && ((c->x == x && c->y == y) || (c->act == WALK && c->tox == x && c->toy == y)); }

static void frost_hit(Fight *g, Shot *s, int j, int percent) {
    Char *c = &g->c[j];
    int imm = immunity(c), dam = frost_damage(s->str, imm, imin(imin(c->fslow, c->wslow), c->frslow)) * percent / 100, slow;
    if ((slow = frost_slow(s->str, imm, imin(FROST_STACKS, c->fstack + 1))) < 0)
        c->fstack = imin(FROST_STACKS, c->fstack + 1), c->frslow = imin(slow, c->frslow), c->frend = g->tick + FROST_TIME;
    hurt(g, j, dam, s->owner, 10, 60, 85);
}

// classfight.c aura_passes, aura_chills: whom the bolt has left, at its end everybody
static void frost_aura(Fight *g, Shot *s, int x, int y, int end) {
    if (!g->r[R_FROSTAURA]) return;
    for (int j = 0; j < g->n; j++) {
        Char *c = &g->c[j];
        uint64_t bit = (uint64_t)1 << j;
        int near = iabs(c->x - x) <= FROST_AURA_RANGE && iabs(c->y - y) <= FROST_AURA_RANGE;
        if (!end && near && enemy(g, s->owner, j)) s->met |= bit;
        if (!(s->met & ~s->done & bit) || (near && !end)) continue;
        s->done |= bit;
        if (enemy(g, s->owner, j)) frost_hit(g, s, j, g->r[R_FROSTAURA]);
    }
}

static void shots(Fight *g) {
    if (!g->flying) return;
    g->flying = 0;
    for (int k = 0; k < MAXP; k++) {
        Shot *s = &g->s[k];
        if (!s->on) continue;
        if (g->tick >= s->stop || g->c[s->owner].act == DEAD) {
            if (s->frost && g->c[s->owner].act != DEAD) frost_aura(g, s, 0, 0, 1);
            s->on = 0;
            continue;
        }
        for (int step = 0; s->on && step < (s->ball ? 1 : 2); step++) {
            int fire = !s->ball && !s->frost, ox = shot_tile(s->fx, s->x), oy = shot_tile(s->fy, s->y);
            s->x += s->dx, s->y += s->dy;
            int x = shot_tile(s->fx, s->x), y = shot_tile(s->fy, s->y), hit = walled(g, ox, oy, x, y);
            for (int j = 0; j < g->n && !hit; j++) {
                if (j == s->owner || !stands(&g->c[j], x, y)) continue;
                if (fire || !g->r[R_PIERCE]) hit = 1;
                else if (s->frost && enemy(g, s->owner, j) && !(s->done >> j & 1)) s->done |= (uint64_t)1 << j, frost_hit(g, s, j, 100); // and on it flies
            }
            if (!hit) {
                if (s->frost && (x != ox || y != oy)) frost_aura(g, s, x, y, 0);
                continue;
            }
            s->on = 0;
            if (s->ball) break;
            Char *o = &g->c[s->owner];
            if (s->frost) { // one target, nobody behind two walls that meet; the slow of the hits before counts
                for (int j = 0; j < g->n && !walled(g, ox, oy, x, y); j++) {
                    Char *c = &g->c[j];
                    if (!enemy(g, s->owner, j) || !((c->x == x && c->y == y) || (c->act == WALK && c->tox == x && c->toy == y))) continue;
                    if (!(s->done >> j & 1)) s->done |= (uint64_t)1 << j, frost_hit(g, s, j, 100);
                    break;
                }
                frost_aura(g, s, x, y, 1);
                break;
            }
            if (iabs(o->x - x) < 2 && iabs(o->y - y) < 2) break; // effect.c: vanishes next to the caster
            if (corner(g, ox, oy, x, y)) x = ox, y = oy; // bursts on this side of two walls that meet
            for (int j = 0; j < g->n; j++) {
                Char *c = &g->c[j];
                if (enemy(g, s->owner, j) && iabs(c->x - x) <= 1 && iabs(c->y - y) <= 1)
                    hurt(g, j, spell_raw(s->str, immunity(c), g->r[R_FIREDMG]), s->owner, 10, 60, 85);
            }
        }
        g->flying |= s->on;
        if (s->on && s->ball) strikes(g, s->owner, shot_tile(s->fx, s->x), shot_tile(s->fy, s->y), s->str, &s->near);
    }
}

static void shoot(Fight *g, int i, int ball, int frost) {
    Char *c = &g->c[i];
    int dx = c->ax - c->x, dy = c->ay - c->y, u = ball ? 128 : 512, m = imax(iabs(dx), iabs(dy));
    if (!m) return;
    for (int k = 0; k < MAXP; k++) {
        if (g->s[k].on) continue;
        g->s[k] = (Shot){1, ball, i, c->x * 1024 + 512, c->y * 1024 + 512, dx * u / m, dy * u / m,
                         g->tick + (ball ? 5 * TICKS : TICKS), row(c)[ball ? FLASH : frost ? FREEZE : FIRE], 0, frost, 0, 0, c->x, c->y};
        if (frost) g->s[k].stop = g->tick + FROST_RANGE + 1;
        g->flying = 1;
        return;
    }
}

// may he walk? Always; by 3.5's rules (R_ESCAPE) there is one chance a second to get away from those who swing at him (char_can_flee)
static int can_flee(Fight *g, int i) {
    Char *c = &g->c[i];
    int per = 0, any = 0;
    if (!g->r[R_ESCAPE]) return 1;
    for (int j = 0; j < g->n; j++) {
        if (!(c->engaged >> j & 1)) continue;
        if (g->c[j].act != ATTACK || g->c[j].target != i) c->engaged &= ~(1 << j);
        else any = 1, per += row(&g->c[j])[PERCEPT];
    }
    if (!any) return 1;
    if (c->escape >= g->tick) return 0;
    int ste = row(c)[STEALTH];
    if (c->wslow || c->fslow) ste /= 2; // Frostbolt: no
    if (rnd(g, 20) <= imin(18, imax(0, ste * 10 / imax(1, per)))) {
        c->engaged = 0;
        return 1;
    }
    c->escape = g->tick + TICKS;
    return 0;
}

static int zone(const Fight *g, int x, int y) { // within 2 tiles of the spawner
    int m = g->r[R_SIZE] / 2 + 1;
    return iabs(x - m) <= 2 && iabs(y - m) <= 2;
}

static int free_tile(const Fight *g, int i, int x, int y) {
    if (x < 1 || y < 1 || x > g->r[R_SIZE] || y > g->r[R_SIZE] || WALL(x, y)) return 0;
    for (int j = 0; j < g->n; j++) {
        const Char *c = &g->c[j];
        if (j == i || c->act == DEAD) continue;
        if ((c->x == x && c->y == y) || (c->act == WALK && c->tox == x && c->toy == y)) return 0;
    }
    return 1;
}

// how many ticks a ball thrown from cx,cy towards ax,ay would strike somebody standing at ex,ey. effect.c ef_ball
static int ball_ticks(const Fight *g, int i, int cx, int cy, int ax, int ay, int ex, int ey) {
    int dx = ax - cx, dy = ay - cy, m = imax(iabs(dx), iabs(dy)), x = cx * 1024 + 512, y = cy * 1024 + 512, n = 0, ox = cx, oy = cy;
    if (!m) return 0;
    dx = dx * 128 / m, dy = dy * 128 / m;
    for (int t = 0; t < 5 * TICKS - 1; t++) {
        x += dx, y += dy;
        int tx = shot_tile(cx, x), ty = shot_tile(cy, y);
        if (walled(g, ox, oy, tx, ty) || (!g->r[R_PIERCE] && ((tx == ex && ty == ey) || ((tx != cx || ty != cy) && !free_tile(g, i, tx, ty))))) break;
        ox = tx, oy = ty;
        if (iabs(tx - ex) <= g->strike && iabs(ty - ey) <= g->strike) n++;
    }
    return n;
}

#define AIM 8 // aims: the 64 tiles of a square around the caster
static int ball_best(const Fight *g, int i, int cx, int cy, int ex, int ey, int *ax, int *ay) {
    int best = 0;
    for (int k = 0; k < 8 * AIM; k++) {
        int s = k % (2 * AIM) - AIM, x = k < 2 * AIM ? s : k < 4 * AIM ? AIM : k < 6 * AIM ? -s : -AIM, y = k < 2 * AIM ? -AIM : k < 4 * AIM ? s : k < 6 * AIM ? AIM : -s;
        int n = ball_ticks(g, i, cx, cy, cx + x, cy + y, ex, ey);
        if (n > best) best = n, *ax = cx + x, *ay = cy + y;
    }
    return best;
}

/* Where to throw a ball so that it flies past somebody at ex,ey and strikes
 * him for as long as it can. Returns the ticks. Two fighters alone: the
 * answer for each pair of places is kept. */
static int ball_past(const Fight *g, int i, int cx, int cy, int ex, int ey, int *ax, int *ay) {
    static struct { signed char known, x, y; short n; } kept[9][9][9][9], open[17][17];
    static int reach, was, through;
    int size = g->r[R_SIZE];
    if (reach != g->strike || was != size || through != g->r[R_PIERCE]) memset(kept, 0, sizeof(kept)), memset(open, 0, sizeof(open)), reach = g->strike, was = size, through = g->r[R_PIERCE];
    int dx = ex - cx, dy = ey - cy;
    if (size < 9 && g->n == 2) {
        if (!kept[cx][cy][ex][ey].known) {
            int n = ball_best(g, i, cx, cy, ex, ey, ax, ay);
            kept[cx][cy][ex][ey].known = 1, kept[cx][cy][ex][ey].n = n;
            if (n) kept[cx][cy][ex][ey].x = *ax - cx, kept[cx][cy][ex][ey].y = *ay - cy;
        }
        *ax = cx + kept[cx][cy][ex][ey].x, *ay = cy + kept[cx][cy][ex][ey].y;
        return kept[cx][cy][ex][ey].n;
    }
    if (imax(iabs(dx), iabs(dy)) <= 8 && g->n == 2) {
        int known = open[dx + 8][dy + 8].known;
        if (known) {
            *ax = cx + open[dx + 8][dy + 8].x, *ay = cy + open[dx + 8][dy + 8].y;
            int n = ball_ticks(g, i, cx, cy, *ax, *ay, ex, ey);
            if (n * 10 >= open[dx + 8][dy + 8].n * 8) return n;
        }
        int n = ball_best(g, i, cx, cy, ex, ey, ax, ay);
        if (n > open[dx + 8][dy + 8].n) open[dx + 8][dy + 8].known = 1, open[dx + 8][dy + 8].n = n, open[dx + 8][dy + 8].x = *ax - cx, open[dx + 8][dy + 8].y = *ay - cy;
        return n;
    }
    return ball_best(g, i, cx, cy, ex, ey, ax, ay);
}

static int begin(Fight *g, Char *c, int act, int base, int cost, int spell) {
    int fast = c->p[P_FAST] && c->endu >= 1000 + (c->p[P_WARCRY] && !c->wslow ? g->r[R_WARCRYCOST] : 0);
    c->act = act;
    c->end = g->tick + ticks_of(speed_of(c), fast, base);
    if (spell && g->r[R_REACT]) c->end += rnd(g, g->r[R_REACT] + 1);
    if (fast) c->endu -= cost;
    c->idled = 0;
    return 1;
}

/* A step towards or away from the target. Towards: the tile that leaves the
 * shortest way to a tile beside him. Away: the tile with the most room,
 * keeping off the walls so that nobody runs into a corner. do.c do_walk */
static int walk(Fight *g, int i, const Char *t, int away) { // away 2: to the spawner, t is not used
    Char *c = &g->c[i];
    int best = 1 << 30, bx = 0, by = 0, size = g->r[R_SIZE];
    for (int dx = -1; dx <= 1; dx++) {
        for (int dy = -1; dy <= 1; dy++) {
            int x = c->x + dx, y = c->y + dy, score = 1 << 29;
            if ((!dx && !dy) || !free_tile(g, i, x, y)) continue;
            if (dx && dy && (!free_tile(g, i, x, c->y) || !free_tile(g, i, c->x, y))) continue;
            int cost = dx && dy ? 3 : 2;
            if (away == 2) {
                int a = iabs(size / 2 + 1 - x), b = iabs(size / 2 + 1 - y);
                score = 2 * imax(a, b) + imin(a, b) + cost;
            } else if (!away) {
                static const int ox[4] = {1, -1, 0, 0}, oy[4] = {0, 0, 1, -1};
                int gx = t->act == WALK ? t->tox : t->x, gy = t->act == WALK ? t->toy : t->y;
                for (int k = 0; k < 4; k++) {
                    int a = iabs(gx + ox[k] - x), b = iabs(gy + oy[k] - y);
                    score = imin(score, 2 * imax(a, b) + imin(a, b));
                }
                score = score + cost;
            } else {
                int a = iabs(t->x - x), b = iabs(t->y - y);
                int wall = imin(imin(x - 1, size - x), 4) + imin(imin(y - 1, size - y), 4);
                score = 100 - 4 * (2 * imax(a, b) + imin(a, b)) + 2 * cost - 3 * wall + (c->p[P_HOLD] && !zone(g, x, y) ? 24 : 0);
            }
            score = score * 8 + rnd(g, 4);
            if (score < best) best = score, bx = dx, by = dy;
        }
    }
    if (best == 1 << 30 || !can_flee(g, i)) return 0;
    begin(g, c, WALK, bx && by ? 12 : 8, 250, 0);
    c->tox = c->x + bx, c->toy = c->y + by, c->dx = bx, c->dy = by;
    stats(g, i)[S_STEP]++;
    return 1;
}

// classfight.c charge_tile: a free tile beside him with a free, straight run to it
static int charge_tile(const Fight *g, int i, const Char *e, int *px, int *py) {
    static const int ox[4] = {1, -1, 0, 0}, oy[4] = {0, 0, 1, -1};
    const Char *c = &g->c[i];
    int best = 0;
    for (int k = 0; k < 4; k++) {
        int x = e->x + ox[k], y = e->y + oy[k], d = iabs(x - c->x) + iabs(y - c->y) + 1, steps = imax(iabs(x - c->x), iabs(y - c->y)) * 2, ok = 1;
        if ((best && d >= best) || (d > 1 && !free_tile(g, i, x, y))) continue;
        for (int n = 1; n < steps && ok; n++) {
            int tx = (c->x * 1024 + 512 + (x - c->x) * 1024 * n / steps) / 1024, ty = (c->y * 1024 + 512 + (y - c->y) * 1024 * n / steps) / 1024;
            if (tx != c->x || ty != c->y) ok = free_tile(g, i, tx, ty);
        }
        if (ok) best = d, *px = x, *py = y;
    }
    return best;
}

static int resists(const Fight *g, const Char *c, int in) { return g->r[R_CLASS] && classskill_resists(g->tick + in, c->resist); }

// 1: the stun or freeze takes hold, and the next one won't for a while
static int stunned(Fight *g, Char *c, int duration) {
    if (!g->r[R_CLASS]) return 1;
    if (classskill_resists(g->tick, c->resist)) return 0;
    c->resist = classskill_resist_until(g->tick, duration);
    return 1;
}

// what he does next
/* What a fighter can do next, one thing each; act_now begins it if it can be
 * done and is ordered, and says so. A_WARCRY: with the skills of the class
 * picks. A_BALL: a Frostbolt or a Lightning Ball */
enum { A_SHIELD = 1, A_HEAL, A_FREEZE, A_WARCRY, A_FLASH, A_FIRE, A_BALL, A_MOVE, A_SWING };

static int act_now(Fight *g, int i, int what, int dist, int spare) {
    Char *c = &g->c[i], *e = &g->c[c->target];
    const int32_t *p = c->p, *r = g->r, *f = row(c);
    int d = cheb(c, e), beside = iabs(c->x - e->x) + iabs(c->y - e->y) == 1, now = g->tick, full = shield_max(c);
    int cx, cy;
    switch (what) {
    case A_SHIELD:
        if (full && p[P_SHIELD] && c->mana >= imax(1000, full / 100 * p[P_SHMANA]) && c->shield < full / 100 * p[P_SHIELD] && full - c->shield >= 1000) {
            begin(g, c, SHIELDC, 12, 250, 1);
            c->aim = imin(imin(full * 2, c->mana), full - c->shield);
            c->mana -= c->aim;
            stats(g, i)[S_SHIELDS]++;
            return 1;
        }
        return 0;
    case A_HEAL:
        if (f[HEAL] && p[P_HEAL] && c->mana >= 1000 && !c->hleft && c->hp < f[HP] * 10 * p[P_HEAL]) {
            begin(g, c, HEALC, 12, 250, 1);
            c->aim = r[R_CLASS] ? classheal_points(f[HEAL], c->mana, 1) : imin(f[HEAL] * 1000, c->mana);
            c->mana -= r[R_CLASS] ? classheal_mana(c->aim, 1) : c->aim;
            if (!r[R_CLASS]) c->aim = c->aim / 100 * r[R_HEALPART];
            stats(g, i)[S_HEAL]++;
            return 1;
        }
        return 0;
    case A_FREEZE:
        if (f[FREEZE] && p[P_FREEZE] && d <= 3 && spare >= r[R_FREEZECOST] && e->fend < now + 12 && !resists(g, e, 12) && f[FREEZE] - immunity(e) >= -50) {
            begin(g, c, FREEZEC, 12, 250, 1);
            c->mana -= r[R_FREEZECOST];
            stats(g, i)[S_FREEZE]++;
            return 1;
        }
        return 0;
    case A_WARCRY:
        if (f[WARCRY] && p[P_WARCRY] && d <= 8 && c->endu >= r[R_WARCRYCOST] && !e->wslow && !resists(g, e, 12) && f[WARCRY] - immunity(e) >= -50) {
            begin(g, c, WARCRYC, 12, 250, 1);
            c->endu -= r[R_WARCRYCOST];
            stats(g, i)[S_WARCRY]++;
            return 1;
        }
        if (f[BANNER] && p[P_BANNER] && d <= 3 && c->plant_at <= now && c->endu >= BANNER_COST * 1000) {
            begin(g, c, BANNERC, 12, 500, 0);
            stats(g, i)[S_BANNER]++;
            return 1;
        }
        if (f[CHARGE] && p[P_CHARGE] && d <= CHARGE_RANGE && (d > 1 || p[P_CHARGE] > 1) && c->charge_at <= now && c->endu >= CHARGE_COST * 1000 && charge_tile(g, i, e, &cx, &cy)) {
            begin(g, c, CHARGEC, 12, 500, 0);
            c->endu -= CHARGE_COST * 1000, c->charge_at = now + CHARGE_WAIT;
            stats(g, i)[S_CHARGE]++;
            return 1;
        }
        if (f[WHIRL] && p[P_WHIRL] && c->endu >= WHIRL_COST * 1000) {
            int near = 0;
            for (int j = 0; j < g->n; j++) near += enemy(g, i, j) && cheb(c, &g->c[j]) <= WHIRL_RANGE;
            if (near >= p[P_WHIRL]) {
                begin(g, c, WHIRLC, 12, 500, 0);
                c->endu -= WHIRL_COST * 1000, c->spins = whirl_spins(power_of(c, WHIRL));
                return 1;
            }
        }
        return 0;
    case A_FLASH:
        if (f[FLASH] && p[P_FLASH] && c->flash_end <= now && d <= g->strike && spare >= r[R_FLASHCOST]) {
            begin(g, c, FLASHC, 12, 250, 1);
            c->mana -= r[R_FLASHCOST];
            stats(g, i)[S_FLASH]++;
            return 1;
        }
        return 0;
    case A_FIRE:
        if (f[FIRE] && c->fire_block <= now && spare >= r[R_FIRECOST] + p[P_POOL] * 1000) {
            if (p[P_FIRE] && d >= 2) {
                begin(g, c, FIRE1, 6, 250, 1);
                c->mana -= r[R_FIRECOST];
                c->ax = e->act == WALK ? e->tox : e->x, c->ay = e->act == WALK ? e->toy : e->y;
                stats(g, i)[S_FIRE]++;
                return 1;
            }
            if (p[P_RING] && d == 1 && (c->flash_end <= now || p[P_RING] > 1)) {
                begin(g, c, RING, 12, 250, 1);
                c->mana -= r[R_FIRECOST];
                stats(g, i)[S_RING]++;
                return 1;
            }
        }
        return 0;
    case A_BALL:
        if (f[FREEZE] && p[P_FROST] && r[R_CLASS] && c->fire_block <= now && spare >= (FROST_COST + p[P_POOL]) * 1000 && d <= FROST_RANGE) {
            begin(g, c, FROST1, 6, 250, 1);
            c->mana -= FROST_COST * 1000;
            c->ax = e->act == WALK ? e->tox : e->x, c->ay = e->act == WALK ? e->toy : e->y;
            if (c->ax == c->x && c->ay == c->y) c->ax = e->x, c->ay = e->y;
            stats(g, i)[S_FROST]++;
            return 1;
        }
        // ball 1: at him, which bursts on him. 2: past him, where it strikes longest
        if (f[FLASH] && p[P_BALL] && (!beside || r[R_BALLBESIDE]) && d <= 8 && c->ball_block <= now && spare >= r[R_FLASHCOST] + p[P_POOL] * 1000) {
            int ex = e->act == WALK ? e->tox : e->x, ey = e->act == WALK ? e->toy : e->y;
            begin(g, c, BALL1, 6, 250, 1);
            c->mana -= r[R_FLASHCOST];
            c->ax = e->x, c->ay = e->y;
            if (p[P_BALL] > 1) ball_past(g, i, c->x, c->y, ex, ey, &c->ax, &c->ay);
            stats(g, i)[S_BALL]++;
            return 1;
        }
        return 0;
    case A_MOVE:
        if (dist > 1) {
            if (d < dist && walk(g, i, e, 1)) return 1;
            if (d > dist && walk(g, i, e, 0)) return 1;
        } else if (dist && !beside && !(e->act == WALK && iabs(e->tox - c->x) + iabs(e->toy - c->y) == 1) && walk(g, i, e, 0)) return 1;
        return 0;
    case A_SWING:
        if (p[P_SWING] && (beside || (e->act == WALK && iabs(e->tox - c->x) + iabs(e->toy - c->y) == 1))) {
            begin(g, c, ATTACK, 12, 500, 0);
            c->dx = beside ? e->x - c->x : e->tox - c->x, c->dy = beside ? e->y - c->y : e->toy - c->y;
            e->engaged |= 1 << i;
            return 1;
        }
        return 0;
    }
    return 0;
}

/* A fighter's hands are free: the first thing on his list that can be done.
 * P_ORDER: the list, its first thing the first digit (A_*), 0: as they are
 * numbered. P_COLDORDER, P_COLDDIST: the list and the distance + 1 while his
 * enemy is frozen. P_RESERVE: spells to attack with leave so many percent of a
 * full shield in mana. P_REFILL: when the mana doesn't do for a spell he casts
 * none to attack until he has so many percent again, and keeps P_RESTDIST - 1.
 * P_POOL: mana kept back for Flash and Freeze, whatever he throws leaves it.
 * P_SHMANA: Magic Shield only with so many percent of a full one in mana.
 * P_DRINKHP, P_DRINKMANA: he drinks when so many percent of what a potion
 * gives are missing (60 and 80) */
static void decide(Fight *g, int i) {
    Char *c = &g->c[i];
    const int32_t *p = c->p, *r = g->r, *f = row(c);
    int t = -1, d = 1 << 20;
    for (int j = 0; j < g->n; j++) {
        if (!enemy(g, i, j)) continue;
        int e = cheb(c, &g->c[j]) * 4 + iabs(c->x - g->c[j].x) + iabs(c->y - g->c[j].y);
        if (e < d) d = e, t = j;
    }
    if (t < 0) return;
    Char *e = &g->c[t];
    int now = g->tick, two = r[R_HEALSLOT] || r[R_CLASS], spare = c->mana - shield_max(c) / 100 * p[P_RESERVE], cold = e->fend > now && e->fslow;
    int order = cold && p[P_COLDORDER] ? p[P_COLDORDER] : p[P_ORDER] ? p[P_ORDER] : 123456789, dist = cold && p[P_COLDDIST] ? p[P_COLDDIST] - 1 : p[P_DIST];
    c->target = t;

    if (p[P_DIST] < 0) goto idle; // a dummy for the tests

    // a potion costs no time. base.c potion_driver, act.c heal_someone
    if (c->potions > 0) {
        int busy = two ? c->hleft2 : c->hleft, max = (*c->f)[0][HP] * 1000;
        if (!busy && (c->hp + r[R_POTHP] * (p[P_DRINKHP] ? p[P_DRINKHP] * 10 : 600) < max || c->mana + r[R_POTMANA] * (p[P_DRINKMANA] ? p[P_DRINKMANA] * 10 : 800) < f[MANA] * 1000)) {
            c->potions--;
            stats(g, i)[S_POTION]++;
            if (two) c->hstr2 = r[R_POTHP] * 1000, c->mstr2 = r[R_POTMANA] * 1000, c->estr2 = r[R_POTEND] * 1000, c->hleft2 = 31, c->hnext2 = now + 6;
            else c->hstr = r[R_POTHP] * 1000, c->mstr = r[R_POTMANA] * 1000, c->estr = r[R_POTEND] * 1000, c->hleft = 31, c->hnext = now + 6;
        }
    }
    if (p[P_REFILL]) {
        if (spare < 6000) c->resting = 1;
        if (c->mana >= f[MANA] * 10 * p[P_REFILL]) c->resting = 0;
        if (c->resting && p[P_RESTDIST]) dist = p[P_RESTDIST] - 1;
    }
    for (int k = 100000000; k; k /= 10) {
        int what = order / k % 10;
        if (c->resting && (what == A_FLASH || what == A_FIRE || what == A_BALL)) continue;
        if (act_now(g, i, what, dist, spare)) return;
    }
    if (p[P_HOLD] && !zone(g, c->x, c->y) && walk(g, i, e, 2)) return;
idle:
    c->act = IDLE;
    c->start = now;
    c->end = now + 4;
}

static void heal_slot(Fight *g, Char *c, int *left, int *next, int h, int m, int e) { // tool.c heal_tick
    if (!*left || g->tick < *next) return;
    if (g->r[R_CLASS] && left == &c->hleft) classheal_give(h / CLASSHEAL_STEPS, &c->hp, row(c)[HP] * 1000, &c->shield, shield_max(c));
    else c->hp = imin((*c->f)[0][HP] * 1000, c->hp + h / 32);
    c->mana = imin((*c->f)[0][MANA] * 1000, c->mana + m / 32);
    c->endu = imin((*c->f)[0][END] * 1000, c->endu + e / 32);
    (*left)--;
    *next += 6;
}

static void recover(Fight *g, Char *c) { // what the action that ends now gives back
    const int32_t *f = row(c), *r = g->r;
    int now = g->tick;
    if (c->act != IDLE && c->act != SHIELDC && c->act != HEALC) {
        c->regen_from = now;
        if (c->act != WALK) c->fought = now;
    }
    if (r[R_REGENWAIT]) { // regen.h: hp and mana so many ticks after the last hostile act, whatever he does
        int n = now - imax(c->start, c->fought + r[R_REGENWAIT]);
        if (n > 0) {
            c->hp = imin(f[HP] * 1000, c->hp + n * (f[REGEN] ? f[REGEN] : 7) * 15);
            c->mana = imin(f[MANA] * 1000, c->mana + n * (f[MEDITATE] ? f[MEDITATE] : 7) * 15);
        }
    }
}

static void finish(Fight *g, int i) {
    Char *c = &g->c[i];
    const int32_t *f = row(c), *r = g->r;
    int now = g->tick;
    recover(g, c);
    switch (c->act) {
    case IDLE: // act.c act_idle
        if (now > c->regen_from + 4 * TICKS) {
            int n = now - c->start;
            if (!r[R_REGENWAIT]) c->hp = imin(f[HP] * 1000, c->hp + n * (f[REGEN] ? f[REGEN] : 7) * 15);
            c->endu = imin(f[END] * 1000, c->endu + n * 150 * 15);
            if (!r[R_REGENWAIT]) c->mana = imin(f[MANA] * 1000, c->mana + n * (f[MEDITATE] ? f[MEDITATE] : 7) * 15);
        }
        if (!(c->idled++ % 12)) c->rage -= c->rage / 25; // an idle action lasts up to 2 s
        break;
    case WALK:
        c->x = c->tox, c->y = c->toy;
        c->rage -= c->rage / 25;
        break;
    case ATTACK: { // act.c act_attack: hits him anywhere in the 3x3 around the tile in front
        Char *e = &g->c[c->target];
        if (e->act == DEAD || iabs(e->x - c->x - c->dx) > 1 || iabs(e->y - c->y - c->dy) > 1) break;
        swing(g, i, c->target, f[OFFENSE], (facing(e, c) ? 0 : 4) + (back(e, c) ? 4 : 0), 100);
        if (f[SURROUND])
            for (int j = 0; j < g->n; j++)
                if (j != c->target && enemy(g, i, j) && iabs(g->c[j].x - c->x) + iabs(g->c[j].y - c->y) == 1)
                    swing(g, i, j, f[SURROUND], 0, 100);
        c->rage += (f[RAGE] * 1000 - c->rage) / 20;
        break;
    }
    case WHIRLC: // classfight.c act_whirlwind
        stats(g, i)[S_SPIN]++;
        for (int j = 0; j < g->n; j++)
            if (enemy(g, i, j) && cheb(c, &g->c[j]) <= WHIRL_RANGE) swing(g, i, j, f[FIGHT] + 2 * f[WHIRL], 0, whirl_percent(power_of(c, WHIRL)));
        if (--c->spins <= 0) break;
        begin(g, c, WHIRLC, 12, 500, 0);
        return;
    case CHARGEC: { // act_charge
        Char *e = &g->c[c->target];
        int x, y, imm = immunity(e), s;
        if (e->act == DEAD || cheb(c, e) > CHARGE_RANGE + 1 || !charge_tile(g, i, e, &x, &y)) break;
        c->x = x, c->y = y, c->dx = e->x - x, c->dy = e->y - y;
        e->engaged |= 1 << i;
        if ((s = charge_stun(power_of(c, CHARGE), imm)) < 0 && stunned(g, e, CHARGE_STUN) && e->wslow >= s * 4 / 3)
            e->wslow = -(int)(-s * 1.3334 + 0.5), e->watt = imin(ROWS - 1, (int)(-s / 10.0 + 0.5)), e->wend = now + CHARGE_STUN;
        swing(g, i, c->target, -1, 0, charge_percent(power_of(c, CHARGE)));
        break;
    }
    case BANNERC: // act_banner; nobody knocks it down here
        if (c->endu < BANNER_COST * 1000) break;
        c->endu -= BANNER_COST * 1000, c->plant_at = now + BANNER_WAIT, c->bend = now + BANNER_TIME, c->bx = c->x, c->by = c->y;
        break;
    case FROST1:
        shoot(g, i, 0, 1);
        c->fire_block = now + TICKS;
        begin(g, c, FROST2, 6, 0, 0);
        return;
    case FIRE1:
    case BALL1:
        shoot(g, i, c->act == BALL1, 0);
        if (c->act == FIRE1) c->fire_block = now + TICKS;
        else c->ball_block = now + TICKS;
        begin(g, c, c->act == FIRE1 ? FIRE2 : BALL2, 6, 0, 0);
        return;
    case RING:
        c->fire_block = now + TICKS;
        for (int j = 0; j < g->n; j++)
            if (enemy(g, i, j) && cheb(c, &g->c[j]) <= 1)
                hurt(g, j, spell_raw(f[FIRE], immunity(&g->c[j]), r[R_FIREDMG]), i, 10, 50, 80);
        c->flash_end = 0;
        break;
    case FLASHC:
        c->flash_end = now + 5 * TICKS + 5 * TICKS * f[DURATION] / 120;
        c->flash_near = 0;
        break;
    case FREEZEC: // act.c freeze_someone
        for (int j = 0; j < g->n; j++) {
            Char *e = &g->c[j];
            int d = skill_difference(f[FREEZE], immunity(e)), s = -2 * percent(d);
            if (!enemy(g, i, j) || cheb(c, e) > 3 || d < -50 || (!r[R_CLASS] && e->fslow < s) || !stunned(g, e, r[R_FREEZETIME])) continue;
            e->fslow = s, e->fend = now + r[R_FREEZETIME];
        }
        break;
    case WARCRYC: // act.c warcry_someone: one just as strong doesn't renew the old one
        for (int j = 0; j < g->n; j++) {
            Char *e = &g->c[j];
            int d = skill_difference(f[WARCRY], immunity(e)), q = percent(d), s = -(q * (400 + q) / 400);
            if (!enemy(g, i, j) || cheb(c, e) > 10 || d < -50) continue;
            if (stunned(g, e, r[R_WARCRYTIME]) && e->wslow >= s) {
                e->wslow = -(int)(-s * 1.3334 + 0.5), e->watt = imin(ROWS - 1, (int)(-s / 10.0 + 0.5)), e->wend = now + r[R_WARCRYTIME];
                e->shield = imin(e->shield, shield_max(e));
            }
            hurt(g, j, q * 10, i, 1, 0, 0);
        }
        break;
    case SHIELDC:
        c->shield = imin(shield_max(c), c->shield + c->aim);
        break;
    case HEALC:
        if (c->hleft && c->aim < c->hstr) break;
        c->hstr = c->aim, c->mstr = c->estr = 0, c->hleft = 31, c->hnext = now + 6;
        break;
    default:
        break;
    }
    c->act = IDLE;
    c->end = now;
}

// the next tick at which anything can happen
static int next_event(const Fight *g) {
    int t = g->tick + 1, n = (g->tick / 48 + 1) * 48;
    if (g->flying) return t;
    for (int i = 0; i < g->n; i++) {
        const Char *c = &g->c[i];
        if (c->act == DEAD) continue;
        n = imin(n, c->end);
        if (c->hleft) n = imin(n, c->hnext);
        if (c->hleft2) n = imin(n, c->hnext2);
        if (c->fslow) n = imin(n, c->fend);
        if (c->wslow) n = imin(n, c->wend);
        if (c->frslow) n = imin(n, c->frend);
        if (c->flash_end > g->tick) n = imin(n, g->n > 2 ? t : (g->tick / 4 + 1) * 4); // it strikes every 4th tick
    }
    return imax(n, t);
}

/* n fights of team A against team B. fa, pa: na fighters and policies. out:
 * wins of A, draws, seconds, fights that ran into the time limit, then what each team did (S_*), summed. */
void fights(int na, const Fighter *fa, const int32_t *pa, int nb, const Fighter *fb, const int32_t *pb, const int32_t *r,
            int n, uint64_t seed, double *out) {
    memset(out, 0, sizeof(double) * (4 + 2 * NS));
    for (int k = 0; k < n; k++) {
        Fight g;
        memset(&g, 0, sizeof(g));
        scale = r[R_SCALE], g.r = r, g.strike = r[R_STRIKE], g.n = na + nb, g.stat = out + 4;
        g.rng = (seed + 1 + (uint64_t)k) * 0x9E3779B97F4A7C15ull;
        for (int i = 0; i < 4; i++) rnd(&g, 2);
        int gap = r[R_NEAR] + rnd(&g, r[R_FAR] - r[R_NEAR] + 1), size = r[R_SIZE], first = rnd(&g, g.n);
        int shift = rnd(&g, 5) - 2, turn = rnd(&g, 2), flip = rnd(&g, 2);
        g.tick = 1000 + rnd(&g, 8);
        for (int i = 0; i < g.n; i++) {
            Char *c = &g.c[i];
            int b = i >= na, k2 = b ? i - na : i, right = b ^ flip, u = size / 2 + 1 + (right ? gap - gap / 2 : -(gap / 2)), v = size / 2 + 1 + (k2 + 1) / 2 * (k2 % 2 ? 1 : -1) + (b ? shift : 0);
            c->f = b ? fb + k2 : fa + k2;
            c->p = (b ? pb : pa) + k2 * NPOL;
            c->team = b, c->x = turn ? v : u, c->y = turn ? u : v;
            c->dx = turn ? 0 : right ? -1 : 1, c->dy = turn ? (right ? -1 : 1) : 0;
            c->act = IDLE, c->end = c->start = g.tick, c->next = 10;
            const int32_t *f = (*c->f)[0];
            c->hp = f[HP] * 1000 + r[R_HP] * 1000, c->mana = f[MANA] * 1000, c->endu = f[END] * 1000, c->shield = f[SHIELD] * 500;
            c->potions = r[R_POTIONS];
            c->regen_from = c->fought = g.tick;
        }
        int begun = g.tick, alive[2] = {1, 1};
        while (alive[0] && alive[1] && g.tick < begun + r[R_LIMIT]) {
            int was = g.tick, next = next_event(&g);
            g.tick = imin(next, begun + r[R_LIMIT]);
            for (int q = 0; q < g.n; q++) {
                int i = (q + first) % g.n;
                Char *c = &g.c[i];
                if (c->act == DEAD) continue;
                if (c->fslow && g.tick >= c->fend) c->fslow = 0;
                if (c->wslow && g.tick >= c->wend) c->wslow = c->watt = 0;
                if (c->frslow && g.tick >= c->frend) c->frslow = c->fstack = 0;
                if (r[R_CLASS]) { // the strongest standard of his team within 3 tiles
                    c->bonus = 0;
                    for (int j = 0; j < g.n; j++) {
                        const Char *o = &g.c[j];
                        if (o->team == c->team && o->act != DEAD && g.tick < o->bend && iabs(c->x - o->bx) <= BANNER_RANGE && iabs(c->y - o->by) <= BANNER_RANGE)
                            c->bonus = imax(c->bonus, banner_bonus(power_of(o, BANNER)));
                    }
                }
                heal_slot(&g, c, &c->hleft, &c->hnext, c->hstr, c->mstr, c->estr);
                heal_slot(&g, c, &c->hleft2, &c->hnext2, c->hstr2, c->mstr2, c->estr2);
                if (g.tick >= c->end) {
                    finish(&g, i);
                    if (g.tick >= c->end) decide(&g, i);
                }
            }
            for (int i = 0; i < g.n; i++)
                if (g.c[i].flash_end > g.tick && g.c[i].act != DEAD) strikes(&g, i, g.c[i].x, g.c[i].y, row(&g.c[i])[FLASH], &g.c[i].flash_near);
            shots(&g);
            if (r[R_HOLD]) { // clanmaster.c clanspawn_driver looks every 2 s; with both there the last one it finds has it
                if (g.tick % 48 == 0) {
                    int in[2] = {0, 0};
                    for (int i = 0; i < g.n; i++)
                        if (g.c[i].act != DEAD && zone(&g, g.c[i].x, g.c[i].y)) in[g.c[i].team] = 1;
                    if (in[0] && in[1]) g.claim = 1 + rnd(&g, 2);
                    else if (in[0] || in[1]) g.claim = in[0] ? 1 : 2;
                }
                if (g.claim) g.held[g.claim - 1] += g.tick - was;
            }
            alive[0] = alive[1] = 0;
            for (int i = 0; i < g.n; i++) { // everybody's blows of this tick count, so both can fall
                if (g.c[i].act != DEAD && g.c[i].hp < 500) g.c[i].act = DEAD;
                if (g.c[i].act != DEAD) alive[g.c[i].team] = 1;
            }
        }
        int late = alive[0] && alive[1], lead = alive[0] - alive[1];
        if (late && r[R_HOLD]) { // time is up: who had the spawner clearly longer, else who has more of his life left
            double life[2] = {0, 0};
            for (int i = 0; i < g.n; i++)
                if (g.c[i].act != DEAD) life[g.c[i].team] += g.c[i].hp / 1000.0 / ((*g.c[i].f)[0][HP] + r[R_HP]) / (g.c[i].team ? nb : na);
            lead = g.held[0] - g.held[1];
            if (iabs(lead) * 3 < r[R_LIMIT]) lead = life[0] > life[1] ? 1 : life[0] < life[1] ? -1 : 0;
        }
        if (lead > 0) out[0]++;
        else if (!lead) out[1]++;
        out[3] += late;
        out[2] += (g.tick - begun) / (double)TICKS;
    }
}

#include "../../src/classskill.c"
