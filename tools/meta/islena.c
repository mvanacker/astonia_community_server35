/*
 * A player alone against Islena, in her room. The formulas are fight.c's;
 * her own part follows src/palace.c palace_islena and, for what she does
 * next, src/drvlib.c fight_driver_attack_enemy. Loaded by islena.py.
 */
// zones/11/palace.map: her room is 139..145 x 52..56, with 139..141 of the first row walled off; here 1..7 x 1..5
#define WALL(x, y) ((y) > 5 || ((y) == 1 && (x) <= 3))
#include "fight.c"

enum { SHE = 1 };
enum { O_WIN, O_DRAW, O_SECONDS, O_POTIONS, O_LEFT, O_POWER, O_STATS }; // then what he did (S_*), then what she did

// her next action, by the values of fight_driver_attack_enemy plus its dice. 0: nothing worked, she stands there
static int her_turn(Fight *g, int silly) {
    enum { T_FREEZE, T_HEAL, T_FLASH, T_CRY, T_ATTACK, NTASK };
    Char *c = &g->c[SHE], *e = &g->c[0];
    const int32_t *f = row(c), *r = g->r;
    int d = cheb(c, e), now = g->tick, value[NTASK] = {0};
    if (f[FREEZE] && f[FREEZE] - immunity(e) >= -50 && c->mana >= r[R_FREEZECOST] && d <= 3 && e->fend < now + 12 && !resists(g, e, 12)) value[T_FREEZE] = 750 + f[FREEZE];
    if (f[HEAL] && c->mana >= 2000 && c->hp < f[HP] * 500 && !c->hleft) value[T_HEAL] = 750 + f[HEAL];
    if (f[FLASH] && spell_raw(f[FLASH], immunity(e), r[R_FLASHDMG]) > 100 && c->mana >= r[R_FLASHCOST] && d <= g->strike && c->flash_end <= now) value[T_FLASH] = 500 + f[FLASH] * 3 / 2;
    if (f[WARCRY] && f[WARCRY] - immunity(e) >= -50 && c->endu >= r[R_WARCRYCOST] && d <= 8 && !e->wslow && !resists(g, e, 12)) value[T_CRY] = 750 + f[WARCRY] / 2;
    value[T_ATTACK] = 510 + f[OFFENSE] * 2 / 7;
    for (int k = 0; k < NTASK; k++)
        if (value[k]) value[k] += rnd(g, silly);
    c->target = 0;
    for (;;) {
        int k = 0;
        for (int j = 1; j < NTASK; j++)
            if (value[j] > value[k]) k = j;
        if (!value[k]) return 0;
        value[k] = 0;
        switch (k) {
        case T_FREEZE:
            begin(g, c, FREEZEC, 12, 250, 0);
            c->mana -= r[R_FREEZECOST], stats(g, SHE)[S_FREEZE]++;
            return 1;
        case T_HEAL:
            begin(g, c, HEALC, 12, 250, 0);
            c->aim = imin(f[HEAL] * 1000, c->mana), c->mana -= c->aim, c->aim /= 2, stats(g, SHE)[S_HEAL]++;
            return 1;
        case T_FLASH:
            begin(g, c, FLASHC, 12, 250, 0);
            c->mana -= r[R_FLASHCOST], stats(g, SHE)[S_FLASH]++;
            return 1;
        case T_CRY:
            begin(g, c, WARCRYC, 12, 250, 0);
            c->endu -= r[R_WARCRYCOST], stats(g, SHE)[S_WARCRY]++;
            return 1;
        default: {
            int beside = iabs(c->x - e->x) + iabs(c->y - e->y) == 1, soon = e->act == WALK && iabs(e->tox - c->x) + iabs(e->toy - c->y) == 1;
            if (beside || soon) {
                begin(g, c, ATTACK, 12, 500, 0);
                c->dx = (beside ? e->x : e->tox) - c->x, c->dy = (beside ? e->y : e->toy) - c->y;
                e->engaged |= 1 << SHE;
                return 1;
            }
            if (walk(g, SHE, e, 0)) return 1;
        }
        }
    }
}

/* n fights of the player (f, p) against her. out: see O_*, summed. silly: her
 * level / 2 + 5, drvlib.c sillyness. instant: potions work at once and for
 * that many points, as in Astonia 3. spot: 75 is the tile 7,5, where he goes
 * before he strikes; she only talks until then. 0: where he comes in */
