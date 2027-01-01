/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Random dungeons: how strong, what they pay, who may do what, and the
 * messages to the client, see dungeon.h. Plain numbers in and out.
 */

#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "dungeon.h"
#include "nolimit.h"
#include "killshare.h"

#define LENGTH(a) ((int)(sizeof(a) / sizeof((a)[0])))

// ---- monsters ----

// tools/builds/dungeonrate.py reads this and the next table, one line per entry
const struct dun_kind dun_kind[DUNK_KINDS] = {
    // hp, mana, armor, weapon, speed, attack; armor -440: none, they all have armor_spell_med
    {100, 0, 0, 0, 0, 100}, // NONE
    {40, 0, -440, -200, 170, 100}, // SWARM, a small demon
    {100, 0, -440, -60, 40, 100}, // PLAIN
    {147, 0, -440, 0, -100, 100}, // BRUTE, a big demon with his heavy blow
    {40, 160, -440, 0, -50, 0}, // CASTER
    {700, 100, -440, 0, 0, 100}, // BOSS, he casts only what he marks on the ground
};

// Monsters for so many players, percent. Together they make a group of any size take about as long as one.
const int dun_size_count[PARTY_MAX + 1] = {100, 100, 130, 155, 175, 190, 200};
const int dun_size_hp[PARTY_MAX + 1] = {100, 100, 135, 170, 210, 250, 290};

// Raised values of a monster: between two lines evenly. Up to 55 those of the demons in the
// pentagrams, above less than that, because mages die to five of those at once (dungeonrate.py).
static const struct {
    int level, hp, mana, wis, body, fight, tactics, side;
} dun_value[] = {
    {10, 10, 10, 10, 10, 9, 9, 3},
    {15, 12, 10, 15, 15, 17, 17, 6},
    {20, 18, 15, 15, 20, 24, 24, 12},
    {25, 18, 15, 20, 26, 31, 30, 15},
    {30, 25, 20, 25, 32, 39, 39, 19},
    {38, 30, 25, 35, 42, 50, 49, 24},
    {45, 42, 35, 45, 50, 62, 58, 28},
    {55, 45, 35, 62, 64, 73, 72, 36},
    {65, 58, 50, 72, 74, 82, 82, 43},
    {80, 64, 60, 80, 80, 87, 82, 50},
    {90, 70, 65, 86, 86, 92, 88, 55},
    {102, 78, 70, 94, 94, 99, 95, 60},
};

static int between(int x, int x1, int y1, int x2, int y2) {
    if (x <= x1) return y1;
    if (x >= x2) return y2;
    return y1 + ((y2 - y1) * (x - x1) * 2 + (x2 - x1)) / ((x2 - x1) * 2);
}

static int percent(int value, int per) { return (value * per + 50) / 100; }

void dun_monster_values(int kind, int level, int size, short *value) {
    const struct dun_kind *k = dun_kind + (kind > DUNK_NONE && kind < DUNK_KINDS ? kind : DUNK_NONE);
    int n;

#define VAL(what) between(level, dun_value[n].level, dun_value[n].what, dun_value[n + 1].level, dun_value[n + 1].what)
    for (n = 0; n < LENGTH(dun_value) - 2 && level > dun_value[n + 1].level; n++);
    size = size < 1 ? 1 : size > PARTY_MAX ? PARTY_MAX
                                           : size;

    value[V_HP] = max(3, percent(percent(VAL(hp), k->hp), dun_size_hp[size]));
    value[V_ENDURANCE] = 10;
    value[V_MANA] = percent(VAL(mana), k->mana);
    value[V_WIS] = VAL(wis);
    value[V_INT] = value[V_AGI] = value[V_STR] = VAL(body);
    value[V_HAND] = value[V_PARRY] = value[V_IMMUNITY] = VAL(fight);
    value[V_ATTACK] = percent(VAL(fight), k->attack);
    value[V_FIRE] = k->mana ? VAL(fight) : 0;
    value[V_FLASH] = kind == DUNK_BOSS ? VAL(fight) : 0;
    value[V_TACTICS] = VAL(tactics);
    value[V_SURROUND] = value[V_PERCEPT] = VAL(side);
    value[V_REGENERATE] = value[V_MEDITATE] = 1;
#undef VAL
}

