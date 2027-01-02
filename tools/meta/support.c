/*
 * Parties against the demons of dense pents and against a demon lord, with
 * the fighters of fight.c: one pull at a time, from the first demon in sight
 * to the last one down. Life, mana, endurance and Magic Shield go in and come
 * out, support.py does the walking, resting and counting between the pulls.
 * Added to a duel: healing a friend, the demons' way of fighting (demonkind.h,
 * drvlib.c fight_driver_attack_enemy) and the lord's marked attacks
 * (lordattack.h, missionlord.c).
 */
#define MAXC 28
#include "fight.c"

enum { SMALL = 1, BIG, CASTER, ICE, LORD }; // demonkind.h
enum { MENDC = DEAD + 1, SMASHC, MARKC };
enum { O_MEND, O_MENDMANA, O_NORD }; // orders of a member; the order is support.ORDERS
enum { K_DODGE, K_SMASHTICKS, K_SMASHPAUSE, K_LEVEL, K_LORDPAUSE, K_WINDUP, K_LORDHIT, K_LORDSPELL, K_BREATHHP, K_BREATHMANA, K_HUNTED, K_HARDER, NK }; // support.KNOBS
enum { M_HP, M_MANA, M_ENDU, M_SHIELD, M_RAGE, M_CHARGE, M_PLANT, M_BUSY, M_GIVEN, M_HEALED, M_LOW, NM }; // support.MEMBER
#define HEAL_REACH 12 // do.c do_heal asks for sight only, what a screen shows

typedef struct {
    int kind, smash, back, stand, tx, ty;
} Demon;

static double given[MAXC], healed[MAXC]; // one process, one pull at a time

// Freeze and Frostbolt gain nothing from waiting, Heal does: a friend must have lost enough. Heals don't add up.
static int mend(Fight *g, int i, const int32_t *o) {
    Char *c = &g->c[i];
    int f = row(c)[HEAL], who = -1, worst = 100;
    if (!f || !o[O_MEND] || c->mana < 1000 * imax(1, o[O_MENDMANA])) return 0;
    for (int j = 0; j < g->n; j++) {
        const Char *e = &g->c[j];
        if (j == i || e->team != c->team || e->act == DEAD || e->hleft || cheb(c, e) > HEAL_REACH) continue;
        int other = 0; // somebody else is casting it already
        for (int k = 0; k < g->n; k++) other |= k != i && g->c[k].act == MENDC && g->c[k].target == j;
        int left = (e->hp + e->shield) / (row(e)[HP] * 10 + shield_max(e) / 100);
        if (!other && left < o[O_MEND] && left < worst) worst = left, who = j;
    }
    if (who < 0) return 0;
    begin(g, c, MENDC, 12, 250, 1);
    c->target = who, c->aim = classheal_points(f, c->mana, 0);
    c->mana -= classheal_mana(c->aim, 0);
    stats(g, i)[S_HEAL]++;
    return 1;
}

static int steps_out(const Fight *g, Char *c) { return g->tick + 4 * ticks_of(speed_of(c), 1, 8); }

// a member gets out of the way of something and comes back: he does nothing else meanwhile
static void dodge(Fight *g, int i) {
    Char *c = &g->c[i];
    c->act = IDLE, c->start = g->tick, c->end = steps_out(g, c);
    c->regen_from = g->tick;
}

static int member_near(const Fight *g, const Char *c, int *d) {
    int t = -1;
    *d = 1 << 20;
    for (int j = 0; j < g->n; j++) {
        const Char *e = &g->c[j];
        if (e->team || e->act == DEAD) continue;
        int k = cheb(c, e) * 4 + iabs(c->x - e->x) + iabs(c->y - e->y);
        if (k < *d) *d = k, t = j;
    }
    if (t >= 0) *d = cheb(c, &g->c[t]);
    return t;
}