void islena(const Fighter *f, const int32_t *p, const Fighter *her, const int32_t *r, int silly, int instant, int spot, int n, uint64_t seed, double *out) {
    static const int32_t orders[NPOL] = {0}; // she never runs (speed_mode normal)
    memset(out, 0, sizeof(double) * (O_STATS + 2 * NS));
    for (int k = 0; k < n; k++) {
        Fight g;
        memset(&g, 0, sizeof(g));
        scale = r[R_SCALE], g.r = r, g.strike = r[R_STRIKE], g.n = 2, g.stat = out + O_STATS;
        g.rng = (seed + 1 + (uint64_t)k) * 0x9E3779B97F4A7C15ull;
        for (int i = 0; i < 4; i++) rnd(&g, 2);
        g.tick = 1000 + rnd(&g, 8);
        for (int i = 0; i < 2; i++) {
            Char *c = &g.c[i];
            const int32_t *v = i ? (*her)[0] : (*f)[0];
            c->f = i ? her : f, c->p = i ? orders : p, c->team = i;
            c->x = 5, c->y = i ? 2 : 4, c->dy = i ? 1 : -1; // islena_door puts him at 143,55, she waits at 143,53
            if (!i && spot) c->x = spot / 10, c->y = spot % 10;
            c->act = IDLE, c->end = c->start = g.tick, c->next = 10;
            c->hp = v[HP] * 1000, c->mana = v[MANA] * 1000, c->endu = v[END] * 1000, c->shield = v[SHIELD] * 500;
            c->regen_from = c->fought = g.tick;
        }
        g.c[0].potions = instant ? 0 : r[R_POTIONS];
        int flasks = instant ? r[R_POTIONS] : 0;
        Char *he = &g.c[0], *she = &g.c[SHE];
        int begun = g.tick, angry = 0, last = she->hp, hurt_since = 0, first = rnd(&g, 2);
        double drunk = g.stat[S_POTION];
        while (he->act != DEAD && she->act != DEAD && g.tick < begun + r[R_LIMIT]) {
            g.tick = imin(next_event(&g), begun + r[R_LIMIT]);
            while (flasks && he->hp + instant * 600 < row(he)[HP] * 1000) {
                he->hp = imin(row(he)[HP] * 1000, he->hp + instant * 1000), he->mana = imin(row(he)[MANA] * 1000, he->mana + instant * 1000), he->endu = imin(row(he)[END] * 1000, he->endu + instant * 1000);
                flasks--, g.stat[S_POTION]++;
            }
            for (int q = 0; q < 2; q++) {
                int i = (q + first) % 2;
                Char *c = &g.c[i];
                if (c->fslow && g.tick >= c->fend) c->fslow = 0;
                if (c->wslow && g.tick >= c->wend) c->wslow = c->watt = 0;
                if (c->frslow && g.tick >= c->frend) c->frslow = c->fstack = 0;
                if (r[R_CLASS]) c->bonus = g.tick < c->bend && iabs(c->x - c->bx) <= BANNER_RANGE && iabs(c->y - c->by) <= BANNER_RANGE ? banner_bonus(power_of(c, BANNER)) : 0;
                heal_slot(&g, c, &c->hleft, &c->hnext, c->hstr, c->mstr, c->estr);
                heal_slot(&g, c, &c->hleft2, &c->hnext2, c->hstr2, c->mstr2, c->estr2);
                if (she->hp < last) hurt_since = 1;
                last = she->hp;
                if (g.tick < c->end) continue;
                finish(&g, i);
                if (g.tick < c->end) continue;
                if (!i) {
                    decide(&g, 0);
                    continue;
                }
                angry |= hurt_since || she->fslow; // she talks until he strikes or freezes her
                if (!angry || !her_turn(&g, silly)) {
                    c->act = IDLE, c->start = g.tick, c->end = g.tick + 12;
                    if (angry && hurt_since) { // "Power of None": struck while she can do nothing, she is as new
                        c->hp = row(c)[HP] * 1000, c->mana = row(c)[MANA] * 1000, c->endu = row(c)[END] * 1000;
                        out[O_POWER]++;
                    }
                }
                hurt_since = 0, last = she->hp;
            }
            for (int i = 0; i < 2; i++)
                if (g.c[i].flash_end > g.tick) strikes(&g, i, g.c[i].x, g.c[i].y, row(&g.c[i])[FLASH], &g.c[i].flash_near);
            shots(&g);
            if (she->hp < last) hurt_since = 1;
            last = she->hp;
            for (int i = 0; i < 2; i++)
                if (g.c[i].hp < 500) g.c[i].act = DEAD;
        }
        if (she->act == DEAD && he->act != DEAD) out[O_WIN]++;
        else if (he->act != DEAD) out[O_DRAW]++;
        out[O_SECONDS] += (g.tick - begun) / (double)TICKS;
        out[O_POTIONS] += g.stat[S_POTION] - drunk;
        out[O_LEFT] += imax(0, she->hp) / 1000.0 / (*her)[0][HP];
    }
}