// ---- pay ----

// What an hour in the pentagrams gives a normal player with typical gear and the normal
// rank, missions included: the table of docs/missions.md.
static const struct {
    int level, exp;
} rate[] = {{1, 3000}, {10, 17000}, {20, 32000}, {30, 50000}, {40, 78000}, {50, 120000}, {60, 164000}, {70, 229000}, {80, 290000}, {90, 312000}, {100, 289000}};

int dun_rate(int level) {
    int n;

    for (n = 0; n < LENGTH(rate) - 2 && level > rate[n + 1].level; n++);
    return between(level, rate[n].level, rate[n].exp, rate[n + 1].level, rate[n + 1].exp);
}

int dun_pay_level(int depth, int level) { return max(1, min(depth, level + DUN_PAY_ABOVE)); }

int dun_percent(int slain, int monsters) {
    int want = monsters * DUN_FULL_PAY / 100;

    if (slain < 1) return 0;
    return want < 1 || slain >= want ? 100 : slain * 100 / want;
}

int dun_run_exp(int depth, int level) { return (long long)dun_rate(dun_pay_level(depth, level)) * DUN_RUN_TIME / 3600; }

int dun_kill_part(int depth, int level, int monsters, int players) {
    if (depth + 10 < level) return 0; // death.c kill_score_level()
    return monsters * depth * (100 + KILLSHARE_BONUS * (players - 1)) / (100 * players); // combat.c killshare_split()
}

int dun_shrine_exp(int depth, int level, int percent, int own) {
    int all = dun_run_exp(depth, level) * percent / 100;

    return max(all * DUN_SHRINE_LEAST / 100, all - own);
}

int dun_level_value(int level) { return (level + 1) * (level + 1) * (level + 1) * (level + 1) - level * level * level * level; }

int dun_first_exp(int depth, int level) {
    return max(dun_level_value(dun_pay_level(depth, level)) / DUN_FIRST_LEVEL, dun_run_exp(depth, level) * DUN_FIRST_EXP / 100);
}

// Fair military points an hour, in hundredths, by level of the dungeon: the table of
// docs/missions.md. When that changes, these two tables are all there is to change here.
static const struct {
    int level, points;
} point_rate[] = {{10, 1300}, {20, 1300}, {30, 1500}, {40, 2100}, {50, 2500}, {60, 2900}, {70, 3300}, {80, 3400}, {90, 3400}, {100, 3400}};

static int run_points(int level) {
    int n;

    for (n = 0; n < LENGTH(point_rate) - 2 && level > point_rate[n + 1].level; n++);
    return between(level, point_rate[n].level, point_rate[n].points, point_rate[n + 1].level, point_rate[n + 1].points) * DUN_RUN_TIME / 3600;
}

int dun_worth(int depth, int level) { return max(0, min(100, 100 - (level - DUN_WORTH_BELOW - depth) * DUN_WORTH_LESS)); }

int dun_military(int depth, int level) { return run_points(dun_pay_level(depth, level)) * dun_worth(depth, level) / 100; }

// the first time like its exp: so many runs' worth, and not less than this
int dun_first_military(int depth, int level) {
    int pay = dun_pay_level(depth, level);

    return max(5 + pay / 3, run_points(pay) * DUN_FIRST_EXP / 10000);
}

// Stones found in the pentagrams in an hour, and the strength of one: earth, fire, ice (create.c)
#define STONES_AN_HOUR 20
#define STONE_EARTH 49
#define STONE_FIRE 75
#define STONE_ICE 99

int dun_orb_strength(int depth, int level) {
    int pay = dun_pay_level(depth, level), stone = pay < 40 ? STONE_EARTH : pay < 70 ? STONE_FIRE
                                                                                     : STONE_ICE;

    if (nolimit_on) stone = stone_strength(pay < 40 ? 0x17 : pay < 70 ? 0x15
                                                                      : 0x16,
                                           pay);

    return STONES_AN_HOUR * stone * DUN_RUN_TIME / 3600 * DUN_STONES_PERCENT / 100 * dun_worth(depth, level) / 100;
}