static void demon(Fight *g, int i, Demon *m, const int32_t *k, int32_t *pol) {
    Char *c = &g->c[i];
    int d, t = member_near(g, c, &d);
    if (t < 0) return;
    if (m->kind == LORD) { // whom he hunts first; missionlord.c
        if (g->c[k[K_HUNTED]].act != DEAD) t = k[K_HUNTED];
        Char *e = &g->c[t];
        if (g->tick >= m->smash) {
            m->smash = g->tick + k[K_LORDPAUSE];
            c->act = MARKC, c->end = g->tick + k[K_WINDUP], c->target = t;
            return;
        }
        int beside = iabs(c->x - e->x) + iabs(c->y - e->y) == 1;
        if (!beside) {
            if (walk(g, i, e, 0)) return;
            member_near(g, c, &d); // no way to him: whoever stands there
            for (int j = 0; j < g->n; j++)
                if (!g->c[j].team && g->c[j].act != DEAD && iabs(c->x - g->c[j].x) + iabs(c->y - g->c[j].y) == 1) t = j, beside = 1;
            e = &g->c[t];
        }
        if (beside) {
            c->target = t, begin(g, c, ATTACK, 12, 500, 0);
            c->dx = e->x - c->x, c->dy = e->y - c->y, e->engaged |= 1 << i;
        } else c->act = IDLE, c->start = g->tick, c->end = g->tick + 4;
        return;
    }
    if (m->kind == BIG && g->tick >= m->smash) {
        Char *e = &g->c[t];
        if (iabs(c->x - e->x) + iabs(c->y - e->y) == 1) {
            m->smash = g->tick + k[K_SMASHPAUSE], m->tx = e->x, m->ty = e->y;
            c->act = SMASHC, c->target = t, c->end = g->tick + k[K_SMASHTICKS];
            return;
        }
    }
    if (m->kind == CASTER) { // shoots from 3 to 8 tiles; backs off for 2 s, then he can be caught; comes when his mana is gone
        pol[P_DIST] = 6;
        if (c->mana < 6000) pol[P_DIST] = 1;
        else if (d < 3) {
            if (g->tick >= m->stand) m->back = g->tick + 48, m->stand = g->tick + 48 + 144;
            if (g->tick >= m->back) pol[P_DIST] = 1;
        }
        pol[P_FIRE] = pol[P_RING] = spell_raw(row(c)[FIRE], immunity(&g->c[t]), g->r[R_FIREDMG]) >= 1000;
        if (!pol[P_FIRE]) pol[P_DIST] = 1;
    }
    decide(g, i);
}

static void give(Fight *g, int i, int from) { // fight.c heal_slot, counting what arrives
    Char *c = &g->c[i];
    int was = c->hp + c->shield;
    heal_slot(g, c, &c->hleft, &c->hnext, c->hstr, 0, 0);
    if (c->hp + c->shield > was && from != i) given[from] += (c->hp + c->shield - was) / 1000.0, healed[i] += (c->hp + c->shield - was) / 1000.0;
}

/* One pull. state: na x NM, in and out. fb: the demons' finals, kind and dist (tiles from the front) of each.
 * out: seconds, how many demons are left, share of life the last ones have left, marked attacks, hits of them */
