/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Class picks: the rules, see classpick.h.
 */

#include <ctype.h>
#include <string.h>

#include "server.h"
#include "config.h"
#include "skill.h"
#include "classpick.h"
#include "nolimit.h"

static const short pools[POOLS][PICK_POOL] = {
    {V_WARCRY, V_WHIRLWIND, V_CHARGE, V_BANNER},
    {V_FLASH, V_FIRE, V_FREEZE, V_HEAL}};

int classpick_on(void) {
    return config_data.class_picks != 0;
}

int classpick_skill(int pool, int n) {
    if (pool < 0 || pool >= POOLS || n < 0 || n >= PICK_POOL) return -1;
    return pools[pool][n];
}

int classpick_pool(int v) {
    int p, n;

    for (p = 0; p < POOLS; p++) {
        for (n = 0; n < PICK_POOL; n++) {
            if (pools[p][n] == v) return p;
        }
    }
    return -1;
}

int classpick_is_new(int v) {
    return v == V_WHIRLWIND || v == V_CHARGE || v == V_BANNER;
}

int classpick_uses_pool(unsigned long long flags, int pool) {
    if (pool == POOL_WARRIOR) return (flags & CF_WARRIOR) != 0;
    if (pool == POOL_MAGE) return (flags & CF_MAGE) != 0;
    return 0;
}

static int same_name(const char *name, int len, const char *other) {
    for (;;) {
        while (len > 0 && (*name == ' ' || *name == '-')) name++, len--;
        while (*other == ' ' || *other == '-') other++;
        if (len < 1 || !*name) return !*other;
        if (tolower((unsigned char)*name) != tolower((unsigned char)*other)) return 0;
        name++, len--, other++;
    }
}

int classpick_find(const char *name, int len) {
    int p, n;

    for (p = 0; p < POOLS; p++) {
        for (n = 0; n < PICK_POOL; n++) {
            if (same_name(name, len, skill[pools[p][n]].name)) return pools[p][n];
        }
    }
    if (same_name(name, len, "standard") || same_name(name, len, "banner")) return V_BANNER;
    if (same_name(name, len, "flash") || same_name(name, len, "lightning flash")) return V_FLASH;
    if (same_name(name, len, "fireball")) return V_FIRE;

    return -1;
}

int classpick_count(const struct classpick_ppd *p, int pool) {
    int n, cnt = 0;

    for (n = 0; n < PICKS_MAX; n++) {
        if (p->pick[n] && classpick_pool(p->pick[n]) == pool) cnt++;
    }
    return cnt;
}

int classpick_has(const struct classpick_ppd *p, int v) {
    int n;

    for (n = 0; n < PICKS_MAX; n++) {
        if (v && p->pick[n] == v) return 1;
    }
    return 0;
}

int classpick_open(const struct classpick_ppd *p, int cn, int pool) {
    int most = ch[cn].level >= PICK_LEVEL2 ? PICKS_EACH : 1;

    if (!classpick_on() || p->version < 1 || !classpick_uses_pool(ch[cn].flags, pool)) return 0;

    return max(0, most - classpick_count(p, pool));
}

int classpick_fit(struct classpick_ppd *p, int cn) {
    int pool, n, v, want, changed = 0;

    if (p->version < 1) return 0; // made before the picks: his skills are his

    for (pool = 0; pool < POOLS; pool++) {
        for (n = 0; n < PICK_POOL; n++) {
            v = pools[pool][n];

            // with the switch off he plays 3.5: all its skills of his class, none of the new ones
            if (!classpick_uses_pool(ch[cn].flags, pool)) want = 0;
            else if (classpick_on()) want = classpick_has(p, v);
            else want = !classpick_is_new(v);

            if (want && !ch[cn].value[1][v]) {
                ch[cn].value[1][v] = skill[v].start;
                changed = 1;
            }
            if (!want && ch[cn].value[1][v]) {
                ch[cn].value[1][v] = 0;
                changed = 1;
            }
        }
    }
    if (changed) ch[cn].exp_used = calc_exp(cn);

    return changed;
}

void classpick_start(struct classpick_ppd *p, int cn) {
    int pool, n;

    memset(p->pick, 0, sizeof(p->pick));
    p->version = 1;
    p->changes = 0;

    for (pool = 0; pool < POOLS; pool++) {
        for (n = 0; n < PICK_POOL; n++) ch[cn].value[1][pools[pool][n]] = 0;
    }
    ch[cn].exp_used = calc_exp(cn);

    classpick_fit(p, cn);
}

void classpick_seyan(struct classpick_ppd *p, int cn) {
    struct classpick_ppd old = *p;

    classpick_start(p, cn);
    if (old.version == 1) *p = old;
    classpick_fit(p, cn);
}

int classpick_choose(struct classpick_ppd *p, int cn, int v) {
    int pool, n;

    if (!classpick_on()) return PICK_OFF;
    if (p->version < 1) return PICK_OLD;
    if ((pool = classpick_pool(v)) == -1 || !classpick_uses_pool(ch[cn].flags, pool)) return PICK_NOT_A_PICK;
    if (classpick_has(p, v)) return PICK_HAVE;
    if (classpick_count(p, pool) >= PICKS_EACH) return PICK_FULL;
    if (!classpick_open(p, cn, pool)) return PICK_LEVEL;

    for (n = 0; n < PICKS_MAX && p->pick[n]; n++);
    if (n == PICKS_MAX) return PICK_FULL;

    p->pick[n] = v;
    classpick_fit(p, cn);

    return PICK_OK;
}

int classpick_change_price(const struct classpick_ppd *p) {
    return p->changes < PICK_FREE_CHANGES ? 0 : PICK_CHANGE_ESSENCE;
}

int classpick_change(struct classpick_ppd *p, int cn, int from, int to) {
    int n, freed, cost, most = raise_limit(to, !!(ch[cn].flags & CF_ARCH));

    if (!classpick_on()) return PICK_OFF;
    if (p->version < 1) return PICK_OLD;
    if (classpick_pool(to) == -1 || !classpick_uses_pool(ch[cn].flags, classpick_pool(to))) return PICK_NOT_A_PICK;
    if (!classpick_has(p, from)) return PICK_NOT_CHOSEN;
    if (classpick_has(p, to)) return PICK_HAVE;
    if (classpick_pool(from) != classpick_pool(to)) return PICK_SAME_POOL;

    for (n = 0; p->pick[n] != from; n++);
    p->pick[n] = to;
    p->changes++;

    freed = ch[cn].exp_used;
    classpick_fit(p, cn);
    freed -= ch[cn].exp_used;

    while (ch[cn].value[1][to] < most && (cost = raise_cost(to, ch[cn].value[1][to])) <= freed) {
        ch[cn].value[1][to]++;
        ch[cn].exp_used += cost;
        freed -= cost;
    }

    return PICK_OK;
}