// ---- 3.5's shrines that work once, without those of enhancement and welding, which every dungeon has now ----

const struct dun_old dun_old[] = {
    {10, 54, 59399, "Shrine of Security"},
    {11, 1, 59392, "Shrine of Indecisiveness"},
    {13, 31, 59395, "Shrine of Living on the Edge"},
    {15, 11, 59393, "Shrine of Bribes"},
    {20, 64, 59400, "Shrine of the Jobless"},
    {22, 12, 59393, "Shrine of Bribes"},
    {24, 2, 59392, "Shrine of Indecisiveness"},
    {26, 32, 59395, "Shrine of Living on the Edge"},
    {29, 55, 59399, "Shrine of Security"},
    {30, 50, 59397, "Shrine of Vitality"},
    {34, 13, 59393, "Shrine of Bribes"},
    {36, 33, 59395, "Shrine of Living on the Edge"},
    {37, 51, 59403, "Shrine of Death"},
    {38, 3, 59392, "Shrine of Indecisiveness"},
    {41, 56, 59399, "Shrine of Security"},
    {42, 34, 59395, "Shrine of Living on the Edge"},
    {43, 4, 59392, "Shrine of Indecisiveness"},
    {45, 65, 59401, "Shrine of the Jobless"},
    {48, 14, 59393, "Shrine of Bribes"},
    {51, 52, 59398, "Shrine of Braveness"},
    {54, 15, 59393, "Shrine of Bribes"},
    {57, 5, 59392, "Shrine of Indecisiveness"},
    {58, 57, 59399, "Shrine of Security"},
    {59, 35, 59395, "Shrine of Living on the Edge"},
    {61, 66, 59401, "Shrine of the Jobless"},
    {64, 6, 59392, "Shrine of Indecisiveness"},
    {66, 36, 59395, "Shrine of Living on the Edge"},
    {67, 16, 59393, "Shrine of Bribes"},
    {69, 58, 59399, "Shrine of Security"},
    {74, 37, 59395, "Shrine of Living on the Edge"},
    {75, 59, 59399, "Shrine of Security"},
    {76, 7, 59392, "Shrine of Indecisiveness"},
    {78, 17, 59393, "Shrine of Bribes"},
    {82, 67, 59401, "Shrine of the Jobless"},
    {83, 8, 59392, "Shrine of Indecisiveness"},
    {85, 60, 59399, "Shrine of Security"},
    {86, 18, 59393, "Shrine of Bribes"},
    {88, 38, 59395, "Shrine of Living on the Edge"},
    {91, 39, 59395, "Shrine of Living on the Edge"},
    {93, 19, 59393, "Shrine of Bribes"},
    {94, 61, 59399, "Shrine of Security"},
    {96, 9, 59392, "Shrine of Indecisiveness"},
    {97, 68, 59401, "Shrine of the Jobless"},
};
const int dun_olds = LENGTH(dun_old);

const struct dun_old *dun_old_pick(int depth, const unsigned int *used, unsigned int roll) {
    const struct dun_old *fits[LENGTH(dun_old)];
    int n, cnt = 0;

    for (n = 0; n < dun_olds; n++)
        if (dun_old[n].depth <= depth && !(used[dun_old[n].nr / 32] & (1u << (dun_old[n].nr & 31)))) fits[cnt++] = dun_old + n;
    return cnt ? fits[roll % cnt] : NULL;
}

// ---- levels ----

int dun_next_level(int continuity) { return max(DUN_LOWEST, min(DUN_HIGHEST + 1, continuity)); }

int dun_may_open(int depth, int continuity) { return depth >= DUN_LOWEST && depth <= DUN_HIGHEST && depth <= dun_next_level(continuity); }

// with a group one may skip a level: the boss may be one above what one could have opened
int dun_unlock(int depth, int continuity) {
    int next = dun_next_level(continuity);

    return depth <= next + 1 && depth >= next ? depth + 1 : next;
}

int dun_is_paid(const struct dungeon_ppd *p, int depth) { return p->paid[(depth / 32) & 3] >> (depth & 31) & 1; }