void pull(int na, const Fighter *fa, const int32_t *pa, const int32_t *orders, double *state, int nb, const Fighter *fb, const int32_t *pb,
          const int32_t *kind, const int32_t *dist, const int32_t *r, const int32_t *k, uint64_t seed, double *out, double *did) {
    Fight g;
    Demon m[MAXC];
    int32_t pol[MAXC][NPOL];
    int from[MAXC], low[MAXC], size = r[R_SIZE], mid = size / 2 + 1;
    memset(&g, 0, sizeof(g)), memset(m, 0, sizeof(m)), memset(did, 0, sizeof(double) * 2 * NS), memset(out, 0, sizeof(double) * 5);
    memset(given, 0, sizeof(given)), memset(healed, 0, sizeof(healed));
    harder = k[K_HARDER];
    scale = r[R_SCALE], g.r = r, g.strike = r[R_STRIKE], g.n = na + nb, g.stat = did, g.tick = 100000;
    g.rng = (seed + 1) * 0x9E3779B97F4A7C15ull;
    for (int i = 0; i < 4; i++) rnd(&g, 2);
    for (int i = 0; i < MAXC; i++) from[i] = i;
    int fronts = 0, backs = 0;
    for (int i = 0; i < na; i++) {
        Char *c = &g.c[i];
        double *s = state + i * NM;
        c->f = fa + i, c->p = pa + i * NPOL;
        int front = c->p[P_DIST] <= 1, n = front ? fronts++ : backs++, y = mid + (n + 1) / 2 * (n % 2 ? 1 : -1) * 2;
        c->x = front ? 7 : 4, c->y = imin(size, imax(1, y)), c->dx = 1;
        c->hp = (int)(s[M_HP] * 1000), c->mana = (int)(s[M_MANA] * 1000), c->endu = (int)(s[M_ENDU] * 1000), c->shield = (int)(s[M_SHIELD] * 1000), c->rage = (int)(s[M_RAGE] * 1000);
        c->charge_at = g.tick + (int)s[M_CHARGE], c->plant_at = g.tick + (int)s[M_PLANT];
        c->act = c->hp < 500 ? DEAD : IDLE, low[i] = c->hp;
        c->end = c->start = g.tick + rnd(&g, 6), c->next = 10, c->regen_from = c->fought = g.tick;
        s[M_BUSY] = s[M_GIVEN] = s[M_HEALED] = 0;
    }
    if (kind[0] == LORD && k[K_HUNTED] < na) g.c[k[K_HUNTED]].regen_from = g.tick;
    for (int i = na; i < g.n; i++) {
        Char *c = &g.c[i];
        c->f = fb + i - na, c->team = 1, c->dx = -1, c->p = pol[i];
        memcpy(pol[i], pb + (i - na) * NPOL, sizeof(pol[i]));
        m[i].kind = kind[i - na];
        c->x = imin(size, 8 + dist[i - na]), c->y = mid;
        for (int t = 0; !free_tile(&g, i, c->x, c->y) && t < 200; t++) c->x = imax(8, imin(size, 8 + dist[i - na] + rnd(&g, 5) - 2)), c->y = imax(1, imin(size, mid + rnd(&g, 9) - 4));
        const int32_t *f = (*c->f)[0];
        c->hp = f[HP] * 1000 + r[R_HP] * 1000, c->mana = f[MANA] * 1000, c->endu = f[END] * 1000, c->shield = f[SHIELD] * 500;
        c->act = IDLE, c->end = c->start = g.tick + rnd(&g, 6), c->next = 10, c->regen_from = g.tick;
        if (m[i].kind == LORD) m[i].smash = g.tick + k[K_LORDPAUSE] / 2;
    }
    int begun = g.tick, alive[2] = {1, 1};
    while (alive[0] && alive[1] && g.tick < begun + r[R_LIMIT]) {
        g.tick = imin(next_event(&g), begun + r[R_LIMIT]);
        for (int q = 0; q < g.n; q++) {
            int i = (q + begun + (int)(seed % 97)) % g.n;
            Char *c = &g.c[i];
            if (c->act == DEAD) continue;
            if (c->fslow && g.tick >= c->fend) c->fslow = 0;
            if (c->wslow && g.tick >= c->wend) c->wslow = c->watt = 0;
            if (c->frslow && g.tick >= c->frend) c->frslow = c->fstack = 0;
            c->bonus = 0;
            for (int j = 0; j < na && i < na; j++) {
                const Char *o = &g.c[j];
                if (o->act != DEAD && g.tick < o->bend && iabs(c->x - o->bx) <= BANNER_RANGE && iabs(c->y - o->by) <= BANNER_RANGE) c->bonus = imax(c->bonus, banner_bonus(power_of(o, BANNER)));
            }
            give(&g, i, from[i]);
            if (g.tick < c->end) continue;
            if (c->act == MENDC) {
                Char *e = &g.c[c->target];
                if (e->act != DEAD && (!e->hleft || c->aim >= e->hstr)) e->hstr = c->aim, e->mstr = e->estr = 0, e->hleft = CLASSHEAL_STEPS, e->hnext = g.tick + 6, from[c->target] = i;
                c->act = IDLE;
            } else if (c->act == SMASHC) {
                int others = 0;
                for (int j = na; j < g.n; j++) others |= j != i && g.c[j].act != DEAD && cheb(&g.c[j], &g.c[c->target]) <= 1;
                for (int j = 0; j < na; j++) {
                    Char *e = &g.c[j];
                    if (e->act == DEAD || iabs(e->x - m[i].tx) > 1 || iabs(e->y - m[i].ty) > 1) continue;
                    if (rnd(&g, 100) < k[K_DODGE] / (others ? 2 : 1)) dodge(&g, j);
                    else hurt(&g, j, (int)((row(c)[WEAPON] / 20.0 + 10.5) * 100 * (250 + 2 * k[K_LEVEL]) / 100), i, 10, 75, 90); // demonkind_smash
                }
                c->act = IDLE;
            } else if (c->act == MARKC) {
                out[3]++;
                for (int j = 0; j < na; j++) { // the hunted always stands on a mark, his friends every other time
                    Char *e = &g.c[j];
                    if (e->act == DEAD || (j != c->target && rnd(&g, 2))) continue;
                    if (rnd(&g, 100) < k[K_DODGE]) {
                        dodge(&g, j);
                        if (j != c->target) continue;
                        e->hp = imin(row(e)[HP] * 1000, e->hp + row(e)[HP] * 10 * k[K_BREATHHP]);
                        e->mana = imin(row(e)[MANA] * 1000, e->mana + row(e)[MANA] * 10 * k[K_BREATHMANA]);
                    } else {
                        if (k[K_LORDSPELL]) hurt(&g, j, spell_raw(k[K_LORDSPELL], immunity(e), r[R_FIREDMG]), i, 10, 60, 85);
                        for (int n = 0; k[K_LORDHIT] && n < 5; n++) hurt(&g, j, k[K_LORDHIT], i, 10, 60, 85); // his rain, 2 s of it
                        out[4]++;
                    }
                }
                c->act = IDLE;
            } else {
                if (c->act == HEALC) from[i] = i;
                finish(&g, i);
            }
            if (g.tick < c->end) continue;
            if (i >= na) demon(&g, i, &m[i], k, pol[i]);
            else if (!mend(&g, i, orders + i * O_NORD)) decide(&g, i);
            if (i < na && c->act != IDLE) state[i * NM + M_BUSY] += (c->end - g.tick) / (double)TICKS;
        }
        for (int i = 0; i < g.n; i++)
            if (g.c[i].flash_end > g.tick && g.c[i].act != DEAD) strikes(&g, i, g.c[i].x, g.c[i].y, row(&g.c[i])[FLASH], &g.c[i].flash_near);
        shots(&g);
        alive[0] = alive[1] = 0;
        for (int i = 0; i < g.n; i++) {
            Char *c = &g.c[i];
            if (c->act != DEAD && c->hp < 500) c->act = DEAD;
            if (c->act != DEAD) alive[c->team] = 1;
            if (i < na) low[i] = imin(low[i], c->hp);
        }
    }
    out[0] = (g.tick - begun) / (double)TICKS;
    for (int i = na; i < g.n; i++)
        if (g.c[i].act != DEAD) out[1]++, out[2] += g.c[i].hp / 1000.0 / ((*g.c[i].f)[0][HP] + r[R_HP]);
    for (int i = 0; i < na; i++) {
        Char *c = &g.c[i];
        double *s = state + i * NM;
        s[M_HP] = c->act == DEAD ? 0 : c->hp / 1000.0, s[M_MANA] = c->mana / 1000.0, s[M_ENDU] = c->endu / 1000.0, s[M_SHIELD] = imax(0, c->shield) / 1000.0, s[M_RAGE] = c->rage / 1000.0;
        s[M_CHARGE] = imax(0, c->charge_at - g.tick), s[M_PLANT] = imax(0, c->plant_at - g.tick);
        s[M_GIVEN] = given[i], s[M_HEALED] = healed[i], s[M_LOW] = low[i] / 1000.0;
    }
}
