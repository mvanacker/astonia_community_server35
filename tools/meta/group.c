/*
 * Group fights of the metagame simulator: two teams on a real clan spawner
 * room. The formulas are fight.c's; what is new here is the map (walls, line
 * of sight, bodies in the way), spells on several targets, healing friends,
 * the jewel rules and how a team plays. Loaded by group.py, simplifications
 * are listed in GROUPS.md. Coordinates are 1..GW-2 inside the room's frame.
 */
#include "fight.c"

#define GW 31 // a room is 29x29 plus a frame
#define NT (GW * GW)
#define FAR 9999
#define MAXSTART 400

enum { M_MOVE = 1, M_SIGHT = 2, M_FIRETHRU = 4, M_SOUND = 8 };
// how a member plays in a group, after stage 1's NPOL values; the order is group.GPOLICY
enum { G_ROLE = NPOL, G_VERSION, G_TARGET, G_REST, G_RETREAT, G_CARRY, G_EARLY, NGPOL };
enum { FRONT, GUARD, SNIPER, DIVER, BACK };
// the rules, after stage 1's NRULE values; the order is group.GRULES
enum { Q_SCENE = NRULE, Q_UNLOCK, Q_TAKE, Q_GLIMIT, NGRULE };
enum { USE = DEAD + 1 };

typedef struct {
    unsigned char flag[NT], see[NT][NT], cry[NT][NT], wall[NT];
    short way[NT][NT]; // walking cost, 2 a step and 3 a diagonal one; one step of cost 2 is 8 ticks
    int spot, doors[16], ndoor, start[MAXSTART], nstart, open;
} Room;

typedef struct { int resting, hide, aimless, hidden; } More;
typedef struct {
    Fight f; // first, so that fight.c's functions work on it
    More m[MAXC];
    const Room *room;
    int owner, since, unlocked, begun, jewel; // clanmaster.c clanspawn_driver
    int carrier[2];
    unsigned char at[NT]; // who stands or steps where, 1 + number
    double *own;
} Group;

// what each member did, for the reports
enum { D_HP, D_SHIELD, D_HEALED, D_FROZEN, D_CRIED, D_DEAD, D_CLAIM, ND };

static Room *rooms[32];

static int tile(int x, int y) { return x + y * GW; }
static int on_map(int x, int y) { return x >= 0 && y >= 0 && x < GW && y < GW; }

