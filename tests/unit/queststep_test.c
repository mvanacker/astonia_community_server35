/*
 * Unit test for the quest log's data (src/queststep.c, src/questtrack.c).
 *
 * 1. The table: every quest that somebody gives has steps, the last one without a
 *    condition, each with a text and (but for the riddles named here) a place.
 * 2. Every quest in every state of its NPCs, with and without what they want: there
 *    is always a step, and each row of the table is needed.
 * 3. Some quests from taking them to handing them in, with their counts.
 * 4. What is sent: everything once after subscribing, then only what changed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "drdata.h"
#include "drvlib.h"
#include "item_id.h"
#include "cameron.h"
#include "aston.h"
#include "exkordon.h"
#include "misc2_ppd.h"
#include "vault_ppd.h"
#include "nomad_ppd.h"
#include "caligar_ppd.h"
#include "arkhata.h"
#include "questlog.h"
#include "dialogue.h"
#include "ext.h"
#include "queststep.h"
#include "questtrack.h"

#undef calloc
#undef malloc
#undef free
#undef realloc

#define PC 1
#define PC2 2

static int fails, checks;

static void check(int cond, const char *format, ...) {
    va_list args;

    checks++;
    if (cond || fails++ > 40) return;
    printf("FAIL ");
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
}

// ----- the world -----

static struct character chars[4];
static struct item items[64];
static struct player pl[3];
struct character *ch = chars;
struct item *it = items;
struct map *map;
static struct player *slots[MAXPLAYER];
struct player **player = slots;
void *con;
int ticker = 1000, areaID = 1, realtime = 1000000, hour = 12;
static int first_kill, party;

void *xmalloc(int size, int ID) {
    return calloc(1, size);
}
void *xrealloc(void *ptr, int size, int ID) {
    return realloc(ptr, size);
}
void xfree(void *ptr) {
    free(ptr);
}
int mem_usage;
void prof_stop(int task, unsigned long long cycle) {
}
unsigned long long prof_start(int task) {
    return 0;
}
int elog(const char *format, ...) {
    va_list args;

    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
    fails++;
    return 0;
}
int dlog(int cn, int in, const char *format, ...) {
    return 0;
}
int log_char(int cn, int type, int dat1, const char *format, ...) {
    return 0;
}
void btrace(char *msg) {
}
int check_first_kill(int cn, int nr) {
    return first_kill;
}
void destroy_item(int in) {
}
int give_exp(int cn, int val) {
    return 1;
}
int player_exp(int cn, int val) {
    return val;
}
int level_value(int level) {
    return 1000;
}
int mission_solved(int cn) {
    return 0;
}
int server_chat(int channel, char *text) {
    return 0;
}
int party_id(int cn) {
    return party;
}
char *get_section_name_in(int area, int x, int y) {
    return "Somewhere";
}
int has_item(int cn, int ID) {
    int n;

    for (n = 0; n < INVENTORYSIZE; n++) {
        if (ch[cn].item[n] && it[ch[cn].item[n]].ID == ID) return ch[cn].item[n];
    }
    return ch[cn].citem && it[ch[cn].citem].ID == ID ? ch[cn].citem : 0;
}

// what the client got
static unsigned char got[200][2048];
static int got_len[200], gots;

int ext_send(int nr, int sub, const void *data, int len) {
    check(sub == EXT_SV_QUESTS && len <= 2048, "sub-code %d, %d bytes", sub, len);
    if (gots < 200) {
        memcpy(got[gots], data, len);
        got_len[gots++] = len;
    }
    return 1;
}
void sendquestlog(int cn, int nr) { // the old client's quest log
}

// ----- helpers -----

static void carry(int cn, int ID) { // in a slot of its own; 0 drops everything
    int n;

    if (!ID) {
        memset(ch[cn].item, 0, sizeof(ch[cn].item));
        ch[cn].citem = 0;
        return;
    }
    for (n = 30; ch[cn].item[n]; n++);
    ch[cn].item[n] = (cn - 1) * 30 + n - 29;
    memset(it + ch[cn].item[n], 0, sizeof(*it));
    it[ch[cn].item[n]].ID = ID;
    if (ID == IID_AREA19_SALT) *(unsigned int *)it[ch[cn].item[n]].drdata = 100;
}

static void fresh(int cn) {
    struct data *dat, *next;

    for (dat = ch[cn].dat; dat; dat = next) {
        next = dat->next;
        free(dat->data);
        free(dat);
    }
    ch[cn].dat = NULL;
    carry(cn, 0);
    ch[cn].flags = CF_USED | CF_PLAYER;
    ch[cn].level = 60;
}

static void set_open(int cn, int qnr, int flags) {
    struct quest *quest = set_data(cn, DRD_QUESTLOG_PPD, sizeof(struct quest) * MAXQUEST);

    quest[qnr].flags = flags;
}

static int given(int qnr) { // does anybody give it?
    return qnr == 54 || dlg_quest_nr(qnr);
}

static int riddle(const struct qstep *s) { // where it is, is the riddle
    return s->qnr == 78;
}

// ----- 1 -----

static void table(void) {
    const struct qstep *s, *next;
    int q, n, i, rows, last;

    for (q = 0; q < MAXQUEST; q++) {
        for (n = rows = last = 0; (s = qstep_row(n)); n++) {
            if (s->qnr != q) continue;
            rows++;
            next = qstep_row(n + 1);
            last = !s->ready && !s->driver && !s->item && !s->noitem && !s->area && !s->holy;
            check(!last || !next || next->qnr != q, "quest %d: rows after the one that always fits", q);
            check(s->text && strlen(s->text) >= 15 && strlen(s->text) <= 140, "quest %d: text '%s'", q, s->text ? s->text : "");
            check(s->text[strlen(s->text) - 1] == '.', "quest %d: '%s' is no sentence", q, s->text);
            check(s->place[0].area || s->place[0].person || riddle(s), "quest %d: '%s' has no place", q, s->text);
            for (i = 0; i < QPLACES; i++) check(!(s->place[i].flags & QP_ENTRY) || s->place[i + 1].area || i, "quest %d: only the way in", q);
        }
        check(!rows || last, "quest %d: no step fits always", q);
        check(!rows == !given(q), "quest %d: %d steps, but %sgiven", q, rows, given(q) ? "" : "not ");
    }
}

// ----- 2 -----

static void every_state(void) {
    static unsigned char seen[400];
    static int drivers[200], ids[200];
    const struct qstep *s;
    const struct dlg_quest *q;
    struct qobjective o;
    int n, i, nd = 0, ni = 0, qnr, a = 0, b, *state, rows = 0, steps = 0, in, holy;

    for (n = 0; (s = qstep_row(n)); n++) { // whatever a condition asks for
        rows++;
        if (s->driver) drivers[nd++] = s->driver;
        if (s->item) ids[ni++] = s->item;
        if (s->noitem) ids[ni++] = s->noitem;
    }
    for (qnr = 0; qnr < MAXQUEST; qnr++) {
        q = dlg_quest_nr(qnr);
        if (!given(qnr)) continue;
        for (n = 0; n < 30000; n++) {
            fresh(PC);
            set_open(PC, qnr, QF_OPEN);
            areaID = RANDOM(2) ? 36 : 1;
            first_kill = RANDOM(2);
            if (q) *dlg_state(PC, q->driver) = a = RANDOM(q->last + 2);
            for (i = b = 0; i < nd; i++) {
                if ((state = dlg_state(PC, drivers[i])) && (!q || state != dlg_state(PC, q->driver))) *state = RANDOM(31);
            }
            for (i = 0; i < ni && b < 8; i++) {
                if (!RANDOM(ni / 4)) b++, carry(PC, ids[i]);
            }
            if (q && q->item && !RANDOM(3)) carry(PC, q->item);
            if (!RANDOM(3)) {
                struct arkhata_ppd *ark = set_data(PC, DRD_ARKHATA_PPD, sizeof(struct arkhata_ppd));
                struct staffer_ppd *staff = set_data(PC, DRD_STAFFER_PPD, sizeof(struct staffer_ppd));
                struct twocity_ppd *two = set_data(PC, DRD_TWOCITY_PPD, sizeof(struct twocity_ppd));
                struct caligar_ppd *cal = set_data(PC, DRD_CALIGAR_PPD, sizeof(struct caligar_ppd));
                struct area3_ppd *a3 = set_data(PC, DRD_AREA3_PPD, sizeof(struct area3_ppd));
                ark->letter_bits = RANDOM(8) * 2;
                ark->clerk_bits = RANDOM(8);
                ark->rammy_state = RANDOM(20);
                staff->smugglecom_bits = 15;
                staff->countbran_bits = RANDOM(8);
                two->thief_killed[1] = 2;
                cal->watch_flag = RANDOM(8);
                a3->kelly_found1 = a3->kelly_found2 = 1;
                a3->kelly_found3 = RANDOM(2);
            }
            if (qnr == 56) carry(PC, IID_CALIGAROBELISK1), carry(PC, IID_CALIGAROBELISK2), RANDOM(2) ? carry(PC, IID_CALIGAROBELISK3) : (void)0;
            if (qnr == 57 && RANDOM(2)) carry(PC, IID_CALIGARKEYP1), carry(PC, IID_CALIGARKEYP2), carry(PC, IID_CALIGARKEYP3);
            if (qnr == 58 && RANDOM(2)) carry(PC, IID_CALIGARDUNGEONKEY);
            if (qnr == 69) ((struct arkhata_ppd *)set_data(PC, DRD_ARKHATA_PPD, sizeof(struct arkhata_ppd)))->monk_bits = RANDOM(8);
            if ((qnr == 21 || qnr == 24) && (holy = RANDOM(5) * 12)) {
                carry(PC, IID_HARDKILL);
                in = has_item(PC, IID_HARDKILL);
                it[in].drdata[37] = holy;
            }

            check(qstep_now(PC, qnr, &o), "quest %d has no step in state %d", qnr, a);
            steps++;
            for (i = 0; (s = qstep_row(i)) && (s->qnr != qnr || s->text != o.text); i++);
            check(s != NULL, "quest %d: a step of its own", qnr);
            if (!s) continue;
            seen[i] = 1;
            check(o.places || riddle(s), "quest %d, state %d: '%s' without a place", qnr, a, o.text);
            for (i = 0; i < o.places; i++) check(o.place[i].area > 0 && o.place[i].x > 0 && o.place[i].y > 0, "quest %d: place %d of '%s'", qnr, i, o.text);
            check(!s->count || o.need >= 0, "quest %d: %d of %d", qnr, o.have, o.need);
            check(s->count || (!o.have && !o.need), "quest %d: '%s' counts", qnr, o.text);
        }
    }
    for (n = 0; n < rows; n++) check(seen[n], "quest %d: '%s' never comes up", qstep_row(n)->qnr, qstep_row(n)->text);
    printf("%d rows, %d situations\n", rows, steps);

    fresh(PC);
    check(!qstep_now(PC, 0, &o), "a quest that isn't open has a step");
    set_open(PC, 0, QF_DONE);
    check(!qstep_now(PC, 0, &o), "a quest that is done has a step");
}

// ----- 3 -----

static void step(int qnr, int ready, int have, int need, int area, int x, int y, char *word) {
    struct qobjective o;

    check(qstep_now(PC, qnr, &o), "quest %d has no step", qnr);
    check(o.ready == ready && o.have == have && o.need == need, "quest %d, '%s': ready %d, %d of %d", qnr, o.text, o.ready, o.have, o.need);
    check(strstr(o.text, word) != NULL, "quest %d: '%s' instead of %s", qnr, o.text, word);
    check(o.places && o.place[0].area == area && o.place[0].x == x && o.place[0].y == y, "quest %d, '%s': at %d: %d,%d", qnr, o.text, o.place[0].area, o.place[0].x, o.place[0].y);
}

static void from_start_to_end(void) {
    struct area3_ppd *a3;
    struct staffer_ppd *staff;
    struct twocity_ppd *two;
    struct caligar_ppd *cal;
    struct vault_ppd *vault;
    struct qobjective o;

    fresh(PC);
    areaID = 1;
    set_open(PC, 0, QF_OPEN);
    *dlg_state(PC, CDR_JAMES) = 3;
    step(0, 0, 0, 0, 1, 100, 129, "ask how she is");
    *dlg_state(PC, CDR_LYDIA) = 4;
    step(0, 0, 0, 0, 1, 82, 156, "thieves");
    carry(PC, IID_AREA1_WOODPOTION);
    step(0, 1, 0, 0, 1, 100, 129, "Bring the potion");
    carry(PC, 0);
    step(0, 0, 0, 0, 1, 82, 156, "thieves");

    a3 = set_data(PC, DRD_AREA3_PPD, sizeof(struct area3_ppd));
    set_open(PC, 14, QF_OPEN);
    a3->kelly_state = 9;
    step(14, 0, 0, 3, 3, 222, 214, "Find the shrines");
    a3->kelly_found2 = 1;
    step(14, 0, 1, 3, 3, 222, 214, "Find the shrines");
    a3->kelly_found1 = a3->kelly_found3 = a3->kelly_found_cnt = 1;
    step(14, 1, 3, 3, 3, 165, 207, "Report");

    set_open(PC, 22, QF_OPEN);
    a3->imp_state = 2;
    a3->imp_kills = 7;
    step(22, 0, 7, 21, 16, 235, 22, "Kill bears");

    set_open(PC, 23, QF_OPEN);
    a3->william_state = 6;
    carry(PC, IID_AREA16_MANTIS);
    step(23, 1, 0, 0, 16, 182, 125, "William");
    hour = 23;
    step(23, 1, 0, 0, 16, 176, 120, "William");
    hour = 12;

    set_open(PC, 21, QF_OPEN); // the holy weapon counts its circles itself
    a3->clara_state = 9;
    step(21, 0, 0, 0, 15, 238, 14, "north-east");
    ch[PC].item[WN_RHAND] = 60;
    it[60].ID = IID_HARDKILL;
    it[60].drdata[36] = 5;
    it[60].drdata[37] = 24;
    step(21, 0, 2, 3, 15, 120, 125, "stone circles");
    it[60].drdata[37] = 36;
    step(21, 0, 0, 0, 15, 232, 63, "Show");
    a3->clara_state = 13;
    step(21, 0, 0, 0, 15, 110, 30, "Slay");

    two = set_data(PC, DRD_TWOCITY_PPD, sizeof(struct twocity_ppd));
    set_open(PC, 25, QF_OPEN);
    two->thief_state = 9;
    two->thief_killed[0] = 3;
    two->thief_killed[5] = 4;
    step(25, 0, 7, 0, 17, 140, 35, "robbers"); // as many as he likes

    staff = set_data(PC, DRD_STAFFER_PPD, sizeof(struct staffer_ppd));
    set_open(PC, 40, QF_OPEN);
    check(qstep_now(PC, 40, &o) && o.places == 3 && o.need == 3 && !o.have, "three thief mages: %d places", o.places);
    staff->countbran_bits = 1;
    carry(PC, IID_STAFF_DAUGHTERJEWEL);
    check(qstep_now(PC, 40, &o) && o.places == 1 && o.have == 2 && o.place[0].y == 130, "one thief mage is left: %d places, %d jewels", o.places, o.have);

    cal = set_data(PC, DRD_CALIGAR_PPD, sizeof(struct caligar_ppd));
    set_open(PC, 55, QF_OPEN);
    cal->glori_state = 5;
    cal->watch_flag = 1 | 2;
    step(55, 0, 2, 3, 36, 150, 123, "training");

    vault = set_data(PC, DRD_VAULT_PPD, sizeof(struct vault_ppd)); // three quests in one another
    set_open(PC, 61, QF_OPEN);
    vault->carlos_state = 4;
    carry(PC, 0);
    step(61, 0, 0, 0, 26, 67, 225, "Talk to Rouven");
    set_open(PC, 62, QF_OPEN);
    vault->rouven_state = 5;
    step(61, 0, 0, 0, 26, 60, 146, "drove the guards mad");
    step(62, 0, 0, 0, 26, 60, 146, "armory");
    vault->rouven_state = 6;
    step(62, 1, 0, 0, 26, 67, 225, "burning skulls");
    set_open(PC, 63, QF_OPEN);
    vault->rouven_state = 10;
    step(63, 0, 0, 0, 26, 98, 170, "archives");
    step(61, 0, 0, 0, 26, 98, 170, "find the journal");
    carry(PC, IID_VAULT_JOURNAL);
    step(61, 0, 0, 0, 26, 67, 225, "Hear what Rouven");
    step(63, 1, 0, 0, 26, 67, 225, "Bring the journal");
    vault->rouven_state = 13;
    step(61, 0, 0, 0, 26, 67, 225, "another key");
    carry(PC, IID_VAULT_KEY1);
    step(61, 0, 0, 0, 26, 67, 176, "officer");
    ch[PC].item[40] = 61;
    it[61].ID = IID_VAULT_KEY2;
    step(61, 0, 0, 0, 26, 62, 188, "scroll");
    ch[PC].item[40] = 0;
    carry(PC, IID_VAULT_RITUAL);
    step(61, 1, 0, 0, 3, 131, 172, "Carlos");
}

// ----- 4 -----

static int count_kind(int kind) {
    int n, cnt = 0;

    for (n = 0; n < gots; n++) cnt += got[n][0] == kind;
    return cnt;
}

static void second(void) {
    int n;

    gots = 0;
    for (n = 0; n < TICKS; n++) {
        ticker++;
        questtrack_tick(1);
    }
}

static void messages(void) {
    unsigned char *m;
    int n, places, texts;

    areaID = 1;
    fresh(PC);
    fresh(PC2);
    ch[PC].ID = 4711;
    ch[PC2].ID = 4712;
    ch[PC].x = 126;
    ch[PC].y = 179;
    map = calloc(MAXMAP * MAXMAP, sizeof(struct map));
    for (n = 1; n < 3; n++) {
        player[n] = pl + n;
        pl[n].cn = n;
        pl[n].state = ST_NORMAL;
    }

    set_open(PC, 0, QF_OPEN);
    second();
    check(!gots, "%d messages to a client that never asked", gots);
    questtrack_receive(1, (unsigned char[]){QC_WAY, 255}, 2);
    questtrack_receive(1, (unsigned char[]){QC_HIDE, 0, 1}, 3);
    second();
    check(!gots, "nor by asking for something else");

    questtrack_receive(1, (unsigned char[]){QC_SUBSCRIBE, 1}, 2);
    second();
    check(gots == 2 && got[0][0] == QS_START && got[0][1] == 0 && got[1][0] == QS_QUEST, "start and one quest: %d", gots);
    m = got[1];
    check(m[1] == 0 && m[2] == QSF_KNOWN && !m[3] && !m[5] && m[7] == 1 && m[8] == 2, "quest %d, flags %d, level %d-%d", m[1], m[2], m[7], m[8]);
    for (n = 14, texts = 0; texts < 3; texts++) n += 1 + m[n]; // name, giver, text
    places = m[n++];
    check(places == 1 && m[n] == 1 && !m[n + 1] && m[n + 2] == 100 && m[n + 4] == 129 && !m[n + 6], "at Lydia's: %d places", places);
    check(n + 8 + m[n + 7] == got_len[1], "%d bytes, read %d", got_len[1], n + 8 + m[n + 7]);
    second();
    check(!gots, "the same again: %d", gots);

    *dlg_state(PC, CDR_LYDIA) = 4;
    set_open(PC, 1, QF_OPEN);
    second();
    check(gots == 2 && count_kind(QS_QUEST) == 2 && !(got[1][2] & QSF_KNOWN) && got[1][1] == 1, "a step further, and a new quest: %d", gots);

    questtrack_receive(1, (unsigned char[]){QC_HIDE, 1, 1}, 3);
    questtrack_receive(1, (unsigned char[]){QC_HIDE, 2, 1}, 3); // not open
    questtrack_receive(1, (unsigned char[]){QC_HIDE, 200, 1}, 3);
    questtrack_receive(1, (unsigned char[]){QC_GUIDE, 1}, 2);
    second();
    check(gots == 1 && got[0][1] == 1 && got[0][2] == QSF_HIDDEN, "hidden: %d", gots);

    questtrack_receive(1, (unsigned char[]){QC_SUBSCRIBE, 1}, 2); // the next area
    second();
    check(gots == 3 && got[0][1] == 1 && got[2][2] == (QSF_HIDDEN | QSF_KNOWN), "the guide and the hidden quest are remembered: %d", gots);

    // an open field: the thieves are nearer than Lydia's tower is far
    for (n = 0; n < 5; n++) questtrack_receive(1, (unsigned char[]){QC_WAY, 255}, 2);
    second();
    m = got[0];
    check(gots == 1 && m[0] == QS_WAY && m[1] == 0 && m[2] == 0 && m[3] == 1 && m[8] == 0 && m[17] == 1, "one way in a second: %d, answer %d, quest %d, kind %d, %d corners", gots, m[1], m[2], m[8], m[17]);
    questtrack_receive(1, (unsigned char[]){QC_WAY, 1}, 2); // he asks for the hidden one by its number
    second();
    check(gots == 1 && got[0][2] == 1, "to the quest he chose: %d", got[0][2]);

    party = 7;
    set_open(PC2, 1, QF_OPEN);
    carry(PC2, IID_AREA1_SKELSKULL);
    second();
    check(gots == 1 && got[0][0] == QS_PARTY && got[0][1] == 1 && got[0][2] == 1 && *(unsigned int *)(got[0] + 3) == 4712 && got[0][7] == QSF_READY, "the friend has his skull: %d", gots);
    party = 0;
    second();
    check(gots == 1 && got[0][0] == QS_PARTY && !got[0][2], "the party is over: %d", gots);

    set_open(PC, 1, QF_DONE);
    second();
    check(gots == 1 && got[0][0] == QS_GONE && got[0][1] == 1 && got[0][2] == 1, "done: %d", gots);
    set_open(PC, 1, QF_OPEN);
    second();
    check(gots == 1 && got[0][2] == 0, "opened again it isn't hidden: %d", got[0][2]);

    ch[PC].ID = 9; // somebody else on the same number
    second();
    check(!gots, "another character gets nothing unasked");
}

int main(void) {
    table();
    every_state();
    from_start_to_end();
    messages();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
