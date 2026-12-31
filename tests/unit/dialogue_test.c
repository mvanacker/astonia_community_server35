/*
 * Unit test for the dialogue window and the quest markers (src/dialogue.c,
 * src/dialogue_table.c). The NPC drivers, the quest log and the message queues
 * are the real ones; the world around them is stubbed. Built twice, with
 * cameron.c or with aston.c (-DASTON), because both define driver().
 *
 * 1. For every NPC in every state, with and without the item, with the quest
 *    log empty, open or done, and with the conditions met or not: the marker has
 *    to say what the driver then really does.
 * 2. Whole quests through the window, as a client would play them.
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
#include "econ.h"
#include "drdata.h"
#include "drvlib.h"
#include "notify.h"
#include "libload.h"
#include "log.h"
#include "talk.h"
#include "item_id.h"
#include "cameron.h"
#include "aston.h"
#include "misc2_ppd.h"
#include "questlog.h"
#include "ext.h"
#include "skill.h"
#include "respec.h"
#include "gearsmith.h"
#include "dialogue.h"

// server.h hides these behind its own allocator; the test may use them
#undef calloc
#undef malloc
#undef free
#undef realloc

#define CHARS 32
#define ITEMS 512
#define PC 1 // the player
#define PC2 2 // another one
#define NPC 10

static int fails, checks;

static void check(int cond, const char *format, ...) {
    va_list args;

    checks++;
    if (cond) return;
    fails++;
    printf("FAIL ");
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
}

// ----- the world -----

struct character *ch;
struct item *it;
struct player **player;
int ticker = 100000, realtime = 1000000, maxchars = CHARS, maxitem = ITEMS, mem_usage, areaID, yday, hour = 12;

static int items;
static char spoken[20000]; // what was said aloud
static int gold_paid, exp_paid;
static int first_kill;
static int distance = 3;

int ch_driver(int nr, int cn, int ret, int lastact);

int char_driver(int nr, int type, int cn, int ret, int lastact) {
    return ch_driver(nr, cn, ret, lastact);
}

void *xmalloc(int size, int ID) {
    return calloc(1, size);
}
void *xcalloc(int size, int ID) {
    return calloc(1, size);
}
void *xstrdup(char *ptr, int ID) {
    return strcpy(calloc(1, strlen(ptr) + 1), ptr);
}
void *xrealloc(void *ptr, int size, int ID) {
    return realloc(ptr, size);
}
void xfree(void *ptr) {
    free(ptr);
}
unsigned long long prof_start(int task) {
    return 0;
}
void prof_stop(int task, unsigned long long cycle) {
}
void elog(char *format, ...) {
    va_list args;

    fails++;
    printf("FAIL elog: ");
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
}
void btrace(char *msg) {
}
int dlog(int cn, int in, char *format, ...) {
    return 0;
}
void charlog(int cn, char *format, ...) {
}

static int line(int cn, char *format, va_list args) {
    char buf[1024];
    int len = vsnprintf(buf, sizeof(buf), format, args);

    if (dlg_capture(cn, buf)) return len;
    strcat(spoken, buf);
    strcat(spoken, "\n");
    return len;
}
#define TALK(name)                                                                                                                         \
    int name(int cn, char *format, ...) {                                                                                                  \
        va_list args;                                                                                                                      \
        int len;                                                                                                                           \
        va_start(args, format);                                                                                                            \
        len = line(cn, format, args);                                                                                                      \
        va_end(args);                                                                                                                      \
        return len;                                                                                                                        \
    }
TALK(say)
TALK(quiet_say)
TALK(murmur)
TALK(whisper)
TALK(emote)
TALK(shout)
TALK(holler)

int log_char(int cn, int type, int dat1, char *format, ...) {
    va_list args;
    char buf[1024];

    va_start(args, format);
    vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    if (type == LOG_SYSTEM) dlg_note(cn, buf);
    return 1;
}

int char_dist(int cn, int co) {
    return distance;
}
int char_see_char(int cn, int co) {
    return distance < 30;
}
int can_carry(int cn, int in, int quiet) {
    return 1;
}
int has_item(int cn, int ID) {
    int n, in;

    for (n = 0; n < INVENTORYSIZE; n++)
        if ((in = ch[cn].item[n]) && it[in].ID == ID) return in;
    if ((in = ch[cn].citem) && it[in].ID == ID) return in;
    return 0;
}
static int new_item(int ID) {
    items++;
    if (items == ITEMS) items = 1;
    bzero(it + items, sizeof(struct item));
    it[items].flags = IF_USED;
    it[items].ID = ID;
    strcpy(it[items].name, "Thing");
    return items;
}
int create_item(char *name) {
    int in = new_item(0);

    snprintf(it[in].name, sizeof(it[in].name), "%s", name);
    return in;
}
void econ_gold(int cn, enum econ_source src, int amount) {
}
int create_reward_item(int cn, int amount, enum econ_source src) {
    int in = new_item(0);

    gold_paid += amount;
    it[in].flags |= IF_MONEY;
    return in;
}
void destroy_item(int in) {
    it[in].flags = 0;
}
int give_char_item(int cn, int in) {
    int n;

    if (it[in].flags & IF_MONEY) return 1;
    for (n = 30; n < INVENTORYSIZE; n++) {
        if (!ch[cn].item[n]) {
            ch[cn].item[n] = in;
            it[in].carried = cn;
            return 1;
        }
    }
    return 0;
}
int give_exp(int cn, int val) {
    exp_paid += val;
    return 1;
}
int level_value(int level) {
    return 1000000;
}
int take_money(int cn, int val) {
    if (ch[cn].gold < val) return 0;
    ch[cn].gold -= val;
    return 1;
}
void stats_update(int cn, int onl, int gold) {
}
void give_military_pts(int cn, int co, int pts, int exps) {
}
int get_army_rank_int(int cn) {
    return 1;
}
int set_army_rank(int cn, int rank) {
    return 1;
}
char *get_army_rank_string(int cn) {
    return "Private";
}
int check_first_kill(int cn, int nr) {
    return first_kill;
}
void sendquestlog(int cn, int nr) {
}
void server_chat(int channel, char *text) { // quest items in graves
}
void set_sector(int x, int y) {
}
int turn(int cn, int dir) {
    return 1;
}
int offset2dx(int fx, int fy, int tx, int ty) {
    return 1;
}
int do_idle(int cn, int dur) {
    ch[cn].action = 0;
    ch[cn].duration = dur;
    return 1;
}
int secure_move_driver(int cn, int tx, int ty, int dir, int ret, int lastact) {
    return 0;
}
int may_add_spell(int cn, int driver) {
    return 0;
}
int do_bless(int cn, int co) {
    return 0;
}
int getfirst_char_sector(int x, int y) {
    return 0;
}
void update_char(int cn) {
}
int getfirst_char(void) {
    return NPC;
}
int getnext_char(int cn) {
    return 0;
}

// ----- the client -----

static unsigned char last[2][16384]; // newest EXT_SV_DIALOG per player
static int last_len[2], pages[2], markers_sent, marker, marker_flags;

int ext_send(int nr, int sub, const void *data, int len) {
    if (sub == EXT_SV_DIALOG) {
        memcpy(last[nr - 1], data, len);
        last_len[nr - 1] = len;
        pages[nr - 1]++;
    }
    if (sub == EXT_SV_MARKER) {
        markers_sent++;
        check(len == 4 && *(unsigned short *)data == NPC, "marker message for %d", *(unsigned short *)data);
        marker = ((unsigned char *)data)[2];
        marker_flags = ((unsigned char *)data)[3];
    }
    return 1;
}

struct page {
    int kind, page, reason, quests, choices;
    unsigned int id;
    char text[8192];
    struct {
        int qnr, state, minlevel, maxlevel, exp, money, have, need;
        char title[256], goal[256], reward[256];
    } quest;
    struct {
        int nr, type;
        char label[256];
    } choice[8];
};

static unsigned int get(unsigned char **ptr, int bytes) {
    unsigned int val = 0;
    int n;

    for (n = 0; n < bytes; n++) val |= *(*ptr)++ << (8 * n);
    return val;
}
static void get_text(unsigned char **ptr, char *dst, int lenbytes) {
    int len = get(ptr, lenbytes);

    memcpy(dst, *ptr, len);
    dst[len] = 0;
    *ptr += len;
}

static struct page *parse(int nr) {
    static struct page p;
    unsigned char *ptr = last[nr - 1];
    int n;

    bzero(&p, sizeof(p));
    if (!last_len[nr - 1]) return &p;
    p.kind = get(&ptr, 1);
    p.id = get(&ptr, 4);
    if (p.kind == 2) {
        p.reason = get(&ptr, 1);
    } else {
        p.page = get(&ptr, 2);
        check(get(&ptr, 2) == NPC, "page from the wrong character");
        get_text(&ptr, p.text, 2);
        p.quests = get(&ptr, 1);
        if (p.quests) {
            p.quest.qnr = get(&ptr, 1);
            p.quest.state = get(&ptr, 1);
            p.quest.minlevel = get(&ptr, 1);
            p.quest.maxlevel = get(&ptr, 1);
            p.quest.exp = get(&ptr, 4);
            p.quest.money = get(&ptr, 4);
            p.quest.have = get(&ptr, 1);
            p.quest.need = get(&ptr, 1);
            get_text(&ptr, p.quest.title, 1);
            get_text(&ptr, p.quest.goal, 1);
            get_text(&ptr, p.quest.reward, 1);
        }
        p.choices = get(&ptr, 1);
        for (n = 0; n < p.choices; n++) {
            p.choice[n].nr = get(&ptr, 1);
            p.choice[n].type = get(&ptr, 1);
            get_text(&ptr, p.choice[n].label, 1);
        }
        check(p.choices >= 1 && p.choices <= DLG_MAX_CHOICES, "%d choices", p.choices);
        check(!strchr(p.text, 176), "colour codes in the text");
    }
    check(ptr == last[nr - 1] + last_len[nr - 1], "message length %d, parsed %d", last_len[nr - 1], (int)(ptr - last[nr - 1]));
    return &p;
}

static void tick(int nr) {
    ticker += 10;
    dialogue_tick(nr);
}

static struct page *open_npc(int nr) {
    unsigned char buf[3] = {1, NPC, 0};

    pages[nr - 1] = last_len[nr - 1] = 0;
    spoken[0] = 0;
    dialogue_receive(nr, buf, 3);
    tick(nr);
    return parse(nr);
}

static struct page *choose_nr(int nr, int n) {
    struct page *p = parse(nr);
    unsigned char buf[8] = {2};

    memcpy(buf + 1, &p->id, 4);
    buf[5] = p->page & 255;
    buf[6] = p->page >> 8;
    buf[7] = n;
    spoken[0] = 0;
    dialogue_receive(nr, buf, 8);
    tick(nr);
    return parse(nr);
}

// index of the first choice whose label contains the text, -1: none
static int find_choice(struct page *p, char *label) {
    int n;

    for (n = 0; n < p->choices; n++) {
        if (strstr(p->choice[n].label, label)) return n;
    }
    return -1;
}

static struct page *choose_label(int nr, char *label) {
    struct page *p = parse(nr);
    int n = find_choice(p, label), m;

    check(n >= 0, "no choice \"%s\"", label);
    if (n < 0) {
        printf("  kind %d reason %d text: %s\n", p->kind, p->reason, p->text);
        for (m = 0; m < p->choices; m++) printf("  choice: %s\n", p->choice[m].label);
        return p;
    }
    return choose_nr(nr, n);
}

// ----- setting up -----

static struct quest *quest_of(int cn) {
    return set_data(cn, DRD_QUESTLOG_PPD, sizeof(struct quest) * MAXQUEST);
}
static struct area1_ppd *area1(int cn) {
    return set_data(cn, DRD_AREA1_PPD, sizeof(struct area1_ppd));
}
static struct area3_ppd *area3(int cn) {
    return set_data(cn, DRD_AREA3_PPD, sizeof(struct area3_ppd));
}

static void reset_char(int cn) {
    struct data *dat, *next;

    for (dat = ch[cn].dat; dat; dat = next) {
        next = dat->next;
        free(dat->data);
        free(dat);
    }
    purge_messages(cn);
    bzero(ch + cn, sizeof(struct character));
    ch[cn].flags = CF_USED;
    ch[cn].serial = cn;
    ch[cn].hp = 1000;
}

static void setup(int driver) {
    static unsigned char subscribe[2] = {0, 3};
    int n;

    reset_char(NPC);
    strcpy(ch[NPC].name, "Npc");
    ch[NPC].driver = driver;
    if (driver == CDR_JAMES) ch[NPC].flags |= CF_NOGIVE;
    for (n = PC; n <= PC2; n++) {
        reset_char(n);
        ch[n].flags |= CF_PLAYER | CF_WARRIOR;
        ch[n].level = 60;
        ch[n].item[31] = new_item(1); // a backpack that isn't empty
        strcpy(ch[n].name, n == PC ? "Hero" : "Other");
        ch[n].player = n;
        player[n]->state = ST_NORMAL;
        player[n]->cn = n;
        dialogue_receive(n, subscribe, 2);
        last_len[n - 1] = 0;
    }
    gold_paid = exp_paid = first_kill = 0;
    distance = 3;
    spoken[0] = 0;
    ticker += TICKS * 100;
    realtime += 1000;
}

static void give(int cn, int ID) {
    give_char_item(cn, new_item(ID));
}

// ----- playing without a window: seen and heard as ever -----

static void run_npc(int patience) {
    ticker += patience;
    ch[NPC].duration = ch[NPC].step = ch[NPC].action = 0;
    ch_driver(ch[NPC].driver, NPC, 1, 0);
    purge_messages(NPC);
}

static void meet(int cn) {
    int n;

    for (n = 0; n < 30; n++) {
        notify_char(NPC, NT_CHAR, cn, 0, 0);
        run_npc(TICKS * 11);
    }
}

static void hear(int cn, char *word) {
    char buf[256];

    sprintf(buf, "%s says: \"%s\"", ch[cn].name, word);
    notify_char(NPC, NT_TEXT, LOG_TALK, (int)xstrdup(buf, 0), cn);
    run_npc(TICKS * 11);
}

static void hand(int cn, int ID) {
    int n, in = 0;

    for (n = 30; n < INVENTORYSIZE; n++) {
        if ((in = ch[cn].item[n]) && it[in].ID == ID) break;
    }
    if (n == INVENTORYSIZE) return;
    ch[cn].item[n] = 0;
    ch[NPC].citem = in;
    notify_char(NPC, NT_GIVE, cn, in, 0);
    run_npc(TICKS * 11);
}

// ----- 1. markers against the drivers -----

static int npcs[] = {
#ifdef ASTON
    CDR_SEYMOUR, CDR_KELLY, CDR_ASTRO2, CDR_THOMAS, CDR_SIRJONES, CDR_CARLOS,
#else
    CDR_GWENDYLON, CDR_YOAKIN, CDR_TERION, CDR_JAMES, CDR_NOOK, CDR_LYDIA, CDR_RESKIN, CDR_GUIWYNN, CDR_LOGAIN,
#endif
};

#define MAXSTATE 26

// variant bits
#define V_MET 1 // conditions of other quests are met
#define V_ITEM 2 // carries the item(s)
#define V_DONE 4 // the quests this NPC gives were all done before
#define V_READY 8 // kills, shrines, Clara
#define V_LOW 16 // low level
#define V_COUNT 32

static int sweep_nr, sweep_value; // one condition at every value, see test_conditions()

static void prepare(int driver, int state, int variant) {
    struct area1_ppd *a1;
    struct area3_ppd *a3;
    const struct dlg_quest *q;
    struct quest *quest;
    int n;

    setup(driver);
    a1 = area1(PC);
    a3 = area3(PC);
    quest = quest_of(PC);
    ch[PC].level = variant & V_LOW ? 1 : 60;

    if (variant & V_MET) {
        a1->gwendy_state = 17;
        a1->terion_state = 9;
        a1->guiwynn_state = 11;
        a1->logain_state = 9;
        a3->seymour_state = 17;
    }
    if (variant & V_READY) {
        first_kill = 1;
        a3->clara_state = 5;
        a3->kelly_found1 = a3->kelly_found2 = 1;
    }
    switch (sweep_nr) {
    case 1:
        a1->gwendy_state = sweep_value;
        break;
    case 2:
        a1->terion_state = sweep_value;
        break;
    case 3:
        a1->guiwynn_state = sweep_value;
        break;
    case 4:
        a1->logain_state = sweep_value;
        break;
    case 5:
        a1->lydia_state = sweep_value;
        break;
    case 6:
        a3->seymour_state = sweep_value;
        break;
    case 7:
        a3->clara_state = sweep_value;
        break;
    case 8:
        a3->kelly_found1 = sweep_value & 1;
        a3->kelly_found2 = !!(sweep_value & 2);
        a3->kelly_found3 = !!(sweep_value & 4);
        a3->kelly_found_cnt = min(3, sweep_value / 8);
        break;
    case 9:
        ch[PC].level = sweep_value * 3 + 1; // passes 18, 21 and 55 and what follows them
        break;
    }
    *dlg_state(PC, driver) = state;

    for (n = 0; (q = dlg_quest_row(driver, n)); n++) {
        if (state > q->last || (variant & V_DONE)) {
            quest[q->qnr].done = 1;
            quest[q->qnr].flags = QF_DONE;
        }
        if (state > q->open && state <= q->last) { // being told, or waiting; also when done again
            quest[q->qnr].flags = QF_OPEN;
        }
        if ((variant & V_ITEM) && q->item) give(PC, q->item);
    }
    if (driver == CDR_THOMAS) quest[18].flags = quest[18].done = 0;
}

static void check_marker(int driver, int state, int variant) {
    const struct dlg_quest *q, *cur;
    struct quest before[MAXQUEST], *quest;
    int mark, flags, n, state2, opened = 0, finished = 0, minlevel, maxlevel, found, cur_done = 0;
    char name[120];

    sprintf(name, "driver %d state %d variant %d sweep %d:%d", driver, state, variant, sweep_nr, sweep_value);
    prepare(driver, state, variant);
    quest = quest_of(PC);
    memcpy(before, quest, sizeof(before));
    mark = dlg_marker(PC, NPC, &flags);
    cur = dlg_current(PC, driver);

    // what looking changes: nothing
    check(*dlg_state(PC, driver) == state && !memcmp(before, quest, sizeof(before)), "%s: asking for the marker changed something", name);

    found = area3(PC)->kelly_found_cnt;
    if (driver == CDR_SIRJONES && (state == 5 || state == 7)) hear(PC, "aye"); // he asked and waits for the answer
    meet(PC);
    state2 = *dlg_state(PC, driver);
    for (n = 0; (q = dlg_quest_row(driver, n)); n++) {
        if (quest[q->qnr].flags == QF_OPEN && before[q->qnr].flags != QF_OPEN) opened = 1;
        if (quest[q->qnr].done > before[q->qnr].done) finished = 1;
        if (cur == q && quest[q->qnr].done > before[q->qnr].done) cur_done = 1;
    }
    if (driver == CDR_KELLY && area3(PC)->kelly_found_cnt > found) finished = cur_done = 1;
    if (driver == CDR_SIRJONES && state >= 10 && state <= 11 && state2 >= 12) cur_done = 1; // paid by talking, the kill closed the quest

    switch (mark) {
    case DLG_MARK_QUEST:
        check(cur != NULL, "%s: quest marker without a quest", name);
        if (!cur) break;
        check(state2 > state, "%s: quest marker, but the NPC has nothing to say", name);
        check(!finished, "%s: quest marker, but talking finishes the quest", name);
        check(driver == CDR_THOMAS || quest[cur->qnr].flags == QF_OPEN, "%s: quest marker, but quest %d isn't open after talking", name, cur->qnr);
        questlog_levels(cur->qnr, &minlevel, &maxlevel);
        check(!!(flags & DLG_MARKF_LEVEL) == (ch[PC].level < minlevel), "%s: level flag", name);
        break;
    case DLG_MARK_HANDIN:
        check(cur != NULL, "%s: hand-in marker without a quest", name);
        if (!cur) break;
        if (cur->item) {
            hand(PC, cur->item);
            check(quest[cur->qnr].done > before[cur->qnr].done, "%s: hand-in marker, but quest %d isn't done after giving the item", name, cur->qnr);
        } else check(cur_done, "%s: hand-in marker, but talking doesn't finish quest %d", name, cur->qnr);
        break;
    case DLG_MARK_WAITING:
        check(cur != NULL, "%s: waiting marker without a quest", name);
        if (!cur) break;
        check(quest[cur->qnr].flags == QF_OPEN, "%s: waiting marker, but quest %d isn't open", name, cur->qnr);
        check(!opened && !finished, "%s: waiting marker, but there is news", name);
        check(!(variant & V_ITEM) || !cur->item, "%s: waiting marker with the item at hand", name);
        break;
    default:
        check(!opened, "%s: marker %d, but the NPC starts a quest", name, mark);
        check(!finished, "%s: marker %d, but talking finishes a quest", name, mark);
        for (n = 0; (q = dlg_quest_row(driver, n)); n++) { // no item either
            struct quest was = quest[q->qnr];

            if (!q->item || !(variant & V_ITEM)) continue;
            hand(PC, q->item);
            check(quest[q->qnr].done == was.done, "%s: marker %d, but the item finishes quest %d", name, mark, q->qnr);
        }
        break;
    }
    if (mark != DLG_MARK_QUEST) check(!flags, "%s: marker %d with flags", name, mark);
}

static void test_markers(void) {
    int n, state, variant;

    for (n = 0; n < (int)(sizeof(npcs) / sizeof(npcs[0])); n++) {
        for (state = 0; state <= MAXSTATE; state++) {
            for (variant = 0; variant < V_COUNT; variant++) check_marker(npcs[n], state, variant);
        }
    }
}

// the thresholds: each condition alone at every value, the others met
static void test_conditions(void) {
    int n, state, item;

    for (sweep_nr = 1; sweep_nr <= 9; sweep_nr++) {
        for (sweep_value = 0; sweep_value < 32; sweep_value++) {
            for (n = 0; n < (int)(sizeof(npcs) / sizeof(npcs[0])); n++) {
                for (state = 0; state <= MAXSTATE; state++) {
                    for (item = 0; item <= V_ITEM; item += V_ITEM) check_marker(npcs[n], state, V_MET | item);
                }
            }
        }
    }
    sweep_nr = 0;
}

// every state opens a page, and no page costs progress
static void test_pages(void) {
    int n, state, variant, now;
    struct page *p;

    for (n = 0; n < (int)(sizeof(npcs) / sizeof(npcs[0])); n++) {
        for (state = 0; state <= MAXSTATE; state++) {
            for (variant = 0; variant < V_COUNT; variant++) {
                prepare(npcs[n], state, variant);
                if (npcs[n] == CDR_KELLY && state == 26) area3(PC)->kelly_state = 26;
                p = open_npc(PC);
                now = *dlg_state(PC, npcs[n]);
                check(p->kind == 1 && p->text[0], "driver %d state %d variant %d: no text (kind %d)", npcs[n], state, variant, p->kind);
                check(now >= state, "driver %d state %d variant %d: fell back to %d", npcs[n], state, variant, now);
                check(!ch[NPC].citem && !ch[NPC].msg, "driver %d state %d: something left with the NPC", npcs[n], state);
                if (find_choice(p, "Tell me again") >= 0) {
                    p = choose_label(PC, "Tell me again");
                    check(p->kind == 1 && p->text[0], "driver %d state %d variant %d: no text again", npcs[n], state, variant);
                    check(*dlg_state(PC, npcs[n]) >= now, "driver %d state %d variant %d: telling it again went back to %d", npcs[n], state, variant, *dlg_state(PC, npcs[n]));
                    check(!spoken[0], "driver %d state %d variant %d: told again aloud: %s", npcs[n], state, variant, spoken);
                }
            }
        }
    }
}

// ----- 2. whole quests -----

#ifndef ASTON

static void test_lydia(void) {
    struct page *p;

    setup(CDR_LYDIA);
    p = open_npc(PC);
    check(area1(PC)->lydia_state == 4, "Lydia's whole briefing at once (state %d)", area1(PC)->lydia_state);
    check(strstr(p->text, "Oohh, my head") && strstr(p->text, "headache") && strstr(p->text, "fled west"), "the briefing is on the page: %s", p->text);
    check(strstr(spoken, "Oohh, my head") && strstr(spoken, "fled west"), "and was said aloud");
    check(p->quests == 1 && p->quest.qnr == 0 && p->quest.exp == 15 && p->quest.state == DLG_MARK_WAITING, "quest box");
    check(p->quest.have == 0 && p->quest.need == 1 && !strcmp(p->quest.title, "Lydia's Potion") && p->quest.goal[0], "goal");
    check(find_choice(p, "potion") < 0, "nothing to hand in yet");
    check(find_choice(p, "Tell me again") < 0, "it was just told");

    p = open_npc(PC);
    check(strstr(p->text, "Hello again") && !spoken[0], "coming back: a greeting, only in the window");
    p = choose_label(PC, "Tell me again");
    check(strstr(p->text, "headache") && !spoken[0], "told again, only in the window");

    give(PC, IID_AREA1_WOODPOTION);
    p = open_npc(PC);
    check(p->quest.have == 1 && p->quest.state == DLG_MARK_HANDIN, "the potion counts");
    p = choose_label(PC, "Hand over the potion");
    check(quest_of(PC)[0].done == 1 && exp_paid == 15, "quest done, %d exp", exp_paid);
    check(strstr(p->text, "feels so much better") && strstr(p->text, "might save thy life") && strstr(spoken, "feels so much better"), "thanks and what follows: %s", p->text);
    check(!has_item(PC, IID_AREA1_WOODPOTION) && p->quests == 0, "potion gone, no quest box");

    p = choose_label(PC, "Do it again");
    check(quest_of(PC)[0].flags == QF_OPEN && p->quests == 1 && p->quest.exp == 12, "done again for less");
    p = choose_label(PC, "Farewell");
    check(p->kind == 2 && p->reason == DLG_CLOSE_CHOICE, "farewell closes the window");

    // arriving with the potion on the cursor: all in one visit
    setup(CDR_LYDIA);
    ch[PC].citem = new_item(IID_AREA1_WOODPOTION);
    open_npc(PC);
    choose_label(PC, "Hand over the potion");
    check(quest_of(PC)[0].done == 1 && !ch[PC].citem, "handed in at arrival, from the cursor");

    // heard two lines walking by, then the window: the rest aloud, all of it on the page
    setup(CDR_LYDIA);
    notify_char(NPC, NT_CHAR, PC, 0, 0);
    run_npc(TICKS * 11);
    notify_char(NPC, NT_CHAR, PC, 0, 0);
    run_npc(TICKS * 11);
    check(area1(PC)->lydia_state == 2, "two lines heard");
    p = open_npc(PC);
    check(strstr(p->text, "Oohh") && strstr(p->text, "fled west"), "the page has all of it");
    check(!strstr(spoken, "Oohh") && !strstr(spoken, "headache") && strstr(spoken, "fled west"), "only new lines aloud: %s", spoken);

    // typed words only, without a window
    setup(CDR_LYDIA);
    meet(PC);
    check(area1(PC)->lydia_state == 4, "typed: the briefing");
    hear(PC, "repeat");
    check(area1(PC)->lydia_state == 1, "typed: repeat");
    give(PC, IID_AREA1_WOODPOTION);
    hand(PC, IID_AREA1_WOODPOTION);
    check(quest_of(PC)[0].done == 1, "typed: done");
    check(!pages[0] || !last_len[0], "no window message without opening one");
}

static void test_pauses(void) {
    // without a window an NPC still pauses between lines
    setup(CDR_LYDIA);
    notify_char(NPC, NT_CHAR, PC, 0, 0);
    run_npc(TICKS * 100);
    notify_char(NPC, NT_CHAR, PC, 0, 0);
    run_npc(TICKS * 3);
    check(area1(PC)->lydia_state == 1, "5 seconds between lines (state %d)", area1(PC)->lydia_state);

    // busy with someone else, but a window is served at once; both players go on independently
    setup(CDR_LYDIA);
    notify_char(NPC, NT_CHAR, PC2, 0, 0);
    run_npc(TICKS * 100);
    open_npc(PC);
    check(area1(PC)->lydia_state == 4 && area1(PC2)->lydia_state == 1, "two players (%d, %d)", area1(PC)->lydia_state, area1(PC2)->lydia_state);
    open_npc(PC2);
    check(area1(PC2)->lydia_state == 4, "two windows");
    give(PC, IID_AREA1_WOODPOTION);
    choose_label(PC, "Farewell");
    open_npc(PC);
    choose_label(PC, "Hand over");
    check(quest_of(PC)[0].done == 1 && quest_of(PC2)[0].done == 0, "one hands in, the other doesn't");
    check(parse(PC2)->kind == 1, "the other window is still open");

    // messages that were waiting for the NPC stay
    setup(CDR_LYDIA);
    notify_char(NPC, NT_CHAR, PC2, 0, 0);
    open_npc(PC);
    check(ch[NPC].msg && ch[NPC].msg->dat1 == PC2 && ch[NPC].msg == ch[NPC].msg_last, "waiting messages are kept");

    // a busy NPC finishes first
    setup(CDR_LYDIA);
    ch[NPC].action = 1;
    open_npc(PC);
    check(!last_len[0] && !area1(PC)->lydia_state, "waits for a walking NPC");
    ch[NPC].action = 0;
    tick(PC);
    check(parse(PC)->kind == 1, "then talks");
    choose_label(PC, "Farewell");
    ch[NPC].action = 1;
    open_npc(PC);
    ticker += TICKS * 4;
    tick(PC);
    check(parse(PC)->kind == 2 && parse(PC)->reason == DLG_CLOSE_BUSY, "or gives up");
}

static void test_closing(void) {
    struct page *p;
    unsigned char subscribe[2] = {0, 0}, open[3] = {1, NPC, 0};

    setup(CDR_LYDIA);
    open_npc(PC);
    distance = 13;
    tick(PC);
    p = parse(PC);
    check(p->kind == 2 && p->reason == DLG_CLOSE_AWAY && area1(PC)->lydia_state == 4, "walking away closes, the quest stays");

    setup(CDR_LYDIA);
    open_npc(PC);
    ch[PC].hp += 50;
    tick(PC);
    check(parse(PC)->kind == 1, "getting better doesn't close");
    ch[PC].hp -= 10;
    tick(PC);
    check(parse(PC)->reason == DLG_CLOSE_FIGHT, "getting hurt does");

    setup(CDR_LYDIA);
    open_npc(PC);
    distance = 40;
    ch[NPC].flags = 0;
    tick(PC);
    check(parse(PC)->reason == DLG_CLOSE_GONE, "the NPC is gone");

    setup(CDR_LYDIA);
    distance = 11;
    check(open_npc(PC)->reason == DLG_CLOSE_AWAY, "too far to open");

    setup(CDR_LYDIA);
    ch[NPC].driver = 9999;
    check(open_npc(PC)->reason == DLG_CLOSE_NOTHING, "no window for others");

    // merchants: straight to the store
    setup(CDR_MERCHANT);
    ch[NPC].store = 5;
    check(open_npc(PC)->reason == DLG_CLOSE_TRADE && ch[PC].merchant == NPC, "merchant opens the store");
    setup(CDR_MERCHANT);
    ch[NPC].store = 5;
    ch[PC].action = 1;
    open_npc(PC);
    check(!last_len[0] && !ch[PC].merchant, "but not to someone walking");
    ch[PC].action = 0;
    tick(PC);
    check(ch[PC].merchant == NPC, "once they stand");

    // a client that didn't ask gets nothing
    setup(CDR_LYDIA);
    dialogue_receive(PC, subscribe, 2);
    last_len[0] = 0;
    dialogue_receive(PC, open, 3);
    tick(PC);
    check(!last_len[0] && !area1(PC)->lydia_state, "not subscribed: no window");

    // answers to an old page, and nonsense
    setup(CDR_LYDIA);
    give(PC, IID_AREA1_WOODPOTION);
    p = open_npc(PC);
    {
        unsigned char buf[8] = {2};

        memcpy(buf + 1, &p->id, 4);
        buf[5] = p->page + 1;
        dialogue_receive(PC, buf, 8);
        tick(PC);
        check(!quest_of(PC)[0].done, "an old page's choice is ignored");
        dialogue_receive(PC, buf, 5);
        dialogue_receive(PC, buf, 0);
        choose_nr(PC, 77);
        check(!quest_of(PC)[0].done && parse(PC)->kind == 1, "nonsense is ignored");
    }
}

static void test_gwendylon(void) {
    struct page *p;
    int ids[] = {IID_AREA1_SKELSKULL, IID_AREA1_WOODSKULL, IID_AREA1_MAGESKULL, IID_AREA1_WARLOCKSKULL}, n;

    setup(CDR_GWENDYLON);
    p = open_npc(PC);
    for (n = 0; n < 4; n++) {
        check(p->quests == 1 && p->quest.qnr == n + 1 && p->quest.money > 0, "Gwendylon tells quest %d", n + 1);
        give(PC, ids[n]);
        choose_label(PC, "Farewell");
        open_npc(PC);
        p = choose_label(PC, "Hand over");
        check(quest_of(PC)[n + 1].done == 1, "quest %d handed in", n + 1);
    }
    check(gold_paid == 125 + 250 + 400 + 600, "paid %d", gold_paid);
    check(strstr(p->text, "any more work") && p->quests == 0, "no more work");
    p = choose_label(PC, "old work");
    check(p->choices == 4 && p->choice[2].type == DLG_CHOICE_REOPEN, "four old quests");
    p = choose_label(PC, "The Third Skull");
    check(area1(PC)->gwendy_state == 12 && p->quest.qnr == 3 && p->quest.money == 0, "the third again, no gold (state %d)", area1(PC)->gwendy_state);
    give(PC, IID_AREA1_MAGESKULL);
    choose_label(PC, "Farewell");
    open_npc(PC);
    p = choose_label(PC, "Hand over");
    check(area1(PC)->gwendy_state == 18 && quest_of(PC)[3].done == 2 && gold_paid == 1375, "and done again");
}

static void test_others(void) {
    struct page *p;

    // advice is a word James marks in his text
    setup(CDR_JAMES);
    area1(PC)->james_state = 5;
    ch[PC].gold = 0;
    p = open_npc(PC);
    check(!spoken[0] && find_choice(p, "Advice") >= 0, "James offers advice: %s", p->text);
    p = choose_label(PC, "Advice");
    check(find_choice(p, "Buy advice") >= 0, "and sells it: %s", p->text);
    p = choose_label(PC, "Buy advice");
    check(strstr(p->text, "not have enough money") != NULL, "for money: %s", p->text);

    // a quest that waits for another one
    setup(CDR_YOAKIN);
    p = open_npc(PC);
    check(p->quests == 0 && area1(PC)->yoakin_state == 2, "Yoakin waits for Logain");
    setup(CDR_YOAKIN);
    area1(PC)->yoakin_state = 4;
    quest_of(PC)[5].flags = QF_OPEN;
    open_npc(PC);
    choose_label(PC, "Tell me again");
    check(area1(PC)->yoakin_state == 4, "reopening Logain's quest doesn't cost Yoakin's (state %d)", area1(PC)->yoakin_state);

    // Reskin's secret-free side business
    setup(CDR_RESKIN);
    area1(PC)->gwendy_state = 6;
    area1(PC)->terion_state = 4;
    give(PC, IID_ALCHEMY_INGREDIENT);
    it[items].drdata[0] = 3;
    it[items].value = 100;
    p = open_npc(PC);
    check(area1(PC)->reskin_state == 3, "Reskin buys ingredients");
    p = choose_label(PC, "Sell the Thing");
    check(ch[PC].gold == 500 && strstr(p->text, "nice Thing"), "and pays (%d): %s", ch[PC].gold, p->text);
    check(find_choice(p, "Sell") < 0, "once");
}

#else

// what the smith does is tested in gearsmith_test.c, here only that his words become choices
int gearsmith_hears(int cn, const char *line, char *reply, size_t size) {
    if (strstr(line, "\"weld\"")) snprintf(reply, size, "I can move \260c4weld Attack\260c0, \260c4weld Parry\260c0 or \260c4weld Immunity\260c0.");
    else if (strstr(line, "\"weld Parry\"")) snprintf(reply, size, "It takes 5. \260c4confirm weld\260c0 to do it.");
    else if (strstr(line, "\"confirm weld\"")) snprintf(reply, size, "It is done.");
    else return 0;
    return 1;
}

static void test_smith(void) {
    struct page *p;

    setup(CDR_GEARSMITH);
    p = open_npc(PC);
    check(p->kind == 1 && p->choices == 3 && find_choice(p, "Weld") == 0 && find_choice(p, "Unbind") == 1, "the smith offers both: %s", p->text);
    p = choose_label(PC, "Weld");
    check(p->choices == 4 && find_choice(p, "Weld Immunity") == 2 && find_choice(p, "Farewell") == 3, "a choice per stat: %s", p->text);
    p = choose_label(PC, "Weld Parry");
    p = choose_label(PC, "Confirm weld");
    check(strstr(p->text, "It is done") != NULL, "confirmed: %s", p->text);
}

// Maren says what she does and costs, offers the dearest values, and the rest can be typed
static void test_maren(void) {
    struct page *p;

    setup(CDR_RESPEC);
    ch[PC].gold = 5000;
    p = open_npc(PC);
    check(p->kind == 1 && p->choices == 1 && find_choice(p, "Farewell") == 0, "nothing to lower yet, but a way out");

    ch[PC].value[1][V_SWORD] = 40;
    ch[PC].value[1][V_PARRY] = 30;
    ch[PC].value[1][V_ATTACK] = 50;
    ch[PC].value[1][V_WARCRY] = 20;
    ch[PC].exp_used = calc_exp(PC);
    p = open_npc(PC);
    check(strstr(p->text, "unlearn sword") && strstr(p->text, "12G 0S") && !spoken[0], "Maren explains: %s", p->text);
    check(p->choices == 4 && strstr(p->choice[0].label, "Lower Attack to 49") && find_choice(p, "Farewell") == 3, "her choices, first %s", p->choice[0].label);
    p = choose_label(PC, "Lower Sword to 39");
    check(ch[PC].value[1][V_SWORD] == 39 && ch[PC].gold == 3800 && ch[PC].exp_used == calc_exp(PC), "Sword lowered once (%d, gold %d)", ch[PC].value[1][V_SWORD], ch[PC].gold);
    check(strstr(p->text, "Thy Sword is 39 now") && strstr(spoken, "Thy Sword is 39 now") && find_choice(p, "Lower Sword to 38") >= 0, "and she says so: %s", p->text);
}

static void test_aston(void) {
    struct page *p;

    // Sir Jones asks, refusing first is worth 30 gold
    setup(CDR_SIRJONES);
    area3(PC)->crypt_state = 1;
    p = open_npc(PC);
    check(area3(PC)->crypt_state == 5 && find_choice(p, "Aye") >= 0 && find_choice(p, "Nay") >= 0, "Sir Jones asks: %s", p->text);
    p = open_npc(PC);
    check(find_choice(p, "Nay") >= 0 && !spoken[0], "and asks again");
    p = choose_label(PC, "Nay");
    check(strstr(p->text, "30 gold") && area3(PC)->crypt_state == 7, "a better offer");
    p = open_npc(PC);
    p = choose_label(PC, "Aye");
    check(area3(PC)->crypt_state == 9 && area3(PC)->crypt_bonus == 1 && strstr(p->text, "Jolly good"), "agreed (state %d)", area3(PC)->crypt_state);
    p = open_npc(PC);
    p = choose_label(PC, "Tell me again");
    check(area3(PC)->crypt_state == 9 && find_choice(p, "Aye") < 0, "no question when told again");

    // Seymour's chain, arriving with the first skull
    setup(CDR_SEYMOUR);
    give(PC, IID_AREA2_ZOMBIESKULL1);
    open_npc(PC);
    p = choose_label(PC, "Hand over");
    check(area3(PC)->seymour_state == 11 && p->quest.qnr == 11, "Seymour goes on (state %d)", area3(PC)->seymour_state);

    // Kelly: shrines are reported by talking
    setup(CDR_KELLY);
    area3(PC)->kelly_state = 9;
    area3(PC)->kelly_found1 = 1;
    quest_of(PC)[14].flags = QF_OPEN;
    p = open_npc(PC);
    check(strstr(p->text, "1 shrine") && strstr(spoken, "1 shrine") && p->quest.have == 1 && p->quest.need == 3, "Kelly counts shrines: %s", p->text);

    // the whole Caligar briefing at once
    setup(CDR_KELLY);
    area3(PC)->kelly_state = 19;
    p = open_npc(PC);
    check(area3(PC)->kelly_state == 25 && p->quest.qnr == 60 && p->quest.exp > 100000 && p->quest.money == 500000, "the Emperor's plaque");
}

#endif

static void test_marker_messages(void) {
    int n;

#ifdef ASTON
    setup(CDR_ASTRO2);
#else
    setup(CDR_LYDIA);
#endif
    player[PC]->dist = 10;
    player[PC]->cmap[10 + 10 * 21].cn = NPC;
    markers_sent = 0;
    for (n = 0; n < 24; n++) {
        ticker++;
        dialogue_send_markers(PC);
    }
    check(markers_sent == 1 && marker == DLG_MARK_QUEST, "marker sent once (%d times, %d)", markers_sent, marker);
    open_npc(PC);
    for (n = 0; n < 24; n++) {
        ticker++;
        dialogue_send_markers(PC);
    }
    check(markers_sent == 2 && marker == DLG_MARK_WAITING, "and when it changes (%d times, %d)", markers_sent, marker);
    player[PC]->cmap[10 + 10 * 21].cn = 0;
}

int main(void) {
    int n;

    ch = calloc(CHARS, sizeof(struct character));
    it = calloc(ITEMS, sizeof(struct item));
    player = calloc(MAXPLAYER, sizeof(struct player *));
    for (n = 1; n < 3; n++) player[n] = calloc(1, sizeof(struct player));
#ifdef ASTON
    areaID = 3;
#else
    areaID = 1;
#endif

    test_markers();
    test_conditions();
    test_pages();
#ifndef ASTON
    test_lydia();
    test_pauses();
    test_closing();
    test_gwendylon();
    test_others();
#else
    test_aston();
    test_maren();
    test_smith();
#endif
    test_marker_messages();

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