// ----- the room -----
// los.c build_los, los_can_see: value of a tile is its ring + 1, 0 when hidden
int sight(const unsigned char *flag, int xc, int yc, unsigned char *out) {
    static const int ring[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
#define CLEAR(x, y) (on_map(x, y) && !(flag[tile(x, y)] & M_SIGHT))
#define IS(x, y, v) (on_map(x, y) && out[tile(x, y)] == (v) && CLEAR(x, y))
#define PUT(x, y, v) (on_map(x, y) && !out[tile(x, y)] ? (void)(out[tile(x, y)] = (unsigned char)(v)) : (void)0)
    memset(out, 0, NT);
    out[tile(xc, yc)] = 1;
    for (int k = 0; k < 8; k++) PUT(xc + ring[k][0], yc + ring[k][1], 2);
    for (int d = 2; d < GW; d++) {
        for (int x = xc - d; x <= xc + d; x++) {
            int y = yc - d;
            if (IS(x, y + 1, d) || IS(x + 1, y + 1, d) || IS(x - 1, y + 1, d)) PUT(x, y, d + 1);
            y = yc + d;
            if (IS(x, y - 1, d) || IS(x + 1, y - 1, d) || IS(x - 1, y - 1, d)) PUT(x, y, d + 1);
        }
        for (int y = yc - d; y <= yc + d; y++) {
            int x = xc - d;
            if (IS(x + 1, y, d) || IS(x + 1, y + 1, d) || IS(x + 1, y - 1, d)) PUT(x, y, d + 1);
            x = xc + d;
            if (IS(x - 1, y, d) || IS(x - 1, y + 1, d) || IS(x - 1, y - 1, d)) PUT(x, y, d + 1);
        }
    }
    return 0;
}

/* path.c pathfinder with room for 50 nodes, as Warcry asks it: 1 if the call
 * finds its way from a to b. The list keeps path.c's order among equals. */
int heard(const unsigned char *flag, int a, int b) {
    int node[50], cost[50], total[50], list[50], n = 0, len = 0, at[NT], tx = b % GW, ty = b / GW;
    unsigned char done[50] = {0};
    if (a == b || (flag[b] & M_SOUND)) return 0;
    memset(at, -1, sizeof(at));
#define GUESS(t) (iabs((t) % GW - tx) > iabs((t) / GW - ty) ? 2 * iabs((t) % GW - tx) + iabs((t) / GW - ty) : 2 * iabs((t) / GW - ty) + iabs((t) % GW - tx))
    node[0] = a, cost[0] = 0, total[0] = GUESS(a), at[a] = 0, list[0] = 0, n = len = 1;
    while (len) {
        int k = list[0], t = node[k];
        if (t == b) return 1;
        memmove(list, list + 1, sizeof(int) * (size_t)(--len));
        done[k] = 1;
        static const int dx[8] = {1, -1, 0, 0, 1, 1, -1, -1}, dy[8] = {0, 0, 1, -1, 1, -1, 1, -1};
        for (int d = 0; d < 8; d++) {
            int x = t % GW, y = t / GW;
            if (!on_map(x + dx[d], y + dy[d]) || flag[tile(x + dx[d], y + dy[d])] & M_SOUND) continue;
            if (d > 3 && (flag[tile(x + dx[d], y)] & M_SOUND || flag[tile(x, y + dy[d])] & M_SOUND)) continue;
            int u = tile(x + dx[d], y + dy[d]), c = cost[k] + (d > 3 ? 3 : 2), g = c + GUESS(u), j = at[u];
            if (j >= 0) {
                if (total[j] <= g) continue;
                if (!done[j])
                    for (int q = 0; q < len; q++)
                        if (list[q] == j) {
                            memmove(list + q, list + q + 1, sizeof(int) * (size_t)(len - q - 1));
                            len--;
                            break;
                        }
            } else {
                if (n >= 50) return 0;
                j = n++;
                node[j] = u, at[u] = j;
            }
            cost[j] = c, total[j] = g, done[j] = 0;
            int q = 0;
            while (q < len && total[list[q]] < g) q++;
            memmove(list + q + 1, list + q, sizeof(int) * (size_t)(len - q));
            list[q] = j, len++;
        }
    }
    return 0;
}

static void ways(Room *r, int from) { // walking distance to every tile
    short *w = r->way[from];
    static int q[12 * NT];
    for (int t = 0; t < NT; t++) w[t] = FAR;
    w[from] = 0;
    int head = 0, tail = 0;
    // costs are 2 and 3, so repeated relaxing settles quickly
    q[tail++] = from;
    while (head < tail) {
        int t = q[head++], x = t % GW, y = t / GW;
        for (int d = 0; d < 9; d++) {
            int dx = d % 3 - 1, dy = d / 3 - 1, u = t + dx + dy * GW, c = w[t] + (dx && dy ? 3 : 2);
            if (d == 4 || !on_map(x + dx, y + dy) || r->flag[u] & M_MOVE) continue;
            if (dx && dy && (r->flag[t + dx] & M_MOVE || r->flag[t + dy * GW] & M_MOVE)) continue;
            if (c < w[u] && tail < 12 * NT) w[u] = (short)c, q[tail++] = u;
        }
    }
}

/* flags per tile, the pedestal's tile (-1: open ground without one), the
 * tiles behind the doors. The room stays loaded under its number. */
int load_room(int number, const unsigned char *flag, int spot, int ndoor, const int32_t *doors) {
    if (number < 0 || number >= 32) return -1;
    Room *r = rooms[number] ? rooms[number] : (rooms[number] = malloc(sizeof(Room)));
    memset(r, 0, sizeof(*r));
    memcpy(r->flag, flag, NT);
    r->open = spot < 0;
    r->spot = r->open ? tile(GW / 2, GW / 2) : spot;
    r->ndoor = imin(16, ndoor);
    for (int i = 0; i < r->ndoor; i++) r->doors[i] = doors[i];
    if (!r->open) r->flag[r->spot] |= M_MOVE; // the pedestal blocks steps and stops fireballs, not sight
    for (int t = 0; t < NT; t++) {
        if (r->flag[t] & M_MOVE) continue;
        int x = t % GW, y = t / GW, a, b, c, d;
        sight(r->flag, x, y, r->see[t]);
        ways(r, t);
        for (a = 0; a < 4 && !(r->flag[tile(x - a - 1, y)] & M_MOVE); a++) {}
        for (b = 0; b < 4 && !(r->flag[tile(x + b + 1, y)] & M_MOVE); b++) {}
        for (c = 0; c < 4 && !(r->flag[tile(x, y - c - 1)] & M_MOVE); c++) {}
        for (d = 0; d < 4 && !(r->flag[tile(x, y + d + 1)] & M_MOVE); d++) {}
        r->wall[t] = (unsigned char)(imin(a, b) + imin(c, d));
    }
    // way to the pedestal: to a tile beside it (use works in four directions)
    short *w = r->way[r->spot];
    if (!r->open)
        for (int t = 0; t < NT; t++) {
            static const int beside[4] = {1, -1, GW, -GW};
            w[t] = FAR;
            for (int k = 0; k < 4 && !(r->flag[t] & M_MOVE); k++)
                if (!(r->flag[r->spot + beside[k]] & M_MOVE)) w[t] = (short)imin(w[t], r->way[r->spot + beside[k]][t]);
        }
    for (int t = 0; t < NT && r->nstart < MAXSTART; t++)
        if (!(r->flag[t] & M_MOVE) && r->way[r->spot][t] >= 20 && r->way[r->spot][t] < FAR && r->wall[t] > 1) r->start[r->nstart++] = t;
    return r->nstart;
}

static int hears(const Room *r, int a, int b) {
    unsigned char *k = (unsigned char *)&r->cry[a][b];
    if (!*k) *k = (unsigned char)(1 + heard(r->flag, a, b));
    return *k - 1;
}

// ----- where everybody is -----
static int spot_of(const Char *c) { return tile(c->x, c->y); }
static int sees(const Group *g, int i, int j) { return g->room->see[spot_of(&g->f.c[i])][spot_of(&g->f.c[j])] > 0; }
static int lit(const Group *g, int from, int t, int reach) { // effect.c: los_can_see(from, t, reach + 2)
    return iabs(from % GW - t % GW) <= reach && iabs(from / GW - t / GW) <= reach && g->room->see[from][t];
}
static int ring(const Group *g, int t) { return imax(iabs(t % GW - g->room->spot % GW), iabs(t / GW - g->room->spot / GW)); }
static void mark(Group *g) {
    memset(g->at, 0, sizeof(g->at));
    for (int i = 0; i < g->f.n; i++) {
        const Char *c = &g->f.c[i];
        if (c->act == DEAD) continue;
        g->at[spot_of(c)] = i + 1;
        if (c->act == WALK) g->at[tile(c->tox, c->toy)] = i + 1;
    }
}
static void act(Group *g, int i, int what, int base, int cost, int spell) { begin(&g->f, &g->f.c[i], what, base, cost, spell); }

/* A step to the neighbour with the best score: what goal(t) says, lower is
 * better, plus the cost of the step. do.c do_walk */
typedef int (*Goal)(const Group *, int i, int t, int arg);
static int step(Group *g, int i, Goal goal, int arg, int stay) {
    Char *c = &g->f.c[i];
    int here = spot_of(c), best = stay ? goal(g, i, here, arg) * 8 : 1 << 29, bx = 0, by = 0;
    for (int d = 0; d < 9; d++) {
        int dx = d % 3 - 1, dy = d / 3 - 1, t = here + dx + dy * GW;
        if (d == 4 || g->room->flag[t] & M_MOVE || (g->at[t] && g->at[t] != i + 1)) continue;
        if (dx && dy && (g->room->flag[here + dx] & M_MOVE || g->at[here + dx] || g->room->flag[here + dy * GW] & M_MOVE || g->at[here + dy * GW])) continue;
        int s = (goal(g, i, t, arg) + (dx && dy ? 3 : 2)) * 8 + rnd(&g->f, 4);
        if (s < best) best = s, bx = dx, by = dy;
    }
    if ((!bx && !by) || !can_flee(&g->f, i)) return 0;
    act(g, i, WALK, bx && by ? 12 : 8, 250, 0);
    c->tox = c->x + bx, c->toy = c->y + by, c->dx = bx, c->dy = by;
    g->at[tile(c->tox, c->toy)] = i + 1;
    stats(&g->f, i)[S_STEP]++;
    return 1;
}
static int going(const Char *c) { return c->act == WALK ? tile(c->tox, c->toy) : spot_of(c); }
static int to_tile(const Group *g, int i, int t, int goal) { return g->room->way[goal][t]; }
static int to_char(const Group *g, int i, int t, int j) { // to one of the four tiles beside him
    static const int beside[4] = {1, -1, GW, -GW};
    int to = going(&g->f.c[j]), best = FAR;
    for (int k = 0; k < 4; k++)
        if (!(g->room->flag[to + beside[k]] & M_MOVE)) best = imin(best, g->room->way[to + beside[k]][t]);
    return best;
}
static int from_char(const Group *g, int i, int t, int j) { // away from him, off the walls
    const Char *c = &g->f.c[i];
    int hold = c->p[P_HOLD] && ring(g, t) > 2 && g->room->open ? 24 : 0;
    return 100 - 4 * g->room->way[spot_of(&g->f.c[j])][t] - 3 * g->room->wall[t] + hold;
}
static int from_all(const Group *g, int i, int t, int arg) { // away from every enemy who is near, and out of their sight
    int s = -3 * g->room->wall[t];
    for (int j = 0; j < g->f.n; j++) {
        if (!enemy(&g->f, i, j)) continue;
        int e = spot_of(&g->f.c[j]), w = g->room->way[e][t];
        if (w < 2 * arg) s += 4 * (2 * arg - w);
        if (g->room->see[e][t]) s += 6;
    }
    return s;
}

// ----- shots -----
static int closed(const Group *g, int t) { return g->room->flag[t] & M_MOVE && !(g->room->flag[t] & M_FIRETHRU); }
// effect.c shot_ends, without the characters
static int between(const Group *g, int a, int b) { return a % GW != b % GW && a / GW != b / GW && closed(g, a / GW * GW + b % GW) && closed(g, b / GW * GW + a % GW); }
static int shut(const Group *g, int a, int b) { return closed(g, b) || between(g, a, b); }

/* Where a shot from tile a at tile b ends: the tile, or -1 when it flies out
 * its range. last: the tile before. effect.c ef_fireball; 24 tiles */
static int trace(const Group *g, int i, int b, int range, int *last, int *passed) {
    int a = spot_of(&g->f.c[i]), dx = b % GW - a % GW, dy = b / GW - a / GW, m = imax(iabs(dx), iabs(dy));
    if (!m) return -1;
    dx = dx * 512 / m, dy = dy * 512 / m;
    int x = (a % GW) * 1024 + 512, y = (a / GW) * 1024 + 512;
    if (passed) *passed = 0;
    for (int n = 0; n < range * 2; n++) {
        *last = tile(shot_tile(a % GW, x), shot_tile(a / GW, y));
        x += dx, y += dy;
        int t = tile(shot_tile(a % GW, x), shot_tile(a / GW, y));
        if (shut(g, *last, t)) return between(g, *last, t) ? *last : t; // between two walls: on this side
        if (g->at[t] && g->at[t] != i + 1) return t;
        if (t == b && passed) *passed = 1;
    }
    return -1;
}

// drvlib.c fireball_driver: the game aims ahead of somebody who walks
static int lead(const Group *g, int i, int j) {
    const Char *c = &g->f.c[i], *e = &g->f.c[j];
    if (e->act != WALK) return spot_of(e);
    int dx = iabs(c->x - e->x), dy = iabs(c->y - e->y), dist = 2 * imax(dx, dy) + imin(dx, dy), walk = ticks_of(speed_of(e), 1, e->dx && e->dy ? 12 : 8);
    int eta = dist / 2 + ticks_of(speed_of(c), 1, 8) - (e->end - g->f.tick);
    for (int n = 0; n < 6; n++) {
        if (eta <= 0) {
            int x = e->x + e->dx * n, y = e->y + e->dy * n;
            return x < 1 || y < 1 || x > GW - 2 || y > GW - 2 ? spot_of(e) : tile(x, y);
        }
        eta -= walk;
    }
    return spot_of(e);
}

static void harm(Group *g, int j, int dam, int from, int div, int per, int shieldper) {
    double *s = stats(&g->f, from), hp = s[S_HP], sh = s[S_SHIELD];
    hurt(&g->f, j, dam, from, div, per, shieldper);
    g->own[from * ND + D_HP] += s[S_HP] - hp, g->own[from * ND + D_SHIELD] += s[S_SHIELD] - sh;
}

// classfight.c frost_hit: one stack whoever throws
static void chill(Group *g, const Shot *s, int j, int percent) {
    Char *c = &g->f.c[j];
    int imm = immunity(c), slow = frost_slow(s->str, imm, imin(FROST_STACKS, c->fstack + 1));
    int dam = frost_damage(s->str, imm, imin(imin(c->fslow, c->wslow), c->frslow)) * percent / 100;
    if (slow < 0) c->fstack = imin(FROST_STACKS, c->fstack + 1), c->frslow = imin(slow, c->frslow), c->frend = g->f.tick + FROST_TIME;
    harm(g, j, dam, s->owner, 10, 60, 85);
}

// classfight.c aura_passes, aura_chills: whom the bolt has left, at its end everybody
static void aura(Group *g, Shot *s, int t, int end) {
    if (!g->f.r[R_FROSTAURA]) return;
    for (int j = 0; j < g->f.n; j++) {
        Char *c = &g->f.c[j];
        uint64_t bit = (uint64_t)1 << j;
        int near = iabs(c->x - t % GW) <= FROST_AURA_RANGE && iabs(c->y - t / GW) <= FROST_AURA_RANGE;
        if (!end && near && enemy(&g->f, s->owner, j) && lit(g, t, spot_of(c), FROST_AURA_RANGE)) s->met |= bit;
        if (!(s->met & ~s->done & bit) || (near && !end)) continue;
        s->done |= bit;
        if (enemy(&g->f, s->owner, j)) chill(g, s, j, g->f.r[R_FROSTAURA]);
    }
}

static void explode(Group *g, Shot *s, int t, int last) {
    const Char *o = &g->f.c[s->owner];
    if (!s->frost && iabs(o->x - t % GW) < 2 && iabs(o->y - t / GW) < 2) return; // effect.c: a fireball vanishes next to the caster
    for (int j = 0; j < g->f.n; j++) {
        Char *c = &g->f.c[j];
        if (!enemy(&g->f, s->owner, j) || iabs(c->x - t % GW) > 1 || iabs(c->y - t / GW) > 1) continue;
        if (s->frost && going(c) != t && spot_of(c) != t) continue;
        if (spot_of(c) != t && !g->room->see[last][spot_of(c)]) continue;
        int dam = spell_raw(s->str, immunity(c), g->f.r[R_FIREDMG]);
        if (s->frost) { // one target
            if (!(s->done >> j & 1)) s->done |= (uint64_t)1 << j, chill(g, s, j, 100);
            return;
        }
        harm(g, j, dam, s->owner, 10, 60, 85);
    }
}

static void lightning(Group *g, int owner, int from, int str, int *near) {
    int cnt = 0, m = imax(1, *near), multi = m == 1 ? 100 : m == 2 ? 90 : m == 3 ? 80 : m == 4 ? 70 : 280 / m;
    if (g->f.c[owner].act == WALK) multi = multi * 75 / 100;
    for (int j = 0; j < g->f.n; j++) {
        Char *c = &g->f.c[j];
        if (!enemy(&g->f, owner, j) || !lit(g, from, spot_of(c), g->f.strike)) continue;
        if (!(g->f.tick & 3)) harm(g, j, spell_raw(str, immunity(c), g->f.r[R_FLASHDMG]) * multi / (25 * TICKS), owner, 8, 60, 85);
        cnt++;
    }
    *near = cnt;
}

static void fly(Group *g) {
    if (!g->f.flying) return;
    g->f.flying = 0;
    mark(g);
    for (int k = 0; k < MAXP; k++) {
        Shot *s = &g->f.s[k];
        if (!s->on) continue;
        if (g->f.tick >= s->stop || g->f.c[s->owner].act == DEAD) {
            if (s->frost && g->f.c[s->owner].act != DEAD) aura(g, s, 0, 1);
            s->on = 0;
            continue;
        }
        for (int n = 0; s->on && n < (s->ball == 1 ? 1 : 2); n++) {
            int last = tile(shot_tile(s->fx, s->x), shot_tile(s->fy, s->y));
            s->x += s->dx, s->y += s->dy;
            int t = tile(shot_tile(s->fx, s->x), shot_tile(s->fy, s->y)), stop = shut(g, last, t);
            if (!(g->at[t] && g->at[t] != s->owner + 1) && !stop) {
                if (s->frost && t != last) aura(g, s, t, 0);
                continue;
            }
            s->on = 0;
            if (between(g, last, t)) t = last; // between two walls: on this side
            if (s->ball != 1) explode(g, s, t, last);
            if (s->frost) aura(g, s, t, 1);
        }
        g->f.flying |= s->on;
        if (s->on && s->ball == 1) lightning(g, s->owner, tile(shot_tile(s->fx, s->x), shot_tile(s->fy, s->y)), s->str, &s->near);
    }
}

/* As fight.c ball_ticks and ball_past, with walls and sight. others: whoever
 * stands in the way now stops it too */
static int ball_time(const Group *g, int i, int from, int dx, int dy, int to, int others) {
    int m = imax(iabs(dx), iabs(dy)), x = (from % GW) * 1024 + 512, y = (from / GW) * 1024 + 512, n = 0, was = from;
    dx = dx * 128 / m, dy = dy * 128 / m;
    for (int k = 0; k < 5 * TICKS - 1; k++) {
        x += dx, y += dy;
        int t = tile(shot_tile(from % GW, x), shot_tile(from / GW, y));
        if (t == to || (others && g->at[t] && g->at[t] != i + 1) || shut(g, was, t)) break;
        was = t;
        n += lit(g, t, to, g->f.strike);
    }
    return n;
}

typedef struct { signed char known, x, y; unsigned char n; } Aim;
static int throw_past(const Group *g, int i, int from, int to, int *aim) {
    static Aim *kept;
    static unsigned long long which;
    unsigned long long key = 1469598103934665603ull + g->f.strike;
    int dx = to % GW - from % GW, dy = to / GW - from / GW;
    if (imax(iabs(dx), iabs(dy)) > 9 || from == to) return 0;
    for (int t = 0; t < NT; t++) key = (key ^ g->room->flag[t]) * 1099511628211ull;
    if (!kept) kept = calloc(NT * 19 * 19, sizeof(Aim));
    if (!kept) return 0;
    if (key != which) memset(kept, 0, NT * 19 * 19 * sizeof(Aim)), which = key;
    Aim *a = &kept[(from * 19 + dx + 9) * 19 + dy + 9];
    for (int others = 0; others < 2; others++) {
        Aim best = {1, 0, 0, 0};
        if (!others && a->known) best = *a;
        else
            for (int k = 0; k < 8 * AIM; k++) {
                int s = k % (2 * AIM) - AIM, x = k < 2 * AIM ? s : k < 4 * AIM ? AIM : k < 6 * AIM ? -s : -AIM, y = k < 2 * AIM ? -AIM : k < 4 * AIM ? s : k < 6 * AIM ? AIM : -s;
                int n = ball_time(g, i, from, x, y, to, others);
                if (n > best.n) best = (Aim){1, x, y, n};
            }
        if (!others) *a = best;
        if (!best.n) return 0;
        int n = ball_time(g, i, from, best.x, best.y, to, 1);
        *aim = (best.x + 128) * 256 + best.y + 128;
        if (others || n * 10 >= best.n * 7) return n;
    }
    return 0;
}

// ----- how a member plays -----
/* classfight.c charge_tile: a free tile beside him with a free, straight run
 * to it, or -1 */
static int charge_to(const Group *g, int i, int j) {
    static const int ox[4] = {1, -1, 0, 0}, oy[4] = {0, 0, 1, -1};
    const Char *c = &g->f.c[i], *e = &g->f.c[j];
    int best = 0, to = -1;
#define OPEN(t) (!(g->room->flag[t] & M_MOVE) && (!g->at[t] || g->at[t] == i + 1))
    for (int k = 0; k < 4; k++) {
        int x = e->x + ox[k], y = e->y + oy[k], d = iabs(x - c->x) + iabs(y - c->y) + 1, steps = imax(iabs(x - c->x), iabs(y - c->y)) * 2, ok = 1;
        if ((to >= 0 && d >= best) || !OPEN(tile(x, y))) continue;
        for (int n = 1; n < steps && ok; n++) ok = OPEN(tile((c->x * 1024 + 512 + (x - c->x) * 1024 * n / steps) / 1024, (c->y * 1024 + 512 + (y - c->y) * 1024 * n / steps) / 1024));
        if (ok) best = d, to = tile(x, y);
    }
    return to;
}

static int life(const Char *c) { return c->hp / imax(1, (*c->f)[0][HP] * 10); } // percent

static int count_near(const Group *g, int i, int reach, int kind) { // enemies a spell around him would do something to
    const Char *c = &g->f.c[i];
    int n = 0, now = g->f.tick;
    for (int j = 0; j < g->f.n; j++) {
        const Char *e = &g->f.c[j];
        if (!enemy(&g->f, i, j) || cheb(c, e) > reach) continue;
        if (kind == WARCRY ? !hears(g->room, spot_of(c), spot_of(e)) : !sees(g, i, j)) continue;
        if (kind != WHIRL && resists(&g->f, e, 12)) continue;
        if (kind == FREEZE && (e->fend >= now + 12 || row(c)[FREEZE] - immunity(e) < -50)) continue;
        if (kind == WARCRY && (e->wslow || row(c)[WARCRY] - immunity(e) < -50)) continue;
        n++;
    }
    return n;
}

static int pick(const Group *g, int i) { // whom he goes for; seen ones first
    const Char *c = &g->f.c[i];
    int best = -1, top = 1 << 30, mode = c->p[G_TARGET];
    for (int j = 0; j < g->f.n; j++) {
        if (!enemy(&g->f, i, j)) continue;
        const Char *e = &g->f.c[j];
        int near = g->room->way[spot_of(c)][spot_of(e)], s = near * 4;
        if (g->f.n > 2 && !sees(g, i, j)) s += 60;
        if (mode == 1 && near <= 24 && sees(g, i, j)) s = s / 4 + (e->hp + e->shield) / 400 - 400 - (c->target == j ? 20 : 0); // the weakest around
        if (mode == 2) s = ring(g, spot_of(e)) * 40 + near;
        if (mode == 3 && e->p[G_ROLE] == BACK) s -= 160;
        if (s < top) top = s, best = j;
    }
    return best;
}

static int may_enter(const Group *g, int i, int t) { return ring(g, t) > 2 || g->carrier[g->f.c[i].team] == i || g->room->open; }

static int fire_spot(const Group *g, int i, int t, int arg) { // a tile with the pedestal in the line of fire, far from enemies
    return g->room->way[g->m[i].hide][t];
}
static int find_spot(Group *g, int i, int kind) { // kind 0: in view of the pedestal, 1: out of every enemy's sight, 2: near the pedestal but not on it
    const Char *c = &g->f.c[i];
    int here = spot_of(c), best = here, top = 1 << 30;
    for (int t = 0; t < NT; t++) {
        int w = g->room->way[here][t], r = ring(g, t), s;
        if (g->room->flag[t] & M_MOVE || w >= FAR || (g->at[t] && t != here) || !may_enter(g, i, t)) continue;
        if (kind == 0) s = !g->room->see[t][g->room->spot] || r < 6 || r > 20 ? 400 + w : w + iabs(r - 12) * 2;
        else if (kind == 1) s = w > 40 ? 900 : w;
        else s = w + iabs(r - 4) * 6;
        for (int j = 0; j < g->f.n; j++) {
            if (!enemy(&g->f, i, j)) continue;
            int e = spot_of(&g->f.c[j]), d = g->room->way[e][t];
            if (kind == 1) s += (g->room->see[e][t] ? 60 : 0) + imax(0, 24 - d) * 2;
            if (kind == 0) s += imax(0, 14 - d) * 6;
        }
        s = s * 4 + rnd(&g->f, 4);
        if (s < top) top = s, best = t;
    }
    return best;
}

static int free_side(const Group *g, int i) { // a tile beside the pedestal to stand on
    static const int beside[4] = {1, -1, GW, -GW};
    int best = -1, top = FAR, here = spot_of(&g->f.c[i]);
    for (int k = 0; k < 4; k++) {
        int t = g->room->spot + beside[k];
        if (g->room->flag[t] & M_MOVE || (g->at[t] && g->at[t] != i + 1) || g->room->way[here][t] >= top) continue;
        top = g->room->way[here][t], best = t;
    }
    return best;
}

static int at_pedestal(const Group *g, int j) { return !g->room->open && ring(g, spot_of(&g->f.c[j])) <= 2; }
static int near_shot(const Group *g, int i) { // would the shot just chosen land by the pedestal?
    const Char *c = &g->f.c[i];
    return ring(g, tile(c->ax, c->ay)) <= 3;
}
static int shoot_fire(Group *g, int i, int bolt) { // the best shot there is: aims at his man, anybody else in view, or the pedestal when they stand around it
    Char *c = &g->f.c[i];
    int best = -1, top = 0, range = bolt ? FROST_RANGE : 24;
    for (int j = -1; j < g->f.n; j++) {
        int aim, last, passed, end, s = 0;
        if (j < 0) {
            if (g->room->open || bolt) continue;
            aim = g->room->spot;
        } else {
            if (!enemy(&g->f, i, j) || !sees(g, i, j) || (!bolt && cheb(c, &g->f.c[j]) < 2)) continue;
            aim = lead(g, i, j);
            if (aim == spot_of(c)) aim = spot_of(&g->f.c[j]);
            if (bolt && cheb(c, &g->f.c[j]) > range) continue;
        }
        end = trace(g, i, aim, range, &last, &passed);
        if (end < 0 && !passed) continue;
        if (!bolt && end >= 0 && iabs(end % GW - c->x) < 2 && iabs(end / GW - c->y) < 2) continue;
        int hit = end >= 0 && !passed ? end : aim; // a walker isn't there yet
        for (int k = 0; k < g->f.n; k++) {
            if (!enemy(&g->f, i, k)) continue;
            int at = k == j ? aim : spot_of(&g->f.c[k]);
            if (iabs(at % GW - hit % GW) > (bolt ? 0 : 1) || iabs(at / GW - hit / GW) > (bolt ? 0 : 1)) continue;
            s += 10 + (k == c->target ? 6 : 0) + (life(&g->f.c[k]) < 30 ? 3 : 0) + (c->p[G_TARGET] == 2 && at_pedestal(g, k) ? 20 : 0);
        }
        if (s > top) top = s, best = aim;
    }
    if (best < 0) return 0;
    c->ax = best % GW, c->ay = best / GW;
    return 1;
}

static void idle(Group *g, int i) {
    Char *c = &g->f.c[i];
    int wait = 8; // nobody in sight: no hurry
    for (int j = 0; j < g->f.n && wait > 4; j++)
        if (enemy(&g->f, i, j) && (sees(g, i, j) || g->room->way[spot_of(c)][spot_of(&g->f.c[j])] < 12)) wait = 4;
    c->idled += wait / 8; // counts 4 ticks each
    c->act = IDLE, c->start = g->f.tick, c->end = g->f.tick + wait;
}

// the jewel: who holds the place alone, who may take it. 1: he is busy with it
static int carry(Group *g, int i, int enemies_near) {
    Char *c = &g->f.c[i];
    const int32_t *r = g->f.r;
    int now = g->f.tick, mine = g->owner == i + 1, theirs = g->owner && g->f.c[g->owner - 1].team != c->team && g->f.c[g->owner - 1].act != DEAD;
    int free = g->unlocked, held = now - g->since, beside = iabs(c->x - g->room->spot % GW) + iabs(c->y - g->room->spot / GW) == 1;
    if (free) {
        for (int k = 0; k < 8 && free; k++) {
            static const int d8[8] = {1, -1, GW, -GW, GW + 1, GW - 1, 1 - GW, -1 - GW};
            int o = g->at[g->room->spot + d8[k]];
            if (o && o != i + 1) free = 0;
        }
    }
    if (beside && (free || (mine && held >= r[Q_TAKE] && held <= 2 * r[Q_TAKE]))) {
        act(g, i, USE, 8, 250, 0);
        return 1;
    }
    int go = c->p[G_EARLY] || !enemies_near || (theirs && held > r[Q_TAKE] / 2) || (mine && held > r[Q_TAKE] * 3 / 4) || g->unlocked;
    if (!go || beside) return 0;
    int t = free_side(g, i);
    if (t < 0) return 0;
    return step(g, i, to_tile, t, 0);
}

/* As fight.c act_now, for a fighter in a group: one of his spells, if it can
 * be cast and is ordered */
static int spell_now(Group *g, int i, int what, int t, int d, int sight_t, int near, int touched, int spare) {
    Char *c = &g->f.c[i];
    const int32_t *p = c->p, *r = g->f.r, *f = row(c);
    int now = g->f.tick;
    switch (what) {
    case A_FREEZE:
        if (f[FREEZE] && p[P_FREEZE] && spare >= r[R_FREEZECOST]) {
            int n = count_near(g, i, 3, FREEZE), alive = 0;
            for (int j = 0; j < g->f.n; j++) alive += enemy(&g->f, i, j);
            if (n && n >= imin(alive, p[P_FREEZE])) {
                act(g, i, FREEZEC, 12, 250, 1);
                c->mana -= r[R_FREEZECOST];
                stats(&g->f, i)[S_FREEZE]++;
                return 1;
            }
        }
        return 0;
    case A_WARCRY:
        if (f[WARCRY] && p[P_WARCRY] && c->endu >= r[R_WARCRYCOST]) {
            int n = count_near(g, i, 8, WARCRY), alive = 0;
            for (int j = 0; j < g->f.n; j++) alive += enemy(&g->f, i, j);
            if (n && n >= imin(alive, p[P_WARCRY])) {
                act(g, i, WARCRYC, 12, 250, 1);
                c->endu -= r[R_WARCRYCOST];
                stats(&g->f, i)[S_WARCRY]++;
                return 1;
            }
        }
        if (f[CHARGE] && p[P_CHARGE] && sight_t && d <= CHARGE_RANGE && (d > 1 || p[P_CHARGE] > 1) && c->charge_at <= now && c->endu >= CHARGE_COST * 1000 && charge_to(g, i, t) >= 0) {
            act(g, i, CHARGEC, 12, 500, 0);
            c->endu -= CHARGE_COST * 1000, c->charge_at = now + CHARGE_WAIT;
            stats(&g->f, i)[S_CHARGE]++;
            return 1;
        }
        if (f[WHIRL] && p[P_WHIRL] && c->endu >= WHIRL_COST * 1000 && count_near(g, i, WHIRL_RANGE, WHIRL) >= p[P_WHIRL]) {
            act(g, i, WHIRLC, 12, 500, 0);
            c->endu -= WHIRL_COST * 1000, c->spins = whirl_spins(power_of(c, WHIRL));
            return 1;
        }
        return 0;
    case A_FLASH:
        if (f[FLASH] && p[P_FLASH] && c->flash_end <= now && near <= g->f.strike && spare >= r[R_FLASHCOST]) {
            act(g, i, FLASHC, 12, 250, 1);
            c->mana -= r[R_FLASHCOST];
            stats(&g->f, i)[S_FLASH]++;
            return 1;
        }
        return 0;
    case A_FIRE:
        if (f[FIRE] && c->fire_block <= now && spare >= r[R_FIRECOST] + p[P_POOL] * 1000) {
            int first = 0; // somebody at the pedestal is worth more than who sticks to him
            for (int j = 0; j < g->f.n && !first; j++) first = p[P_FIRE] && p[G_TARGET] == 2 && enemy(&g->f, i, j) && at_pedestal(g, j);
            if (first) first = shoot_fire(g, i, 0) && near_shot(g, i);
            if (!first && p[P_RING] && near == 1 && (c->flash_end <= now || p[P_RING] > 1)) {
                act(g, i, RING, 12, 250, 1);
                c->mana -= r[R_FIRECOST];
                stats(&g->f, i)[S_RING]++;
                return 1;
            }
            if (p[P_FIRE] && shoot_fire(g, i, 0)) {
                act(g, i, FIRE1, 6, 250, 1);
                c->mana -= r[R_FIRECOST];
                stats(&g->f, i)[S_FIRE]++;
                return 1;
            }
        }
        return 0;
    case A_BALL: {
        if (r[R_CLASS] && f[FREEZE] && p[P_FROST] && c->fire_block <= now && spare >= (FROST_COST + p[P_POOL]) * 1000 && shoot_fire(g, i, 1)) {
            act(g, i, FROST1, 6, 250, 1);
            c->mana -= FROST_COST * 1000;
            stats(&g->f, i)[S_FROST]++;
            return 1;
        }
        if (f[FLASH] && p[P_BALL] && (!touched || r[R_BALLBESIDE]) && c->ball_block <= now && spare >= r[R_FLASHCOST] + p[P_POOL] * 1000) {
            int last, passed, best = -1;
            if (sight_t && d <= 8) best = t;
            for (int j = 0; best < 0 && j < g->f.n; j++)
                if (enemy(&g->f, i, j) && cheb(c, &g->f.c[j]) <= 8 && sees(g, i, j)) best = j;
            int far;
            if (best >= 0 && p[P_BALL] > 1 && throw_past(g, i, spot_of(c), going(&g->f.c[best]), &far) >= 12) {
                act(g, i, BALL1, 6, 250, 1);
                c->mana -= r[R_FLASHCOST];
                c->ax = c->x + far / 256 - 128, c->ay = c->y + far % 256 - 128;
                stats(&g->f, i)[S_BALL]++;
                return 1;
            }
            if (best >= 0) {
                int aim = spot_of(&g->f.c[best]), end = trace(g, i, aim, 15, &last, &passed);
                if (passed || (end >= 0 && iabs(end % GW - aim % GW) <= 2 && iabs(end / GW - aim / GW) <= 2)) {
                    act(g, i, BALL1, 6, 250, 1);
                    c->mana -= r[R_FLASHCOST];
                    c->ax = aim % GW, c->ay = aim / GW;
                    stats(&g->f, i)[S_BALL]++;
                    return 1;
                }
            }
        }
        return 0;
    }
    }
    return 0;
}

static void choose(Group *g, int i) {
    Char *c = &g->f.c[i];
    More *m = &g->m[i];
    const int32_t *p = c->p, *r = g->f.r, *f = row(c);
    int now = g->f.tick, t = pick(g, i), role = p[G_ROLE], version = p[G_VERSION] & 1, tank = p[G_VERSION] & 2, open = g->room->open; // tank: a sniper who stays when they come
    if (t < 0) {
        idle(g, i);
        return;
    }
    Char *e = &g->f.c[t];
    int d = cheb(c, e), sight_t = sees(g, i, t), full = shield_max(c), spare = c->mana - full / 100 * p[P_RESERVE], near = 99, mine = g->carrier[c->team] == i && !open;
    int beside = iabs(c->x - e->x) + iabs(c->y - e->y) == 1 && sight_t, touched = 0, at_spot = 0;
    c->target = t;
    if (p[P_DIST] < 0) {
        idle(g, i);
        return;
    }
    for (int j = 0; j < g->f.n; j++) {
        if (!enemy(&g->f, i, j)) continue;
        int q = cheb(c, &g->f.c[j]);
        if (sees(g, i, j)) near = imin(near, q);
        if (iabs(c->x - g->f.c[j].x) + iabs(c->y - g->f.c[j].y) == 1) touched = 1;
        if (ring(g, spot_of(&g->f.c[j])) <= 7) at_spot = 1;
    }

    // a potion costs no time. base.c potion_driver
    if (c->potions > 0) {
        int own = r[R_HEALSLOT] || r[R_CLASS], busy = own ? c->hleft2 : c->hleft, max = (*c->f)[0][HP] * 1000;
        if (!busy && (c->hp + r[R_POTHP] * (p[P_DRINKHP] ? p[P_DRINKHP] * 10 : 600) < max || c->mana + r[R_POTMANA] * (p[P_DRINKMANA] ? p[P_DRINKMANA] * 10 : 800) < f[MANA] * 1000)) {
            c->potions--;
            stats(&g->f, i)[S_POTION]++;
            if (own) c->hstr2 = r[R_POTHP] * 1000, c->mstr2 = r[R_POTMANA] * 1000, c->estr2 = r[R_POTEND] * 1000, c->hleft2 = 31, c->hnext2 = now + 6;
            else c->hstr = r[R_POTHP] * 1000, c->mstr = r[R_POTMANA] * 1000, c->estr = r[R_POTEND] * 1000, c->hleft = 31, c->hnext = now + 6;
        }
    }
    if (full && p[P_SHIELD] && c->mana >= imax(1000, full / 100 * p[P_SHMANA]) && c->shield < full / 100 * p[P_SHIELD] && full - c->shield >= 1000) {
        act(g, i, SHIELDC, 12, 250, 1);
        c->aim = imin(imin(full * 2, c->mana), full - c->shield);
        c->mana -= c->aim;
        stats(&g->f, i)[S_SHIELDS]++;
        return;
    }
    if (f[HEAL] && p[P_HEAL] && c->mana >= 1000) { // do.c do_heal: anybody of his he sees
        int who = -1, low = p[P_HEAL];
        for (int j = 0; j < g->f.n; j++) {
            Char *o = &g->f.c[j];
            if (o->team != c->team || o->act == DEAD || o->hleft || !sees(g, i, j)) continue;
            if (life(o) < low) low = life(o), who = j;
        }
        if (who >= 0) {
            act(g, i, HEALC, 12, 250, 1);
            c->ax = who;
            if (r[R_CLASS]) c->aim = classheal_points(f[HEAL], c->mana, who == i), c->mana -= classheal_mana(c->aim, who == i);
            else {
                c->aim = imin(f[HEAL] * 1000, c->mana);
                c->mana -= c->aim;
                c->aim = c->aim / 100 * r[R_HEALPART];
            }
            stats(&g->f, i)[S_HEAL]++;
            return;
        }
    }
    if (f[BANNER] && p[P_BANNER] && now >= c->plant_at && c->endu >= BANNER_COST * 1000 && near <= 10) {
        int friends = 0;
        for (int j = 0; j < g->f.n; j++) friends += g->f.c[j].team == c->team && g->f.c[j].act != DEAD && cheb(c, &g->f.c[j]) <= BANNER_RANGE;
        if (friends >= 2 || near <= 4) {
            act(g, i, BANNERC, 12, 500, 0);
            stats(&g->f, i)[S_BANNER]++;
            return;
        }
    }

    // spent: out of sight, sit down, come back
    if (!open && (p[G_REST] || p[G_RETREAT])) {
        int mage = f[MANA] > 10, low = (p[G_REST] && mage && c->mana < f[MANA] * 10 * p[G_REST]) || life(c) < p[G_RETREAT];
        if (!m->resting && low && !touched) m->resting = 1, m->hidden = m->hide = 0;
        if (m->resting && ((c->mana >= f[MANA] * 800 || !mage) && life(c) >= imin(90, p[G_RETREAT] + 30))) m->resting = m->hide = 0;
        if (m->resting && now > m->hidden + 40 * TICKS && m->hidden) m->resting = m->hide = 0; // no use waiting for ever
        if (m->resting && near > 3) {
            int safe = 1;
            for (int j = 0; j < g->f.n; j++) safe &= !enemy(&g->f, i, j) || !sees(g, i, j);
            if (safe) {
                if (!m->hidden) m->hidden = now;
                idle(g, i);
                return;
            }
            if (!m->hide || now > m->aimless || spot_of(c) == m->hide) m->hide = find_spot(g, i, 1), m->aimless = now + 2 * TICKS;
            if (m->hide != spot_of(c) && step(g, i, to_tile, m->hide, 0)) return;
        }
    }

    // spells, in his order (fight.c P_ORDER); shield and heal came first, a blow at its place and the feet after all
    int order = e->fend > now && e->fslow && p[P_COLDORDER] ? p[P_COLDORDER] : p[P_ORDER] ? p[P_ORDER] : 123456789, close = beside || (e->act == WALK && iabs(e->tox - c->x) + iabs(e->toy - c->y) == 1);
    for (int k = 100000000; k; k /= 10) {
        int what = order / k % 10;
        if (what == A_SWING && k > 1 && p[P_SWING] && close) goto swing;
        if (spell_now(g, i, what, t, d, sight_t, near, touched, spare)) return;
    }

    // the feet
    if (mine && carry(g, i, at_spot)) return;
    int stands = mine && ring(g, spot_of(c)) <= 2 && (g->owner == i + 1 || p[G_EARLY]); // he keeps the place
    if (p[P_SWING] && close && (p[P_DIST] <= 1 || stands)) goto swing;
    if (stands) {
        idle(g, i);
        return;
    }
    switch (role) {
    case SNIPER:
        if (!tank && near < 5 && step(g, i, from_all, 6, 0)) return;
        if (!version) { // at a place with the pedestal in view, as the user remembers it
            if (!m->hide || now > m->aimless) m->hide = find_spot(g, i, 0), m->aimless = now + 6 * TICKS;
            if (spot_of(c) != m->hide && step(g, i, fire_spot, 0, 1)) return;
        } else if ((!sight_t || d > 12) && step(g, i, to_char, t, 0)) return;
        break;
    case DIVER:
        if (version && near < 7 && c->mana >= r[R_FREEZECOST]) { // in, freeze, out again until it wears off
            int cold = 0;
            for (int j = 0; j < g->f.n; j++) cold |= enemy(&g->f, i, j) && cheb(c, &g->f.c[j]) <= 4 && g->f.c[j].fend > now + 2 * TICKS;
            if (cold && step(g, i, from_all, 6, 0)) return;
        }
        if (d > 2 && step(g, i, to_char, t, 0)) return;
        break;
    case BACK: {
        int who = -1, low = 1000;
        if (near < (version ? 8 : 5) && step(g, i, from_all, version ? 9 : 6, 0)) return;
        for (int j = 0; j < g->f.n; j++) {
            Char *o = &g->f.c[j];
            if (j == i || o->team != c->team || o->act == DEAD || o->p[G_ROLE] == BACK) continue;
            int s = life(o) + g->room->way[spot_of(c)][spot_of(o)];
            if (s < low) low = s, who = j;
        }
        if (who >= 0 && (!sees(g, i, who) || cheb(c, &g->f.c[who]) > (version ? 9 : 5)) && step(g, i, to_char, who, 0)) return;
        if (who < 0 && d > 8 && step(g, i, to_char, t, 0)) return;
        break;
    }
    case GUARD:
        if (ring(g, spot_of(e)) > 7 + 4 * version && d > 2) {
            if (!m->hide || now > m->aimless) m->hide = find_spot(g, i, 2), m->aimless = now + 4 * TICKS;
            if (spot_of(c) != m->hide && ring(g, spot_of(c)) != 4 && step(g, i, to_tile, m->hide, 1)) return;
            break;
        } // fall through
    default:
        if (p[P_DIST] > 1) {
            if (d < p[P_DIST] && sight_t && step(g, i, from_char, t, 0)) return;
            if ((d > p[P_DIST] || !sight_t) && step(g, i, to_char, t, 0)) return;
        } else if (!close && step(g, i, to_char, t, 0)) return;
    }
swing:
    if (p[P_SWING] && close) {
        act(g, i, ATTACK, 12, 500, 0);
        c->dx = beside ? e->x - c->x : e->tox - c->x, c->dy = beside ? e->y - c->y : e->toy - c->y;
        e->engaged |= 1 << i;
        return;
    }
    if (p[P_SWING] && touched) { // his man is out of reach, somebody else isn't
        for (int j = 0; j < g->f.n; j++) {
            Char *o = &g->f.c[j];
            if (!enemy(&g->f, i, j) || iabs(c->x - o->x) + iabs(c->y - o->y) != 1) continue;
            c->target = j;
            act(g, i, ATTACK, 12, 500, 0);
            c->dx = o->x - c->x, c->dy = o->y - c->y;
            o->engaged |= 1 << i;
            return;
        }
    }
    if (open && p[P_HOLD] && ring(g, spot_of(c)) > 2 && step(g, i, to_tile, g->room->spot, 0)) return;
    if (!may_enter(g, i, spot_of(c)) && !at_spot) { // leave the place to the carrier
        if (step(g, i, to_tile, find_spot(g, i, 2), 0)) return;
    }
    idle(g, i);
}

static void done(Group *g, int i) { // what differs from fight.c finish: sight, several targets, friends
    Char *c = &g->f.c[i];
    const int32_t *f = row(c), *r = g->f.r;
    int now = g->f.tick;
    double *own = g->own + i * ND, *s = stats(&g->f, i), hp = s[S_HP], sh = s[S_SHIELD];
    switch (c->act) {
    case ATTACK:
    case FIRE1:
    case BALL1:
    case IDLE:
    case WALK:
    case FLASHC:
    case FROST1:
    case BANNERC:
        finish(&g->f, i);
        own[D_HP] += s[S_HP] - hp, own[D_SHIELD] += s[S_SHIELD] - sh;
        return;
    default:
        recover(&g->f, c);
    }
    switch (c->act) {
    case SHIELDC:
        c->shield = imin(shield_max(c), c->shield + c->aim);
        break;
    case RING:
        c->fire_block = now + TICKS;
        for (int j = 0; j < g->f.n; j++)
            if (enemy(&g->f, i, j) && cheb(c, &g->f.c[j]) <= 1) harm(g, j, spell_raw(f[FIRE], immunity(&g->f.c[j]), r[R_FIREDMG]), i, 10, 50, 80);
        c->flash_end = 0;
        break;
    case FREEZEC:
        for (int j = 0; j < g->f.n; j++) {
            Char *e = &g->f.c[j];
            int d = skill_difference(f[FREEZE], immunity(e)), v = -2 * percent(d);
            if (!enemy(&g->f, i, j) || cheb(c, e) > 3 || !sees(g, i, j) || d < -50 || (!r[R_CLASS] && e->fslow < v) || !stunned(&g->f, e, r[R_FREEZETIME])) continue;
            own[D_FROZEN] += (now + r[R_FREEZETIME] - imax(now, e->fend)) / (double)TICKS;
            e->fslow = v, e->fend = now + r[R_FREEZETIME];
        }
        break;
    case WARCRYC:
        for (int j = 0; j < g->f.n; j++) {
            Char *e = &g->f.c[j];
            int d = skill_difference(f[WARCRY], immunity(e)), q = percent(d), v = -(q * (400 + q) / 400);
            if (!enemy(&g->f, i, j) || cheb(c, e) > 10 || !hears(g->room, spot_of(c), spot_of(e)) || d < -50) continue;
            if (stunned(&g->f, e, r[R_WARCRYTIME]) && e->wslow >= v) {
                e->wslow = -(int)(-v * 1.3334 + 0.5), e->watt = imin(ROWS - 1, (int)(-v / 10.0 + 0.5)), e->wend = now + r[R_WARCRYTIME];
                e->shield = imin(e->shield, shield_max(e));
                own[D_CRIED] += r[R_WARCRYTIME] / (double)TICKS;
            }
            harm(g, j, q * 10, i, 1, 0, 0);
        }
        break;
    case HEALC: {
        Char *o = &g->f.c[c->ax];
        if (o->act == DEAD || !sees(g, i, c->ax) || (o->hleft && c->aim < o->hstr)) break;
        o->hstr = c->aim, o->mstr = o->estr = 0, o->hleft = 31, o->hnext = now + 6;
        own[D_HEALED] += imin(c->aim, (*o->f)[0][HP] * 1000 - o->hp) / 1000.0;
        c->act = IDLE, c->end = now;
        return; // no wait before regenerating
    }
    case WHIRLC: // classfight.c act_whirlwind
        s[S_SPIN]++;
        for (int j = 0; j < g->f.n; j++)
            if (enemy(&g->f, i, j) && cheb(c, &g->f.c[j]) <= WHIRL_RANGE && sees(g, i, j)) swing(&g->f, i, j, f[FIGHT] + 2 * f[WHIRL], 0, whirl_percent(power_of(c, WHIRL)));
        own[D_HP] += s[S_HP] - hp, own[D_SHIELD] += s[S_SHIELD] - sh;
        if (--c->spins <= 0) break;
        act(g, i, WHIRLC, 12, 500, 0);
        return;
    case CHARGEC: { // act_charge
        Char *e = &g->f.c[c->target];
        int t, v;
        if (e->act == DEAD || cheb(c, e) > CHARGE_RANGE + 1 || (t = charge_to(g, i, c->target)) < 0) break;
        g->at[spot_of(c)] = 0, g->at[t] = i + 1;
        c->x = t % GW, c->y = t / GW, c->dx = e->x - c->x, c->dy = e->y - c->y;
        e->engaged |= 1 << i;
        if ((v = charge_stun(power_of(c, CHARGE), immunity(e))) < 0 && stunned(&g->f, e, CHARGE_STUN) && e->wslow >= v * 4 / 3)
            e->wslow = -(int)(-v * 1.3334 + 0.5), e->watt = imin(ROWS - 1, (int)(-v / 10.0 + 0.5)), e->wend = now + CHARGE_STUN;
        swing(&g->f, i, c->target, -1, 0, charge_percent(power_of(c, CHARGE)));
        own[D_HP] += s[S_HP] - hp, own[D_SHIELD] += s[S_SHIELD] - sh;
        break;
    }
    case USE:
        if (g->unlocked || (g->owner == i + 1 && now - g->since >= r[Q_TAKE] && now - g->since <= 2 * r[Q_TAKE])) g->jewel = 1 + c->team;
        break;
    default:
        break;
    }
    if (c->act != SHIELDC) c->regen_from = now;
    c->act = IDLE, c->end = now;
}

static void place(Group *g, int i, int at) { // the free tile nearest to at
    int best = -1, top = FAR;
    for (int t = 0; t < NT; t++) {
        if (g->room->flag[t] & M_MOVE || g->at[t] || g->room->way[at][t] >= top) continue;
        top = g->room->way[at][t], best = t;
    }
    g->f.c[i].x = best % GW, g->f.c[i].y = best / GW;
    g->at[best] = i + 1;
}

static void claim(Group *g) { // clanmaster.c clanspawn_driver, clanspawn_reg: whoever is new starts the wait again
    static const int look[24][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2},
                                    {2, 1}, {2, -1}, {-2, 1}, {-2, -1}, {1, 2}, {1, -2}, {-1, 2}, {-1, -2}, {2, 2}, {2, -2}, {-2, 2}, {-2, -2}};
    for (int k = 0; k < 24; k++) {
        int x = g->room->spot % GW + look[k][0], y = g->room->spot / GW + look[k][1];
        if (!on_map(x, y)) continue;
        for (int i = 0; i < g->f.n; i++) {
            if (g->f.c[i].act == DEAD || g->f.c[i].x != x || g->f.c[i].y != y || g->owner == i + 1) continue;
            g->owner = i + 1, g->since = g->f.tick;
        }
    }
    if (g->owner) g->own[(g->owner - 1) * ND + D_CLAIM] += 2;
}

