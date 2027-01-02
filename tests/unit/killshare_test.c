/*
 * Unit test for src/killshare.c, the server side of shared kill exp:
 * who is remembered as having hurt a monster and who gets a share when it
 * dies. The world (characters, data blocks, distance, exp) is stubbed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "drdata.h"
#include "party.h"
#include "killshare.h"
#include "hardcore.h"
#include "demonkind.h"
#include "btrace.h"
#include "drvlib.h"

// server.h hides calloc/free behind its own allocator; the test may use them
#undef calloc
#undef free

#define TESTCHARS 64 // MAXCHARS is a run-time value in the server

void btrace(char *msg) {
    printf("btrace: %s\n", msg);
}

// ----- stubs for the parts of the server killshare.c uses -----

struct character *ch;
int ticker;

static int exp_got[TESTCHARS];
static void *block[TESTCHARS];

static struct demonkind_data kind[TESTCHARS]; // of the demons that came in a group
static int has_kind[TESTCHARS];

void *set_data(int cn, int ID, int size) {
    if (ID == DRD_DEMONKIND) {
        has_kind[cn] = 1;
        return kind + cn;
    }
    if (ID != DRD_KILLSHARE) return NULL;
    if (!block[cn]) block[cn] = calloc(1, size);
    return block[cn];
}

void *get_data(int cn, int ID, int size) {
    if (ID == DRD_DEMONKIND) return has_kind[cn] ? kind + cn : NULL;
    if (ID != DRD_KILLSHARE) return NULL;
    return block[cn];
}

// what demonkind_hook.c needs besides, for nothing used here
struct player **player;
int areaID = 4, online;

void tel(const char *event, const char *format, ...) {
}

void update_char(int cn) {
}

void set_sector(int x, int y) {
}

int create_item(char *name) {
    return 0;
}

int create_special_item_any(int tier, int maxchance, int level) {
    return 0;
}

void player_reset_map_cache(int nr) {
}

int map_dist(int fx, int fy, int tx, int ty) { // as in drvlib.c
    int dx = abs(fx - tx), dy = abs(fy - ty);

    return 2 * max(dx, dy) + min(dx, dy);
}

int char_dist(int cn, int co) {
    int dx = abs(ch[cn].x - ch[co].x), dy = abs(ch[cn].y - ch[co].y); // as in drvlib.c

    return 2 * max(dx, dy) + min(dx, dy);
}

void give_exp_bonus(int cn, int val) {
    exp_got[cn] += player_exp(cn, val); // as give_exp() in tool.c
}

static int noexp_above = 10; // levels above the monster from which there is no exp, 5 in dense pents (demonkind_exp())

int kill_score(int cn, int cc) {
    if (ch[cn].flags & CF_PLAYER) return 0;
    if (cc && ch[cc].level <= ch[cn].level + noexp_above) return ch[cn].level;
    return 0;
}

static int party[TESTCHARS]; // 0: none
static int idle[TESTCHARS]; // party.c leaves out members who are idle or gone

int party_id(int cn) {
    return party[cn];
}

int party_near(int ID, int co, int who[PARTY_MAX]) {
    int cn, cnt = 0;

    for (cn = 1; cn < TESTCHARS && cnt < PARTY_MAX; cn++)
        if (party[cn] == ID && !idle[cn] && killshare_party_near(co, cn)) who[cnt++] = cn;
    return cnt;
}

static int wall; // between everybody and everything

int los_can_see(int cn, int xc, int yc, int tx, int ty, int maxdist) {
    return !wall && abs(xc - tx) < maxdist && abs(yc - ty) < maxdist;
}

static unsigned int turn[TESTCHARS], turns;

static int rests[TESTCHARS]; // hasn't struck for 30 seconds

int party_fights(int cn) {
    return !rests[cn] && !idle[cn];
}

unsigned int party_last_turn(int cn) {
    return turn[cn];
}

void party_take_turn(int cn) {
    turn[cn] = ++turns;
}

// ----- test helpers -----

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

static void reset(void) {
    int n;

    for (n = 0; n < TESTCHARS; n++) {
        free(block[n]);
        block[n] = NULL;
    }
    memset(ch, 0, sizeof(struct character) * TESTCHARS);
    memset(exp_got, 0, sizeof(exp_got));
    memset(party, 0, sizeof(party));
    memset(idle, 0, sizeof(idle));
    memset(turn, 0, sizeof(turn));
    ticker = 100000;
    wall = 0;
}

static void make(int cn, int player, int level, int x) {
    ch[cn].flags = CF_USED | (player ? CF_PLAYER : 0);
    ch[cn].level = level;
    ch[cn].serial = 1000 + cn;
    ch[cn].x = x;
    ch[cn].y = 10;
}

// four level 35 players: A, B and C next to the monster (level 40), S a stranger
enum { M = 10,
       PA = 1,
       PB = 2,
       PC = 3,
       PD = 4,
       S = 5 };

static void scene(void) {
    int n;

    reset();
    make(M, 0, 40, 10);
    for (n = PA; n <= S; n++) make(n, 1, 35, 11);
}

static void parties(void) {
    int k, own, extra, base, all;

    // a healer who never hits gets the same as a fighter
    scene();
    party[PA] = party[PB] = 7;
    killshare_record(M, PA, 5000);
    killshare_award(M, PA);
    expect("party of two, fighter", exp_got[PA], 25);
    expect("party of two, healer", exp_got[PB], 25);

    // the same party gets the same when both fight: nothing to gain from tapping
    scene();
    party[PA] = party[PB] = 7;
    killshare_record(M, PA, 5000);
    killshare_record(M, PB, 5000);
    killshare_award(M, PA);
    expect("party of two, both fight", exp_got[PA], 25);

    // a stranger who did his part gets what he would without the healers
    scene();
    party[PA] = party[PB] = party[PC] = 7;
    killshare_record(M, PA, 5000);
    killshare_record(M, S, 5000);
    killshare_award(M, PA);
    expect("stranger beside a party", exp_got[S], 25);
    expect("fighter beside a stranger", exp_got[PA], 15); // (25 + 2 * 10) / 3
    expect("healer beside a stranger", exp_got[PC], 15);

    // a party that only tapped gets nothing, however many stand there
    scene();
    party[PA] = party[PB] = party[PC] = 7;
    killshare_record(M, PA, 500);
    killshare_record(M, S, 9500);
    killshare_award(M, S);
    expect("tapping party", exp_got[PA] + exp_got[PB] + exp_got[PC], 0);
    expect("stranger keeps all", exp_got[S], 40);

    // members who each did a little count together, as one hitter
    scene();
    party[PA] = party[PB] = 7;
    killshare_record(M, PA, 700);
    killshare_record(M, PB, 700);
    killshare_record(M, S, 8600);
    killshare_award(M, S);
    expect("small hits, stranger", exp_got[S], 25);
    expect("small hits, party", exp_got[PA], 17); // (25 + 10) / 2
    expect("small hits, party too", exp_got[PB], 17);

    // two parties
    scene();
    party[PA] = party[PB] = 7;
    party[PC] = party[PD] = 8;
    killshare_record(M, PA, 5000);
    killshare_record(M, PC, 5000);
    killshare_award(M, PC);
    expect("first party", exp_got[PB], 17);
    expect("second party", exp_got[PD], 17);

    // far away or idle: no share, and nobody else loses anything
    scene();
    party[PA] = party[PB] = party[PC] = 7;
    ch[PB].x = 60;
    idle[PC] = 1;
    killshare_record(M, PA, 5000);
    killshare_award(M, PA);
    expect("member far away", exp_got[PB], 0);
    expect("idle member", exp_got[PC], 0);
    expect("alone after all", exp_got[PA], 40);

    // a strong friend kills for a weak one: nothing for the weak one
    scene();
    party[PA] = party[PB] = 7;
    ch[PA].level = 60;
    killshare_record(M, PA, 5000);
    killshare_award(M, PA);
    expect("too strong friend", exp_got[PA], 0);
    expect("carried", exp_got[PB], 0);

    // a monster far above the supporter counts as KILLSHARE_LIFT levels above him
    scene();
    party[PA] = party[PB] = 7;
    ch[PB].level = 10;
    killshare_record(M, PA, 5000);
    killshare_award(M, PA);
    expect("strong friend's own share", exp_got[PA], 25);
    expect("low supporter", exp_got[PB], 12); // 62% of level 20

    // but whoever did his part of the damage gets it all, as before
    scene();
    party[PA] = party[PB] = 7;
    ch[PB].level = 10;
    killshare_record(M, PA, 8000);
    killshare_record(M, PB, 2000);
    killshare_award(M, PA);
    expect("low fighter", exp_got[PB], 25);

    // a supporter too high for the monster gets nothing and costs nothing
    scene();
    party[PA] = party[PB] = 7;
    ch[PB].level = 60;
    killshare_record(M, PA, 5000);
    killshare_award(M, PA);
    expect("high supporter", exp_got[PB], 0);
    expect("helped by a high supporter", exp_got[PA], 40);

    // together never more than the pool of killshare_split(), and the same
    // as killshare_split() for a party on its own
    for (base = 1000; base <= 200000; base += 66333)
        for (k = 1; k <= KILLSHARE_SLOTS; k++)
            for (own = 1; own <= k && own <= PARTY_MAX; own++)
                for (extra = 0; own + extra <= PARTY_MAX; extra++) {
                    all = (k - own) * killshare_split(base, k) + (own + extra) * killshare_party(base, k, own, extra);
                    if (all > base * (100 + KILLSHARE_BONUS * (k + extra - 1)) / 100) expect("pool", all, base * (100 + KILLSHARE_BONUS * (k + extra - 1)) / 100);
                    if (k == own) expect("party alone", killshare_party(base, k, own, extra), killshare_split(base, k + extra));
                }
}

// ----- hardcore characters: the shares as ever, then his own gets 35% more -----

static void hardcore(void) {
    hardcore_on = 1;

    scene();
    ch[PA].flags |= CF_HARDCORE;
    killshare_record(M, PA, 5000);
    killshare_award(M, PA);
    expect("hardcore alone", exp_got[PA], 54);

    scene();
    ch[PA].flags |= CF_HARDCORE;
    killshare_record(M, PA, 5000);
    killshare_record(M, S, 5000);
    killshare_award(M, PA);
    expect("hardcore beside a stranger", exp_got[PA], 34); // 25 and 35%
    expect("the stranger neither gains nor loses", exp_got[S], 25);

    scene();
    party[PA] = party[PB] = party[PC] = 7;
    ch[PB].flags |= CF_HARDCORE;
    killshare_record(M, PA, 5000);
    killshare_record(M, S, 5000);
    killshare_award(M, PA);
    expect("a fighter with a hardcore healer", exp_got[PA], 15);
    expect("the hardcore healer", exp_got[PB], 20); // 15 and 35%
    expect("the other healer", exp_got[PC], 15);
    expect("a stranger beside them", exp_got[S], 25);

    // 10 levels too high is nothing, hardcore or not
    scene();
    ch[PA].level = 60;
    ch[PA].flags |= CF_HARDCORE;
    killshare_record(M, PA, 5000);
    killshare_award(M, PA);
    expect("hardcore, too high", exp_got[PA], 0);

    hardcore_on = 0;
    scene();
    ch[PA].flags |= CF_HARDCORE;
    killshare_record(M, PA, 5000);
    killshare_award(M, PA);
    expect("the switch is off", exp_got[PA], 40);
}

// ----- who finds loot in the body -----

static int looters(int killer) { // one bit for each player
    int who[PARTY_MAX], n, cnt = killshare_looters(M, killer, who), bits = 0;

    if (who[0] != killer) return -1;
    for (n = 0; n < cnt; n++) bits |= 1 << who[n];
    return bits;
}

static void loot(void) {
    // nobody else without a party, however much they did
    scene();
    killshare_record(M, S, 9000);
    killshare_record(M, PA, 1000);
    expect("the last hit, as ever", looters(PA), 1 << PA);

    // the party of the killer, supporters included, and no other
    scene();
    party[PA] = party[PB] = 7;
    party[PC] = party[PD] = 8;
    killshare_record(M, PA, 5000);
    killshare_record(M, PC, 5000);
    expect("the killer's party", looters(PA), 1 << PA | 1 << PB);
    expect("a member who only stands by gets the kill", looters(PB), 1 << PA | 1 << PB);
    expect("a stranger gets it", looters(S), 1 << S);

    // no exp, no loot; the killer always
    scene();
    party[PA] = party[PB] = party[PC] = party[PD] = 7;
    ch[PB].x = 60;
    idle[PC] = 1;
    ch[PD].level = 60;
    killshare_record(M, PA, 5000);
    expect("far away, idle, too high", looters(PA), 1 << PA);
    ch[PD].level = 35;
    ch[PA].level = 60;
    expect("a strong friend's kill", looters(PA), 1 << PA);
}

// ----- how near -----

static int wants_all(int cn, int victim) {
    return 1;
}

// Everything a kill is worth at once: does PB, who stands dx and dy tiles from it, have a part in it?
static void stands_at(const char *what, int dx, int dy, int part) {
    scene();
    party[PA] = party[PB] = 7;
    ch[PB].x = 10 + dx;
    ch[PB].y = 10 + dy;
    turn[PA] = 1; // it is his turn
    killshare_record(M, PA, 5000);
    expect(what, looters(PA), part ? 1 << PA | 1 << PB : 1 << PA);
    expect(what, killshare_mission(M, PA, wants_all), part ? PB : PA);
    killshare_award(M, PA);
    expect(what, exp_got[PB], part ? 25 : 0);
    expect(what, exp_got[PA], part ? 25 : 40);
}

static void ranges(void) {
    stands_at("20 tiles straight", 20, 0, 1);
    stands_at("21 tiles", 21, 0, 0);
    stands_at("13 tiles each way", 13, 13, 1);
    stands_at("14 tiles each way", 14, 14, 0);

    // behind a wall only what was near before there was a longer range
    for (int n = 0; n <= 20; n++) {
        scene();
        party[PB] = 7;
        ch[PB].x = 10 + n;
        wall = 1;
        expect("behind a wall", killshare_party_near(M, PB), n <= 8);
        wall = 0;
        expect("in sight", killshare_party_near(M, PB), 1);
        expect("a place is as near as a monster there", killshare_place_near(ch[M].x, ch[M].y, PB), 1);
    }

    // who fought counts from 20 tiles in a party, in sight or not, and from 8 without one
    for (int n = 0; n < 3; n++) {
        scene();
        if (n) party[PA] = party[PB] = 7;
        ch[PB].x = 10 + (n == 2 ? 21 : 20);
        wall = 1;
        killshare_record(M, PA, 4000);
        killshare_record(M, PB, 6000);
        expect("a fighter far off", killshare_most(M, PA), n == 1 ? PB : PA);
        killshare_award(M, PA);
        expect("his share", exp_got[PB], n == 1 ? 25 : 0);
        expect("and the other's", exp_got[PA], n == 1 ? 25 : 40);
    }

    // a stranger's range is what it was, also beside a party
    scene();
    party[PA] = party[PB] = 7;
    ch[S].x = 10 + 9;
    killshare_record(M, PA, 5000);
    killshare_record(M, S, 5000);
    killshare_award(M, PA);
    expect("a stranger 9 tiles off", exp_got[S], 0);
    expect("the party", exp_got[PB], 25);
}

// ----- governor's missions go round in a party -----

static int need[TESTCHARS], done[TESTCHARS]; // demons of the monster's level still to slay, slain

static int wants(int cn, int victim) {
    return need[cn] > 0;
}

// Members 1..6 next to the monster, no missions yet.
static void six(void) {
    int cn;

    reset();
    memset(need, 0, sizeof(need));
    memset(done, 0, sizeof(done));
    for (cn = 1; cn <= 6; cn++) make(cn, 1, 35, 10 + cn), party[cn] = 7;
}

// Player cn kills k monsters; returns for how many missions they counted.
static int slay(int cn, int k) {
    int who, counted = 0;

    while (k--) {
        make(M, 0, 40, 10);
        free(block[M]);
        block[M] = NULL;
        killshare_record(M, cn, 5000);
        who = killshare_mission(M, cn, wants);
        if (!wants(who, M)) continue; // check_military_solve() counts nothing
        need[who]--;
        done[who]++;
        counted++;
    }
    return counted;
}

static void mission_turns(void) {
    int n;

    // one mission among six: every kill counts for it, whoever kills
    six();
    need[4] = 10;
    expect("one mission", slay(1, 10), 10);
    expect("one mission, the healer's", done[4], 10);
    expect("nothing left to count", slay(1, 5), 0);

    // three missions: a third each
    six();
    need[1] = need[3] = need[5] = 100;
    expect("three missions", slay(1, 30), 30);
    for (n = 1; n <= 5; n += 2) expect("a third each", done[n], 10);

    // six: a sixth each, and never one kill for two
    six();
    for (n = 1; n <= 6; n++) need[n] = 100;
    expect("six missions", slay(1, 60), 60);
    for (n = 1; n <= 6; n++) expect("a sixth each", done[n], 10);

    // a finished mission drops out of the turn, the others go on evenly
    six();
    need[1] = 2, need[2] = need[3] = 100;
    expect("one finishes", slay(1, 22), 22);
    expect("finished", done[1], 2);
    expect("the rest is shared", done[2], 10);
    expect("the rest is shared evenly", done[3], 10);

    // walking off, idling, leaving: no turn, and no claim on missed ones
    six();
    need[1] = need[2] = need[3] = 100;
    slay(1, 3);
    ch[2].x = 100;
    slay(1, 4);
    expect("walked off", done[2], 1);
    expect("the others carry on", done[1] * 100 + done[3], 303);
    ch[2].x = 12;
    slay(1, 6);
    expect("back: in turn again, nothing made up for", done[2], 3);
    idle[3] = 1;
    n = done[3];
    slay(1, 6);
    expect("idle", done[3], n);
    idle[3] = 0;
    party[3] = 0;
    slay(1, 6);
    expect("left the party", done[3], n);

    // the 10 levels: no turn for who gets no exp, but the fighter himself
    // counts as without a party
    six();
    need[1] = need[2] = 100;
    ch[2].level = 60;
    slay(1, 4);
    expect("supporter too high", done[2], 0);
    six();
    need[1] = need[2] = 100;
    ch[1].level = 60;
    slay(1, 4);
    expect("carried by a strong friend", done[2], 0);
    expect("the strong friend's own", done[1], 4);

    // strangers side by side: who did most of the damage, his party's turn
    six();
    make(9, 1, 35, 11);
    need[9] = need[2] = 10;
    make(M, 0, 40, 10);
    killshare_record(M, 9, 6000);
    killshare_record(M, 1, 4000);
    expect("the stranger did most", killshare_mission(M, 1, wants), 9);
    killshare_record(M, 1, 4000);
    expect("the party did most", killshare_mission(M, 9, wants), 2);
    need[2] = 0;
    expect("nobody in the party needs it", killshare_mission(M, 9, wants), 1);
}

// Small demons in a party, the rule of kill_char(): a group counts as one, with
// its last, and only that one uses up a turn, whoever slays which of them.
static void groups_and_turns(void) {
    static const int demon[DEMONKIND_GROUP] = {20, 21, 22, 23, 24};
    int g, n, k, who, counted = 0;

    six();
    need[1] = need[2] = need[3] = 100;
    for (g = 0; g < 9; g++) {
        for (n = 0; n < DEMONKIND_GROUP; n++) {
            free(block[demon[n]]);
            block[demon[n]] = NULL;
            make(demon[n], 0, 40, 10);
            ch[demon[n]].driver = CDR_PENTER;
            ch[demon[n]].serial = 5000 + g * 10 + n;
        }
        memset(kind, 0, sizeof(kind));
        demonkind_mates(demon, DEMONKIND_GROUP);

        for (n = 0; n < DEMONKIND_GROUP; n++) {
            k = demon[(n + g) % DEMONKIND_GROUP];
            killshare_record(k, 1 + (g + n) % 6, 5000);
            ch[k].flags |= CF_DEAD;
            expect("only the last of the group counts", demonkind_counts(k), n == DEMONKIND_GROUP - 1);
            if (!demonkind_counts(k)) continue;
            who = killshare_mission(k, 1 + (g + n) % 6, wants);
            need[who]--;
            done[who]++;
            counted++;
        }
    }
    expect("nine groups, nine kills", counted, 9);
    for (n = 1; n <= 3; n++) expect("three groups for each mission", done[n], 3);
}

// In dense pents a kill counts for every member who fights.
static void fighters(void) {
    int who[PARTY_MAX], n, cnt;

    six();
    make(M, 0, 40, 10);
    killshare_record(M, 3, 5000);
    expect("all six", killshare_fighters(M, 1, who), 6);
    expect("who did most is the first", who[0], 3);
    for (n = cnt = 0; n < 6; n++) cnt |= 1 << who[n];
    expect("each once", cnt, 0x7e);
    rests[2] = 1;
    idle[4] = 1;
    ch[5].x = 100;
    ch[6].level = 60;
    cnt = killshare_fighters(M, 1, who);
    expect("not who rests, idles, walked off or is too strong", cnt, 2);
    expect("those two", who[0] * 10 + who[1], 31);
    rests[2] = idle[4] = 0;

    six(); // whoever has outgrown the demons gets no exp, so no part, and takes none from the others
    noexp_above = 5;
    make(M, 0, 40, 10);
    ch[1].level = 46;
    for (n = 3; n <= 6; n++) party[n] = 0;
    killshare_record(M, 1, 1000);
    killshare_record(M, 2, 5000);
    expect("6 levels above", killshare_fighters(M, 1, who) * 10 + who[0], 12);
    ch[1].level = 45;
    expect("5 levels above", killshare_fighters(M, 1, who), 2);
    noexp_above = 10;

    six(); // a strong one hunts far below himself: no exp, but his mission counts as alone
    ch[1].level = 60;
    make(M, 0, 40, 10);
    killshare_record(M, 1, 5000);
    expect("a strong one's own", killshare_fighters(M, 1, who) * 10 + who[0], 11);

    six();
    make(9, 1, 35, 11);
    make(M, 0, 40, 10);
    killshare_record(M, 9, 6000);
    killshare_record(M, 1, 4000);
    expect("a stranger who did most", killshare_fighters(M, 1, who) * 10 + who[0], 19);
}

int main(void) {
    enum { MON = 10,
           A = 1,
           B = 2,
           C = 3,
           NPC = 4 };

    ch = calloc(TESTCHARS, sizeof(struct character));

    // one player alone keeps the full kill exp
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11);
    killshare_record(MON, A, 5000);
    killshare_award(MON, A);
    expect("alone", exp_got[A], 40);

    // two players who both did real damage share a bigger pool
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 35, 12);
    killshare_record(MON, A, 6000);
    killshare_record(MON, B, 4000);
    killshare_award(MON, B);
    expect("pair, first", exp_got[A], 25);
    expect("pair, killer", exp_got[B], 25);

    // a single tap (under 10% of the damage) gets nothing
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 5, 12);
    killshare_record(MON, A, 9500);
    killshare_record(MON, B, 500);
    killshare_award(MON, A);
    expect("tapper", exp_got[B], 0);
    expect("tank keeps all", exp_got[A], 40);

    // the killer always counts, even with a tiny part of the damage
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 35, 12);
    killshare_record(MON, A, 9800);
    killshare_record(MON, B, 200);
    killshare_award(MON, B);
    expect("last-hit killer", exp_got[B], 25);
    expect("damage dealer", exp_got[A], 25);

    // the 10-level rule applies per player
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 60, 12);
    killshare_record(MON, A, 5000);
    killshare_record(MON, B, 5000);
    killshare_award(MON, A);
    expect("in range", exp_got[A], 25);
    expect("too high level", exp_got[B], 0);

    // players who wandered off, logged out, died or hit long ago don't count
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 35, 40), make(C, 1, 35, 12);
    killshare_record(MON, A, 5000);
    killshare_record(MON, B, 5000);
    killshare_record(MON, C, 5000);
    ch[C].serial++; // C logged out and the slot was reused
    killshare_award(MON, A);
    expect("far away", exp_got[B], 0);
    expect("reused slot", exp_got[C], 0);
    expect("only one left", exp_got[A], 40);

    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 35, 12);
    killshare_record(MON, B, 5000);
    ticker += KILLSHARE_MEMORY + 1;
    killshare_record(MON, A, 5000);
    killshare_award(MON, A);
    expect("old hit", exp_got[B], 0);

    // an NPC kill: players who did the damage still get their share,
    // the NPC gets nothing extra
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(NPC, 0, 40, 12);
    killshare_record(MON, A, 5000);
    killshare_record(MON, NPC, 5000); // ignored, not a player
    killshare_award(MON, NPC);
    expect("player after NPC kill", exp_got[A], 40);
    expect("NPC killer", exp_got[NPC], 0);

    // an NPC kill with no player involved: NPC killer gets it, as before
    reset();
    make(MON, 0, 40, 10), make(NPC, 0, 40, 12);
    killshare_award(MON, NPC);
    expect("NPC alone", exp_got[NPC], 40);

    // killing a player gives no exp to anyone
    reset();
    make(MON, 1, 40, 10), make(A, 1, 35, 11);
    killshare_record(MON, A, 5000);
    killshare_award(MON, A);
    expect("player kill", exp_got[A], 0);

    // more attackers than slots: the oldest is forgotten, nothing breaks
    reset();
    make(MON, 0, 40, 10);
    for (int n = 11; n < 11 + KILLSHARE_SLOTS + 2; n++) {
        make(n, 1, 35, 11);
        ticker++;
        killshare_record(MON, n, 1000);
    }
    killshare_award(MON, 11 + KILLSHARE_SLOTS + 1);
    expect("oldest forgotten", exp_got[11], 0);
    expect("newest counted", exp_got[11 + KILLSHARE_SLOTS + 1] > 0, 1);

    // a governor's mission counts a monster once, for who did most of it
    reset();
    make(MON, 0, 40, 10), make(A, 1, 35, 11), make(B, 1, 35, 12), make(NPC, 0, 40, 12);
    expect("no damage known: the killer", killshare_most(MON, B), B);
    killshare_record(MON, A, 5000);
    killshare_record(MON, B, 5000);
    expect("a draw: the killer", killshare_most(MON, A), A);
    expect("a draw: the killer, the other way round", killshare_most(MON, B), B);
    killshare_record(MON, A, 1);
    expect("the last hit is not enough", killshare_most(MON, B), A);
    expect("an NPC takes the last hit", killshare_most(MON, NPC), A);
    ch[A].x = 100;
    expect("gone: the next one", killshare_most(MON, B), B);

    parties();
    hardcore();
    loot();
    ranges();
    mission_turns();
    fighters();
    groups_and_turns();

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