void dun_set_paid(struct dungeon_ppd *p, int depth) { p->paid[(depth / 32) & 3] |= 1u << (depth & 31); }

void dun_sync(struct dungeon_ppd *p, int continuity) {
    int n;

    for (n = max(DUN_LOWEST, p->seen); n < continuity && n <= DUN_HIGHEST; n++) dun_set_paid(p, n);
    if (continuity > p->seen) p->seen = continuity;
}

int dun_closes_at(const struct dun_clock *c) {
    int done = c->done_since ? c->done_since + DUN_DONE_TIME * c->tps : 0, empty = c->empty_since ? c->empty_since + DUN_EMPTY_TIME * c->tps : 0;

    if (done && empty) return min(done, empty);
    return done ? done : empty;
}

// ---- messages ----

static unsigned char *put8(unsigned char *b, int v) {
    *b = v;
    return b + 1;
}

static unsigned char *put16(unsigned char *b, int v) {
    b[0] = v;
    b[1] = v >> 8;
    return b + 2;
}

static unsigned char *put_text(unsigned char *b, const char *s) {
    int len = min(60, (int)strlen(s));

    *b = len;
    memcpy(b + 1, s, len);
    return b + 1 + len;
}

int dun_msg_start(unsigned char *b, unsigned int number, int first, int level, int x, int y, int players, int type) {
    unsigned char *p = put8(b, 1);

    p = put16(p, number & 0xffff);
    p = put16(p, number >> 16);
    p = put8(p, first ? 1 : 0);
    p = put8(p, level);
    p = put16(p, x);
    p = put16(p, y);
    p = put8(p, DUN_SIZE);
    p = put8(p, DUN_SIZE);
    p = put8(p, players);
    p = put8(p, DUN_FULL_PAY);
    p = put_text(p, dun_type[type].name);
    return p - b;
}

int dun_msg_tiles(unsigned char *b, const struct dun_layout *l, const unsigned long long *known) {
    unsigned char *p = b + 2;
    int x, y, runs = 0, end, n, gap;

    for (y = 0; y < DUN_SIZE; y++) {
        for (x = 0; x < DUN_SIZE; x = end) {
            end = x + 1;
            if (!(known[y] >> x & 1)) continue;
            for (n = end, gap = 0; n < DUN_SIZE && gap < 12; n++) { // a new run costs as much as 12 tiles of nothing
                if (known[y] >> n & 1) end = n + 1, gap = 0;
                else gap++;
            }
            if (runs == 255) return 0; // can't be: at most 3 a line
            runs++;
            p = put8(p, y);
            p = put8(p, x);
            p = put8(p, end - x);
            memset(p, 0, (end - x + 3) / 4);
            for (n = x; n < end; n++) {
                int v = known[y] >> n & 1 ? l->tile[y][n] == DUN_FLOOR ? 1 : l->tile[y][n] == DUN_WALL ? 2
                                                                                                       : 3
                                          : 0;

                p[(n - x) / 4] |= v << ((n - x) % 4 * 2);
            }
            p += (end - x + 3) / 4;
        }
    }
    if (!runs) return 0;
    b[0] = 2;
    b[1] = runs;
    return p - b;
}

int dun_msg_marks(unsigned char *b, const struct dun_mark_state *m, int cnt) {
    unsigned char *p = put8(put8(b, 3), cnt);
    int n;

    for (n = 0; n < cnt; n++) {
        p = put8(p, m[n].id);
        p = put8(p, m[n].x);
        p = put8(p, m[n].y);
        p = put8(p, m[n].what);
        p = put8(p, m[n].flags);
        p = put_text(p, m[n].name);
    }
    return p - b;
}

int dun_msg_state(unsigned char *b, int state, int slain, int monsters, int pay, int seconds, int left) {
    unsigned char *p = put8(put8(b, 4), state);

    p = put16(p, slain);
    p = put16(p, monsters);
    p = put8(p, pay);
    p = put16(p, seconds < 0 || seconds > 65534 ? 65535 : seconds);
    p = put8(p, left);
    return p - b;
}

int dun_msg_end(unsigned char *b, int reason) { return put8(put8(b, 5), reason) - b; }