/* n fights of team A against team B in a room. Members: finals (Fighter),
 * NGPOL policy values. out: wins of A, draws, seconds, ended by the jewel, by
 * the time limit, then each team's S_* sums, then ND numbers per member. */
void battles(int number, int na, const Fighter *fa, const int32_t *pa, int nb, const Fighter *fb, const int32_t *pb, const int32_t *r,
             int n, uint64_t seed, double *out) {
    static Group g;
    const Room *room = rooms[number];
    memset(out, 0, sizeof(double) * (size_t)(5 + 2 * NS + (na + nb) * ND));
    for (int k = 0; k < n; k++) {
        memset(&g, 0, sizeof(g));
        scale = r[R_SCALE], g.f.r = r, g.f.strike = r[R_STRIKE], g.f.n = na + nb, g.f.stat = out + 5, g.own = out + 5 + 2 * NS, g.room = room;
        g.f.rng = (seed + 1 + (uint64_t)k) * 0x9E3779B97F4A7C15ull;
        for (int i = 0; i < 4; i++) rnd(&g.f, 2);
        // where they start: 0 a mix, 1 both on the way, 2 A holds the pedestal and B comes in, 3 the other way round
        int scene = r[Q_SCENE] ? r[Q_SCENE] : (int[]){1, 2, 1, 3}[k % 4], from[2];
        if (room->open) {
            int gap = r[R_NEAR] + rnd(&g.f, r[R_FAR] - r[R_NEAR] + 1), turn = rnd(&g.f, 2), flip = rnd(&g.f, 2), m = GW / 2;
            for (int t = 0; t < 2; t++) {
                int u = m + (t ^ flip ? gap - gap / 2 : -(gap / 2)), v = m + (t ? rnd(&g.f, 5) - 2 : 0);
                from[t] = turn ? tile(v, u) : tile(u, v);
            }
        } else if (scene == 1) {
            for (int tries = 0; tries < 200; tries++) {
                from[0] = room->start[rnd(&g.f, room->nstart)], from[1] = room->start[rnd(&g.f, room->nstart)];
                int a = room->way[room->spot][from[0]], b = room->way[room->spot][from[1]];
                if (iabs(a - b) <= 3 && room->way[from[0]][from[1]] >= 24) break;
            }
        } else from[scene - 2] = room->spot, from[3 - scene] = room->doors[rnd(&g.f, room->ndoor)];
        g.f.tick = 1000 + rnd(&g.f, 8);
        g.begun = g.f.tick;
        int first = rnd(&g.f, g.f.n), next_look = g.begun + rnd(&g.f, 48);
        for (int i = 0; i < g.f.n; i++) {
            Char *c = &g.f.c[i];
            int b = i >= na, q = b ? i - na : i;
            c->f = b ? fb + q : fa + q, c->p = (b ? pb : pa) + q * NGPOL, c->team = b;
            place(&g, i, from[b]);
            int o = from[!b], dx = o % GW - c->x, dy = o / GW - c->y;
            c->dx = iabs(dx) >= iabs(dy) ? (dx > 0) - (dx < 0) : 0, c->dy = iabs(dx) >= iabs(dy) ? 0 : (dy > 0) - (dy < 0);
            c->act = IDLE, c->end = c->start = g.f.tick, c->next = 10, c->target = -1;
            const int32_t *f = (*c->f)[0];
            c->hp = f[HP] * 1000 + r[R_HP] * 1000, c->mana = f[MANA] * 1000, c->endu = f[END] * 1000, c->shield = f[SHIELD] * 500;
            c->potions = r[R_POTIONS], c->regen_from = c->fought = g.f.tick;
        }
        int alive[2] = {na, nb}, stop = g.begun + r[Q_GLIMIT];
        while (alive[0] && alive[1] && !g.jewel && g.f.tick < stop) {
            g.f.tick = imin(imin(next_event(&g.f), stop), imax(next_look, g.f.tick + 1));
            g.unlocked = g.f.tick >= g.begun + r[Q_UNLOCK];
            mark(&g);
            for (int t = 0; t < 2; t++) { // the member most willing to carry who is still up
                int best = -1;
                g.carrier[t] = -1;
                for (int i = 0; i < g.f.n; i++)
                    if (g.f.c[i].team == t && g.f.c[i].act != DEAD && g.f.c[i].p[G_CARRY] > best) best = g.f.c[i].p[G_CARRY], g.carrier[t] = i;
            }
            for (int i = 0; i < g.f.n; i++) {
                Char *c = &g.f.c[i];
                if (c->act == DEAD) continue;
                if (c->fslow && g.f.tick >= c->fend) c->fslow = 0;
                if (c->wslow && g.f.tick >= c->wend) c->wslow = c->watt = 0;
                if (c->frslow && g.f.tick >= c->frend) c->frslow = c->fstack = 0;
                if (!r[R_CLASS]) continue;
                int was = c->bonus;
                c->bonus = 0;
                for (int b = 0; b < g.f.n; b++) { // the strongest standard of his team in reach and sight
                    const Char *o = &g.f.c[b];
                    if (o->team == c->team && o->act != DEAD && g.f.tick < o->bend && lit(&g, tile(o->bx, o->by), spot_of(c), BANNER_RANGE)) c->bonus = imax(c->bonus, banner_bonus(power_of(o, BANNER)));
                }
                if (was > c->bonus) c->shield = imin(c->shield, shield_max(c));
            }
            for (int q = 0; q < g.f.n; q++) {
                int i = (q + first) % g.f.n;
                Char *c = &g.f.c[i];
                if (c->act == DEAD) continue;
                heal_slot(&g.f, c, &c->hleft, &c->hnext, c->hstr, c->mstr, c->estr);
                heal_slot(&g.f, c, &c->hleft2, &c->hnext2, c->hstr2, c->mstr2, c->estr2);
                if (g.f.tick >= c->end) {
                    done(&g, i);
                    if (g.f.tick >= c->end) choose(&g, i);
                }
            }
            for (int i = 0; i < g.f.n; i++)
                if (g.f.c[i].flash_end > g.f.tick && g.f.c[i].act != DEAD) lightning(&g, i, spot_of(&g.f.c[i]), row(&g.f.c[i])[FLASH], &g.f.c[i].flash_near);
            fly(&g);
            if (!room->open && g.f.tick >= next_look) claim(&g), next_look = g.f.tick + 48;
            alive[0] = alive[1] = 0;
            for (int i = 0; i < g.f.n; i++) {
                Char *c = &g.f.c[i];
                if (c->act != DEAD && c->hp < 500) {
                    c->act = DEAD;
                    g.own[i * ND + D_DEAD]++;
                    if (g.owner == i + 1) g.owner = 0;
                }
                if (c->act != DEAD) alive[c->team]++;
            }
        }
        int lead = g.jewel ? (g.jewel == 1 ? 1 : -1) : alive[0] && alive[1] ? 0 : alive[0] - alive[1];
        if (lead > 0) out[0]++;
        else if (!lead) out[1]++;
        out[2] += (g.f.tick - g.begun) / (double)TICKS;
        out[3] += g.jewel > 0;
        out[4] += g.f.tick >= stop && alive[0] && alive[1];
    }
}
