/*
 * How lightning balls, Frostbolts and fireballs fly (src/effect.c): those of
 * players alike in all directions, balls and bolts through monsters, those of
 * monsters as in 3.5. The real effect.c, los.c and lordbody.c and the bolt cut
 * out of classfight.c, on an empty map.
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

enum { MAGE = 1, // a player
       FOE, // players: may be attacked anywhere
       PARTY, // could be, but is in his party
       FRIEND, // another one, no war
       CASTER, // a monster
       LORD,
       LORD2,
       DEMON,
       CHARS = DEMON + 12 };
#define EFFECTS 60
#define X 100 // where the mage stands
#define Y 100
#define BALL_TICKS (TICKS * 5)

struct map *map;
struct character *ch;
struct effect *ef;
struct item *it;
int maxchars = CHARS, maxeffect = EFFECTS, ticker = 1000, areaID = 4;
int mem_usage;
static int hits[CHARS], lost[CHARS], least[CHARS], slows[CHARS], failed, checks;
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
static int burst[2], bursts; // the tile a fireball came from when it burst
void sound_area(int x, int y, int type) {
    if (type == 6) burst[0] = x, burst[1] = y, bursts++;
}
void update_char(int cn) {}
void destroy_item(int in) {}
int edemon_reduction(int cn, int str) { return str; }
int get_char_clan(int cn) { return 0; }
int clan_alliance_self(int c1, int c2) { return 0; }
int is_visible(int cn, int co) { return 1; }
int char_see_char(int cn, int co) { return 1; }
int char_see_char_nolos(int cn, int co) { return 1; }
int can_attack(int cn, int co) { // players only where they are at war
    return cn != co && (!(ch[cn].flags & CF_PLAYER) || !(ch[co].flags & CF_PLAYER) || co == FOE || co == PARTY);
}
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
    if (!least[cn] || dam < least[cn]) least[cn] = dam;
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
    ch[cn].tox = ch[cn].toy = 0;
    ch[cn].serial = cn + 50;
    ch[cn].flags = CF_USED | (cn <= FRIEND ? CF_PLAYER : 0);
    if (!x) return;
    map[x + y * MAXMAP].ch = cn;
    map[x + y * MAXMAP].flags |= MF_TMOVEBLOCK;
}

static void walks(int cn, int x, int y) { // from where he stands to there
    ch[cn].tox = x;
    ch[cn].toy = y;
    map[x + y * MAXMAP].flags |= MF_TMOVEBLOCK;
}

static void flag(int x, int y, unsigned long long flags) { map[x + y * MAXMAP].flags |= flags; }
static void wall(int x, int y) { flag(x, y, MF_MOVEBLOCK | MF_SIGHTBLOCK); }

static void clear(void) {
    int cn;

    for (cn = 1; cn < CHARS; cn++) put(cn, 0, 0);
    memset(map, 0, sizeof(struct map) * MAXMAP * MAXMAP);
    memset(los, 0, sizeof(struct los));
    put(MAGE, X, Y);
}

static int path[BALL_TICKS + 1][2]; // its tile after each tick, from where it started
static void (*each_tick)(int fn);

// returns how many ticks it flew
static int fly(int fn) {
    int serial = ef[fn].serial, t;

    memset(hits, 0, sizeof(hits));
    memset(lost, 0, sizeof(lost));
    memset(least, 0, sizeof(least));
    memset(slows, 0, sizeof(slows));
    memset(path, 0, sizeof(path));
    for (t = 0; t <= BALL_TICKS; t++) {
        ticker++;
        tick_effect();
        if (!ef[fn].type || ef[fn].serial != serial) break;
        if (ef[fn].field_cnt) path[t][0] = ef[fn].m[0] % MAXMAP - ef[fn].frx, path[t][1] = ef[fn].m[0] / MAXMAP - ef[fn].fry;
        if (each_tick) each_tick(fn);
    }
    return t;
}

static int ball_of(int cn, int dx, int dy) {
    ticker += 24 - ticker % 24; // lightning strikes every fourth tick
    return fly(create_ball(cn, ch[cn].x, ch[cn].y, ch[cn].x + dx, ch[cn].y + dy, 50));
}

static int bolt_of(int cn, int dx, int dy) {
    int fn = create_fireball(cn, ch[cn].x, ch[cn].y, ch[cn].x + dx, ch[cn].y + dy, 50);

    ef[fn].type = EF_FROSTBOLT;
    ef[fn].stop = ticker + FROST_RANGE + 1;
    return fly(fn);
}

static int ball(int dx, int dy) { return ball_of(MAGE, dx, dy); }
static int bolt(int dx, int dy) { return bolt_of(MAGE, dx, dy); }

// 2: hit by the bolt, 1: chilled by its aura, 0: nothing, -1: something that must not be
static int got(int cn) {
    int full = frost_damage(50, 50, 0);

    if (!hits[cn]) return slows[cn] ? -1 : 0;
    if (hits[cn] != 1 || slows[cn] != 1) return -1;
    return lost[cn] == full ? 2 : lost[cn] == full * FROST_AURA / 100 ? 1
                                                                      : -1;
}

static const int dir[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};

// the eight ways to turn and mirror the map: dx,dy as image n sees it
static void image(int n, int dx, int dy, int *x, int *y) {
    *x = (n & 4) ? dy : dx;
    *y = (n & 4) ? dx : dy;
    if (n & 1) *x = -*x;
    if (n & 2) *y = -*y;
}

// wherever it is aimed, every mirror image of the throw flies over the mirrored tiles, as long, and strikes as often
static void test_mirrors(void) {
    static int first[BALL_TICKS + 1][2];
    int dx, dy, n, t, x, y, same, what, ticks, want = 0, struck = 0, ex, ey;

    for (what = 0; what < 2; what++) {
        for (dx = 0; dx <= 12; dx++) {
            for (dy = 0; dy <= dx; dy++) {
                if (!dx) continue;
                for (n = 0; n < 8; n++) {
                    clear();
                    image(n, dx, dy, &x, &y);
                    image(n, 5, 3, &ex, &ey);
                    put(DEMON, X + ex, Y + ey);
                    ticks = what ? bolt(x, y) : ball(x, y);
                    holds("it flies its whole range", x, y, ticks == (what ? FROST_RANGE : BALL_TICKS - 1));
                    holds("so many tiles", x, y, max(abs(path[ticks - 1][0]), abs(path[ticks - 1][1])) == (what ? FROST_RANGE : 15));
                    if (!n) memcpy(first, path, sizeof(path)), want = hits[DEMON] * 1000 + lost[DEMON];
                    for (t = 0, same = 1; t < ticks; t++) {
                        image(n, first[t][0], first[t][1], &ex, &ey);
                        if (path[t][0] != ex || path[t][1] != ey) same = 0;
                        if (dx == dy && abs(path[t][0]) != abs(path[t][1])) same = 0;
                    }
                    holds(what ? "a bolt flies alike in all directions" : "a ball flies alike in all directions", x, y, same);
                    holds("and hurts as often", x, y, hits[DEMON] * 1000 + lost[DEMON] == want);
                    struck += hits[DEMON];
                }
            }
        }
    }
    holds("many were struck", struck, 0, struck > 5000);
}

// an opponent right beside the mage stops only what is thrown at him
static void test_beside(void) {
    int d, n, at;

    for (d = 0; d < 8; d++) {
        for (n = 0; n < 8; n++) {
            for (at = 1; at < 9; at += 4) { // from the mage or from a tile further out
                clear();
                put(FOE, X + dir[d][0] * (at - 1) + dir[n][0], Y + dir[d][1] * (at - 1) + dir[n][1]);
                if (ch[MAGE].x == 0 || map[X + Y * MAXMAP].ch != MAGE) continue;
                holds("a ball past an opponent", d, n, (ball(dir[d][0] * 8, dir[d][1] * 8) > 100) == (n != d && !(at > 1 && n == (d + 4) % 8)));
                holds("a bolt past an opponent", d, n, (bolt(dir[d][0] * 8, dir[d][1] * 8) == FROST_RANGE) == (n != d && !(at > 1 && n == (d + 4) % 8)));
                holds("he is hit or chilled", d, n, got(FOE) == (n != d && !(at > 1 && n == (d + 4) % 8) ? 1 : 2));
            }
        }
    }
}

static void test_walls(void) {
    int d, at, ends, two;

    for (d = 0; d < 8; d++) {
        int dx = dir[d][0], dy = dir[d][1];

        for (at = 1; at < 8; at += 3) {
            clear();
            wall(X + dx * at, Y + dy * at);
            put(DEMON, X + dx * (at + 1), Y + dy * (at + 1));
            holds("a wall stops a ball", d, at, ball(dx * 8, dy * 8) == at * 8 - 5);
            holds("and a bolt", d, at, bolt(dx * 8, dy * 8) == at - 1);
            holds("nobody behind it is hit, a little cold comes round it", d, at, got(DEMON) < 2);
            if (!dx || !dy) continue;

            // corners: two walls that meet there have no gap, one wall doesn't matter, nor do two characters
            for (two = 0; two < 5; two++) {
                clear();
                put(DEMON, X + dx * (at + 1), Y + dy * (at + 1));
                if (two == 0 || two == 1) wall(X + dx * at, Y + dy * (at - 1));
                if (two == 0 || two == 2) wall(X + dx * (at - 1), Y + dy * at);
                if (two == 3) put(DEMON + 1, X + dx * at, Y + dy * (at - 1)), put(FOE, X + dx * (at - 1), Y + dy * at);
                if (two == 4) flag(X + dx * at, Y + dy * (at - 1), MF_MOVEBLOCK | MF_FIRETHRU), wall(X + dx * (at - 1), Y + dy * at);
                ends = !two;
                holds("a ball and a corner", d * 10 + at, two, (ball(dx * 8, dy * 8) < 100) == ends);
                holds("a bolt and a corner", d * 10 + at, two, (bolt(dx * 8, dy * 8) < FROST_RANGE) == ends);
                holds("who is behind it", d * 10 + at, two, (got(DEMON) == 2) == !ends); // sight, and with it the aura, does go through such a corner (los.c)
            }
            clear();
            flag(X + dx * at, Y + dy * (at - 1), MF_TMOVEBLOCK); // a closed door, nobody there
            wall(X + dx * (at - 1), Y + dy * at);
            holds("a door is a wall", d, at, ball(dx * 8, dy * 8) < 100 && bolt(dx * 8, dy * 8) < FROST_RANGE);
        }
    }
    clear();
    flag(X + 3, Y, MF_MOVEBLOCK | MF_FIRETHRU);
    put(DEMON, X + 5, Y);
    bolt(8, 0);
    expect("over what fire goes through", got(DEMON), 2);
    clear();
    flag(X + 3, Y, MF_TMOVEBLOCK);
    put(DEMON, X + 5, Y);
    bolt(8, 0);
    expect("a closed door stops it", got(DEMON), 0);
}

static void test_monsters(void) {
    int d, n, t, alone;

    for (d = 0; d < 8; d++) {
        int dx = dir[d][0], dy = dir[d][1];

        clear();
        for (n = 0; n < 5; n++) put(DEMON + n, X + dx * (n * 2 + 1), Y + dy * (n * 2 + 1));
        put(DEMON + 5, X + dx * 11, Y + dy * 11); // out of range
        t = bolt(dx * 3, dy * 3);
        expect("a bolt flies through five demons", t, FROST_RANGE);
        for (n = 0; n < 5; n++) expect("each of them is hit, once", got(DEMON + n), 2);
        expect("the one behind its range isn't hit", got(DEMON + 5) < 2, 1);

        t = ball(dx * 3, dy * 3);
        expect("a ball flies through them", t, BALL_TICKS - 1);
        for (n = 0; n < 5; n++) holds("and strikes each", d, n, hits[DEMON + n] >= 6);

        // who stands in front takes nothing from the one behind
        clear();
        put(DEMON, X + dx * 5, Y + dy * 5);
        ball(dx * 8, dy * 8);
        alone = hits[DEMON];
        clear();
        put(DEMON, X + dx * 5, Y + dy * 5);
        put(DEMON + 1, X + dx * 2, Y + dy * 2);
        ball(dx * 8, dy * 8);
        expect("as often as if it were alone", hits[DEMON], alone);
    }

    clear();
    put(DEMON, X + 5, Y + 1);
    walks(DEMON, X + 5, Y);
    bolt(8, 0);
    expect("one that walks into its way is hit, once", got(DEMON), 2);
}

// percent of its damage that a strike did to him when it struck most at once
static int share(int cn) { return (least[cn] * 600 + 50000) / 100000; }

static void test_shares(void) {
    static const int at[8] = {0, 1, -1, 2, -2, 3, -3, 0}; // all in reach at the same time
    static const int percent[9] = {100, 100, 90, 80, 70, 56, 46, 40, 35};
    int n, k;

    for (n = 1; n <= 8; n++) {
        clear();
        for (k = 0; k < n; k++) put(DEMON + k, X + 8 + k / 7, Y + at[k]);
        ball(12, 0);
        for (k = 0; k < n; k++) expect("a ball does as much to each of so many as in 3.5", share(DEMON + k), percent[n]);
    }
}

static int fire_of(int cn, int dx, int dy) {
    bursts = 0;
    return fly(create_fireball(cn, ch[cn].x, ch[cn].y, ch[cn].x + dx, ch[cn].y + dy, 50));
}

static int everybody(int cn, int co) { return cn != co; }

// the same walls and demons turned and mirrored: a fireball bursts at the mirrored place and hits the same. Where nothing is
// uneven it does what it always did, and what monsters throw is as it was everywhere
static void test_fireballs(void) {
    int what[24][3], n, i, k, x, y, dx, dy, ex, ey, cnt = 0, same = 0, total, first[CHARS], from[2] = {0, 0}, ticks = 0, t, alike, corner = 0;

    srand(7);
    for (k = 0; k < 3000; k++) {
        dx = rand() % 9, dy = rand() % 9;
        if (max(dx, dy) < 2) continue;
        for (i = 0; i < 24; i++) what[i][0] = rand() % 19 - 9, what[i][1] = rand() % 19 - 9, what[i][2] = i < 12 ? DEMON + i : 0;
        for (n = 0; n < 8; n++) {
            clear();
            for (i = 0; i < 24; i++) {
                image(n, what[i][0], what[i][1], &x, &y);
                if (map[X + x + (Y + y) * MAXMAP].ch || (map[X + x + (Y + y) * MAXMAP].flags & MF_MOVEBLOCK)) continue;
                if (what[i][2]) put(what[i][2], X + x, Y + y);
                else wall(X + x, Y + y);
            }
            image(n, dx, dy, &ex, &ey);
            t = fire_of(MAGE, ex, ey);
            for (i = total = 0; i < CHARS; i++) total += hits[i];
            if (!n) memcpy(first, hits, sizeof(hits)), from[0] = bursts ? burst[0] - X : 99, from[1] = bursts ? burst[1] - Y : 99, ticks = t, cnt += bursts;
            image(n, from[0], from[1], &x, &y);
            holds("a fireball flies alike in all directions", ex, ey, t == ticks && !memcmp(first, hits, sizeof(hits)) && bursts == (from[0] != 99));
            if (bursts) holds("and bursts alike", ex, ey, burst[0] == X + x && burst[1] == Y + y);
            if (bursts) holds("as its driver knows, who does not look for walls around it", ex, ey, ishit_fireball(MAGE, X, Y, X + ex, Y + ey, everybody) >= total);
            if (n) continue;

            // towards higher x and y nothing was wrong but the corners
            ch[MAGE].flags &= ~CF_PLAYER;
            t = fire_of(MAGE, ex, ey);
            alike = t == ticks && !memcmp(first, hits, sizeof(hits));
            same += alike;
            corner += !alike;
            holds("only a corner makes it differ from before", ex, ey, alike || dx == dy || t >= ticks);
        }
    }
    holds("many burst", cnt, 0, cnt > 1000);
    holds("and nearly all as before", same, corner, same > 2000 && corner < same / 20);

    for (n = 0; n < 8; n++) { // who stands beside the mage or beside its way is no obstacle
        for (i = 0; i < 8; i++) {
            for (k = 1; k < 7; k += 5) {
                if (i == n || (k > 1 && i == (n + 4) % 8)) continue;
                clear();
                put(DEMON, X + dir[n][0] * (k - 1) + dir[i][0], Y + dir[n][1] * (k - 1) + dir[i][1]);
                put(DEMON + 1, X + dir[n][0] * 10, Y + dir[n][1] * 10);
                put(DEMON + 2, X + dir[n][0] * 12, Y + dir[n][1] * 12);
                fire_of(MAGE, dir[n][0] * 5, dir[n][1] * 5);
                holds("past somebody beside its way", n * 10 + i, k, hits[DEMON + 1] == 1 && !hits[DEMON]);
                holds("and no further than the first it meets", n * 10 + i, k, !hits[DEMON + 2]);
                holds("the burst is where he stands", n * 10 + i, k, burst[0] == X + dir[n][0] * 9 && burst[1] == Y + dir[n][1] * 9);
            }
        }
        if (!dir[n][0] || !dir[n][1]) continue;
        clear(); // two walls that meet at a corner: it bursts before them
        wall(X + dir[n][0] * 5, Y + dir[n][1] * 4);
        wall(X + dir[n][0] * 4, Y + dir[n][1] * 5);
        put(DEMON, X + dir[n][0] * 7, Y + dir[n][1] * 7);
        put(DEMON + 1, X + dir[n][0] * 3, Y + dir[n][1] * 4);
        fire_of(MAGE, dir[n][0] * 8, dir[n][1] * 8);
        expect("not through a closed corner", hits[DEMON], 0);
        expect("its blast is on this side", hits[DEMON + 1], 1);
        clear();
        put(LORD, X + dir[n][0] * 7, Y + dir[n][1] * 7);
        lordbody_add(LORD);
        fire_of(MAGE, dir[n][0] * 8, dir[n][1] * 8);
        expect("a lord is hit", hits[LORD], 1);
        expect("at the edge of his body", burst[0], X + dir[n][0] * 5);
    }
}

static int runner_x;
static void runs(int fn) { // a demon as fast as the bolt: on its tile after every tick
    int x = ef[fn].m[0] % MAXMAP;

    if (x > runner_x) put(DEMON, x, Y), runner_x = x;
}

static void test_runner(void) {
    clear();
    put(DEMON, X + 2, Y);
    runner_x = X + 2;
    each_tick = runs;
    bolt(8, 0);
    each_tick = NULL;
    expect("a demon that runs along with it is hit once", got(DEMON), 2);
}

static void test_players(void) {
    int d, who, where, stops;
    static const unsigned long long places[3] = {0, MF_CLAN, MF_ARENA};

    for (d = 0; d < 8; d++) {
        int dx = dir[d][0], dy = dir[d][1];

        for (where = 0; where < 3; where++) {
            for (who = FOE; who <= FRIEND; who++) {
                for (stops = 0; stops < 2; stops++) { // stands there, walks there
                    int ends = where || who == FOE;

                    clear();
                    put(who, X + dx * 4 + (stops ? -dy : 0), Y + dy * 4 + (stops ? dx : 0));
                    if (stops) walks(who, X + dx * 4, Y + dy * 4);
                    flag(X + dx * 4, Y + dy * 4, places[where]);
                    put(DEMON, X + dx * 8, Y + dy * 8);

                    holds("a ball at a player", d * 10 + where, who, (ball(dx, dy) < 100) == ends);
                    holds("a bolt at a player", d * 10 + where, who, (bolt(dx, dy) < FROST_RANGE) == ends);
                    holds("he is hit if he may be", d * 10 + where, who, got(who) == (who == FOE ? 2 : 0));
                    holds("and protects who is behind him, or not", d * 10 + where, who, got(DEMON) == (ends ? 0 : 2));
                }
            }
        }
    }
    clear();
    walks(MAGE, X + 1, Y);
    flag(X + 1, Y, MF_ARENA);
    expect("nobody is in his own way", ball(8, 0), BALL_TICKS - 1);
    expect("nor in that of his bolt", bolt(8, 0), FROST_RANGE);
    expect("unhurt", hits[MAGE], 0);

    clear();
    put(DEMON, X + 3, Y);
    put(FOE, X + 6, Y);
    put(DEMON + 1, X + 9, Y);
    bolt(8, 0);
    expect("through a demon", got(DEMON), 2);
    expect("into the opponent behind him", got(FOE), 2);
    expect("and no further", got(DEMON + 1), 0);
}

static void test_lords(void) {
    int d, n, side;

    for (d = 0; d < 8; d++) {
        int dx = dir[d][0], dy = dir[d][1];

        for (side = -1; side <= 1; side++) { // at him and past his centre
            clear();
            put(LORD, X + dx * 5 - dy * side * (dx ? dy ? 0 : 1 : 1), Y + dy * 5 + dx * side * (dy ? dx ? 0 : 1 : 1));
            lordbody_add(LORD);
            put(DEMON, X + dx * 9, Y + dy * 9);
            expect("a bolt flies through a lord", bolt(dx * 8, dy * 8), FROST_RANGE);
            expect("and hits him once", got(LORD), 2);
            expect("and the demon behind him", got(DEMON), 2);
            expect("a ball too", ball(dx * 8, dy * 8), BALL_TICKS - 1);
            holds("which strikes both", d, side, hits[LORD] > 10 && hits[DEMON] > 10);
        }
        clear();
        put(LORD, X + dx * 4, Y + dy * 4);
        put(LORD2, X + dx * 6, Y + dy * 6);
        lordbody_add(LORD);
        lordbody_add(LORD2);
        bolt(dx * 8, dy * 8);
        for (n = LORD; n <= LORD2; n++) expect("two whose bodies overlap, each once", got(n), 2);
        clear();
        put(LORD, X + dx, Y + dy);
        lordbody_add(LORD);
        bolt(dx * 8, dy * 8);
        expect("one right beside the mage", got(LORD), 2);
    }
}

// 3.5's flight, for what monsters throw: half or eighth tiles, and where the first thing in the way is
static int old_flight(int cn, int dx, int dy, int step, int most) {
    int x = ch[cn].x * 1024 + 512, y = ch[cn].y * 1024 + 512, n, m, big = max(abs(dx), abs(dy));

    for (n = 0; n < most; n++) {
        x += dx * step / big;
        y += dy * step / big;
        m = x / 1024 + y / 1024 * MAXMAP;
        if (map[m].ch == cn || (!(map[m].flags & MF_TMOVEBLOCK) && ((map[m].flags & MF_FIRETHRU) || !(map[m].flags & MF_MOVEBLOCK)))) continue;
        return n;
    }
    return n;
}

static void test_casters(void) {
    int n, i, dx, dy, x, y, ends = 0, want;

    srand(5);
    for (n = 0; n < 4000; n++) {
        clear();
        put(CASTER, X, Y);
        put(MAGE, 0, 0);
        map[X + Y * MAXMAP].ch = CASTER;
        map[X + Y * MAXMAP].flags |= MF_TMOVEBLOCK;
        for (i = 0; i < 24; i++) {
            x = X + rand() % 17 - 8, y = Y + rand() % 17 - 8;
            if (map[x + y * MAXMAP].ch || (map[x + y * MAXMAP].flags & MF_MOVEBLOCK)) continue;
            if (i < 12) wall(x, y);
            else put(i < 15 ? FOE + i - 12 : DEMON + i - 15, x, y);
        }
        dx = rand() % 17 - 8, dy = rand() % 17 - 8;
        if (!dx && !dy) continue;
        want = old_flight(CASTER, dx, dy, 128, BALL_TICKS - 1);
        holds("a monster's ball flies as in 3.5", dx, dy, ball_of(CASTER, dx, dy) == want);
        ends += want < BALL_TICKS - 1;
        holds("and its driver counts as in 3.5", dx, dy, calc_steps_ball(CASTER, X, Y, X + dx, Y + dy) == old_flight(CASTER, dx, dy, 512, BALL_TICKS / 4));
        i = fire_of(CASTER, dx, dy);
        holds("its fireball too", dx, dy, i == old_flight(CASTER, dx, dy, 512, 46) / 2);
        holds("its bolt too", dx, dy, bolt_of(CASTER, dx, dy) == old_flight(CASTER, dx, dy, 512, FROST_RANGE * 2) / 2);
    }
    holds("most of them met something", ends, 0, ends > 2000);

    for (n = 0; n < 8; n++) {
        clear();
        put(CASTER, X, Y + 20);
        put(DEMON, X + dir[n][0] * 3, Y + 20 + dir[n][1] * 3);
        put(FOE, X + dir[n][0] * 6, Y + 20 + dir[n][1] * 6);
        bolt_of(CASTER, dir[n][0] * 6, dir[n][1] * 6);
        expect("a monster in front of a player still protects him", got(FOE), 0);
    }
}

static void test_driver(void) {
    int d;

    for (d = 0; d < 8; d++) {
        clear();
        put(DEMON, X + dir[d][0] * 3, Y + dir[d][1] * 3);
        expect("the player's driver knows that balls go through", calc_steps_ball(MAGE, X, Y, X + dir[d][0] * 6, Y + dir[d][1] * 6), BALL_TICKS / 4);
        wall(X + dir[d][0] * 5, Y + dir[d][1] * 5);
        expect("but not through walls", calc_steps_ball(MAGE, X, Y, X + dir[d][0] * 6, Y + dir[d][1] * 6), 8);
    }
}

int main(void) {
    map = calloc(MAXMAP * MAXMAP, sizeof(struct map));
    ch = calloc(CHARS, sizeof(struct character));
    it = calloc(2, sizeof(struct item));
    init_los();
    init_effect();

    test_mirrors();
    test_beside();
    test_walls();
    test_monsters();
    test_shares();
    test_fireballs();
    test_runner();
    test_players();
    test_lords();
    test_casters();
    test_driver();

    printf("piercing: %d checks, %d failures\n", checks, failed);
    return failed ? 1 : 0;
}
