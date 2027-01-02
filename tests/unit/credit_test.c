/*
 * Unit test: who gets the credit when a quest asks for a kill (docs/groups.md).
 * credit_test.sh links it with one area's real driver file at a time (-DAREA_...)
 * and the real killshare.c; the last build has the real party.c instead and
 * looks at who counts as helping. The world round them is stubbed.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef PARTY_REAL
#include "../../src/party.c"
#else
#include "server.h"
#include "party.h"
#endif
#include "drdata.h"
#include "drvlib.h"
#include "killshare.h"

#undef calloc
#undef free

#define CHARS 64

struct character *ch;
struct item *it;
struct map *map;
int ticker = 1000000, maxchars = CHARS, areaID = 1;

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

static void *block[CHARS][8];
static int block_ID[8];
void *set_data(int cn, int ID, int size) {
    int n;

    for (n = 0; n < 8 && block_ID[n] && block_ID[n] != ID; n++);
    block_ID[n] = ID;
    if (!block[cn][n]) block[cn][n] = calloc(1, size + 64);
    return block[cn][n];
}
void *get_data(int cn, int ID, int size) { return set_data(cn, ID, size); }

static int told[CHARS], quests[CHARS], teleported[CHARS];
int log_char(int cn, int type, int dat1, char *format, ...) {
    told[cn]++;
    return 1;
}
void elog(char *format, ...) {
    printf("FAIL elog: %s\n", format);
    failures++;
}
void btrace(char *msg) {}
int char_dist(int cn, int co) { // as in drvlib.c
    int dx = abs(ch[cn].x - ch[co].x), dy = abs(ch[cn].y - ch[co].y);

    return 2 * max(dx, dy) + min(dx, dy);
}
int kill_score(int cn, int cc) { return ch[cc].level <= ch[cn].level + 10 ? ch[cn].level : 0; }
int questlog_done(int cn, int qnr) { return ++quests[cn]; }
int teleport_char_driver(int cn, int x, int y) {
    teleported[cn]++;
    ch[cn].x = ch[cn].y = 200;
    return 1;
}
void destroy_item_byID(int cn, int ID) {}

enum { A = 1,
       B,
       C,
       D,
       S,
       M = 20 }; // A kills, B helps, C is far away, D 60 levels up, S is a stranger; M the monster

static void scene(void) {
    int cn;

    memset(ch, 0, sizeof(struct character) * CHARS);
    memset(told, 0, sizeof(told));
    memset(teleported, 0, sizeof(teleported));
    for (cn = A; cn <= S; cn++) {
        ch[cn].flags = CF_USED | CF_PLAYER | CF_WARRIOR;
        ch[cn].serial = 100 + cn;
        ch[cn].ID = 1000 + cn;
        ch[cn].player = cn;
        ch[cn].level = 50;
        ch[cn].x = ch[cn].y = 10;
    }
    ch[C].x = 100;
    ch[D].level = 110;
    ch[M].flags = CF_USED;
    ch[M].serial = 777;
    ch[M].level = 50;
    ch[M].x = ch[M].y = 10;
    ch[M].respawn = 5000;
}

#ifndef PARTY_REAL

#include "arkhata.h"
#include "aston.h"
#include "exkordon.h"
#include "misc2_ppd.h"

int ch_died_driver(int nr, int cn, int co);

static int together;
int party_id(int cn) { return together && cn >= A && cn <= D ? 7 : 0; }
int party_near(int ID, int co, int who[PARTY_MAX]) {
    int cn, cnt = 0;

    for (cn = A; cn <= D; cn++)
        if (killshare_party_near(co, cn)) who[cnt++] = cn;
    return cnt;
}
unsigned int party_last_turn(int cn) { return 0; }
int party_fights(int cn) { return 1; }
void party_take_turn(int cn) {}
void give_exp_bonus(int cn, int val) {}

#if defined AREA_brannington
#define WHAT "30 sentinels"
#define DRIVER CDR_CENTINEL
#define DATA DRD_STAFFER_PPD, sizeof(struct staffer_ppd)
#define START ((struct staffer_ppd *)p)->centinel_count = 7
#define NOW ((struct staffer_ppd *)p)->centinel_count
#define DONE 8
#elif defined AREA_bran_forest
#define WHAT "the head robber"
#define DRIVER CDR_WHITEROBBERBOSS
#define DATA DRD_STAFFER_PPD, sizeof(struct staffer_ppd)
#define START ((struct staffer_ppd *)p)->broklin_state = 5
#define NOW ((struct staffer_ppd *)p)->broklin_state
#define DONE 11
#elif defined AREA_arkhata
#define WHAT "the book eater"
#define DRIVER CDR_BOOKEATER
#define DATA DRD_ARKHATA_PPD, sizeof(struct arkhata_ppd)
#define START ((struct arkhata_ppd *)p)->monk_state = 19
#define NOW ((struct arkhata_ppd *)p)->monk_state
#define DONE 20
#elif defined AREA_exkordon
#define WHAT "robbers for the thieves' guild"
#define DRIVER CDR_TWOROBBER
#define LEVEL 33
#define DATA DRD_TWOCITY_PPD, sizeof(struct twocity_ppd)
#define START ((struct twocity_ppd *)p)->thief_state = 8, ((struct twocity_ppd *)p)->thief_killed[0] = 3
#define NOW ((struct twocity_ppd *)p)->thief_killed[0]
#define DONE 4
#elif defined AREA_fdemon
#define WHAT "the Commander's demon"
#define DRIVER CDR_FDEMON_DEMON
#define DATA DRD_FARMY_PPD, 4096 // struct farmy_ppd is fdemon.c's own
#define START ch[M].sprite = 190, *(int *)p = 16 // boss_stage
#define NOW (*(int *)p)
#define DONE 18
#elif defined AREA_forest
#define WHAT "the imps"
#define DRIVER CDR_FORESTMONSTER
#define DATA DRD_AREA3_PPD, sizeof(struct area3_ppd)
#define START ch[M].sprite = 306, ((struct area3_ppd *)p)->imp_state = 2, ((struct area3_ppd *)p)->imp_kills = 3
#define NOW ((struct area3_ppd *)p)->imp_kills
#define DONE 4
#elif defined AREA_swamp
#define WHAT "Clara's beast"
#define DRIVER CDR_SWAMPMONSTER
#define DATA DRD_AREA3_PPD, sizeof(struct area3_ppd)
#define START ch[M].flags |= CF_HARDKILL, ((struct area3_ppd *)p)->clara_state = 12
#define NOW ((struct area3_ppd *)p)->clara_state
#define DONE 14
#endif

// One kill by A; one bit for each player it counted for
static int kill(int killer) {
    void *p;
    int cn, bits = 0, before[S + 1];

    scene();
#ifdef LEVEL
    ch[M].level = LEVEL;
    for (cn = A; cn <= S; cn++) ch[cn].level = cn == D ? 110 : LEVEL;
#endif
    for (cn = A; cn <= S; cn++) {
        p = set_data(cn, DATA);
        START;
        before[cn] = NOW;
    }
    ch_died_driver(DRIVER, M, killer);
    for (cn = A; cn <= S; cn++) {
        p = set_data(cn, DATA);
        if (NOW == before[cn]) continue;
        expect(WHAT ": counted once", NOW, DONE);
        bits |= 1 << cn;
    }
    return bits;
}

int main(void) {
    ch = calloc(CHARS, sizeof(struct character));
    it = calloc(100, sizeof(struct item));

    expect(WHAT ": without a party the killer's", kill(A), 1 << A);
    together = 1;
    expect(WHAT ": the killer and who shares the kill, not who is far away, too high or a stranger", kill(A), 1 << A | 1 << B);
    expect(WHAT ": whoever of them lands the last hit", kill(B), 1 << A | 1 << B);
    expect(WHAT ": a stranger's kill", kill(S), 1 << S);
    expect(WHAT ": nobody's kill", kill(0), 0);

#ifdef AREA_brannington
    { // the last one leads on, each when he has his 30
        struct staffer_ppd *a, *b;

        scene();
        a = set_data(A, DATA);
        b = set_data(B, DATA);
        a->centinel_count = 29;
        b->centinel_count = 20;
        ch_died_driver(DRIVER, M, A);
        expect("30 sentinels: on he goes", teleported[A] * 100 + a->centinel_count, 100);
        expect("the other needs 9 more", teleported[B] * 100 + b->centinel_count, 21);
    }
#endif
#ifdef AREA_arkhata
    { // Ramin's undead stay down longer while somebody hunts them
        struct arkhata_ppd *a, *b;

        scene();
        a = set_data(A, DATA);
        b = set_data(B, DATA);
        a->ramin_state = b->ramin_state = 0;
        ch_died_driver(CDR_ARKHATASKELLY, M, A);
        expect("nobody hunts them", ch[M].respawn, TICKS * 15);
        scene();
        b->ramin_state = 6;
        ch_died_driver(CDR_ARKHATASKELLY, M, A);
        expect("a member does", ch[M].respawn, 5000);
        expect("it was the last one: his quest is done", b->ramin_state, 7);
        expect("not the other's", a->ramin_state, 0);
        scene();
        ch_died_driver(CDR_ARKHATASKELLY, M, 0);
        expect("killed by nobody", ch[M].respawn, TICKS * 15);
    }
#endif
#ifdef AREA_exkordon
    { // killing the guild's master is held against the killer only
        struct twocity_ppd *a, *b;

        scene();
        a = set_data(A, DATA);
        b = set_data(B, DATA);
        a->thief_state = b->thief_state = 12;
        ch_died_driver(CDR_TWOTHIEFMASTER, M, A);
        expect("the killer", a->thief_state, 50);
        expect("not his party", b->thief_state, 12);
    }
#endif
#ifdef AREA_swamp
    { // the glow that makes a quest item of a weapon
        scene();
        for (int cn = A; cn <= B; cn++) {
            ch[cn].x = 145, ch[cn].y = 85;
            ch[cn].item[WN_RHAND] = cn;
            memset(it + cn, 0, sizeof(struct item));
        }
        ch[M].x = 145, ch[M].y = 85;
        ch_died_driver(DRIVER, M, A);
        expect("the killer's weapon glows", it[A].drdata[36], 1);
        expect("nobody else's", it[B].drdata[36], 0);
    }
#endif

    fprintf(stderr, WHAT ": %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

#else // who helps his party, party.c

int db_party(char *opt1, char *opt2) { return 1; }
static int sight = 1;
int los_can_see(int cn, int xc, int yc, int tx, int ty, int maxdist) { return sight; }
int getfirst_char(void) { return A; }
int getnext_char(int cn) { return cn < S ? cn + 1 : 0; }

static int near_bits(void) {
    int who[PARTY_MAX], n, cnt = party_near(7, M, who), bits = 0;

    for (n = 0; n < cnt; n++) bits |= 1 << who[n];
    return bits;
}

#define MINUTES(n) ((n) * 60 * TICKS)

int main(void) {
    int cn;

    ch = calloc(CHARS, sizeof(struct character));
    pc = calloc(CHARS, sizeof(struct party_char));
    scene();
    look_after();
    for (cn = A; cn <= D; cn++) pc[cn].party = 7;

    expect("just arrived: everybody near", near_bits(), 1 << A | 1 << B | 1 << D);
    ticker += MINUTES(2);
    expect("two minutes", near_bits(), 1 << A | 1 << B | 1 << D);
    ticker++;
    ch[B].x++; // a step is no help
    ch[B].action = AC_WALK;
    look_after();
    expect("a step a minute doesn't do it", near_bits(), 0);
    expect("he hears why", told[B], 1);
    near_bits();
    near_bits();
    expect("once", told[B], 1);

    party_help(B, M);
    expect("a blow at a monster", near_bits(), 1 << B);
    party_help(A, B);
    expect("a heal for a member", near_bits(), 1 << A | 1 << B);
    party_help(D, D);
    expect("not for himself", near_bits(), 1 << A | 1 << B);
    party_help(D, S);
    expect("not for a stranger", near_bits(), 1 << A | 1 << B);
    party_help(0, M); // poison, a trap
    party_help(M, B); // the monster
    ticker += MINUTES(2) + 1;
    expect("it wears off", near_bits(), 0);
    expect("and he hears it again", told[B], 2);

    // 20 tiles away in sight the same rule goes for him, 21 away or behind a wall he is not meant at all
    ch[B].x = ch[M].x + 20;
    expect("no help, far off but in sight", near_bits(), 0);
    party_help(B, M);
    expect("help from far off", near_bits(), 1 << B);
    sight = 0;
    expect("behind a wall", near_bits(), 0);
    sight = 1;
    ch[B].x++;
    expect("too far", near_bits(), 0);
    cn = told[B];
    ticker += MINUTES(2) + 1;
    near_bits();
    expect("and nobody tells him that he didn't help", told[B], cn);
    ch[B].x = 10;

    // without a party a heal for somebody else is no help for anyone
    pc[S].helped = 5;
    party_help(S, A);
    expect("no party", pc[S].helped, 5);

    // another player with his number starts afresh
    ch[A].serial++;
    look_after();
    expect("a new character", pc[A].helped, ticker);

    // a healer in a long fight: one heal every two minutes keeps him in
    for (cn = 0; cn < 10; cn++) {
        party_help(B, D);
        ticker += MINUTES(2);
        expect("a healer who has little to heal", near_bits() >> B & 1, 1);
    }

    fprintf(stderr, "helping: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

#endif
