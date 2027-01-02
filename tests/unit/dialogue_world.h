/*
 * The stubbed world of the dialogue tests: characters, items, messages, a client
 * that opens windows and chooses, and playing without a window. For
 * dialogue_test.c and dialogue_areas_test.c, which are one program each per file
 * of NPC drivers.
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
#include "vault_ppd.h"
#include "questlog.h"
#include "ext.h"
#include "skill.h"
#include "respec.h"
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

static char system_chat[1024]; // the last line of log_char()

int log_char(int cn, int type, int dat1, char *format, ...) {
    va_list args;
    char buf[1024];

    va_start(args, format);
    vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    strcpy(system_chat, buf);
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
    if (!strcmp(name, "vault_key1")) it[in].ID = IID_VAULT_KEY1;
    if (!strcmp(name, "vault_journal")) it[in].ID = IID_VAULT_JOURNAL;
    if (!strcmp(name, "vault_ritual")) it[in].ID = IID_VAULT_RITUAL;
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
int give_exp_back(int cn, int val) {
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
static __attribute__((unused)) struct area1_ppd *area1(int cn) {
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
    ch[NPC].driver = driver == DLG_RITUAL ? CDR_CARLOS : driver;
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
    // Carlos has two quests: the tests of one have the other behind them
    if (driver == CDR_CARLOS) ((struct vault_ppd *)set_data(PC, DRD_VAULT_PPD, sizeof(struct vault_ppd)))->carlos_state = 5;
    if (driver == DLG_RITUAL) ((struct staffer_ppd *)set_data(PC, DRD_STAFFER_PPD, sizeof(struct staffer_ppd)))->carlos_state = 6;
    gold_paid = exp_paid = first_kill = 0;
    distance = 3;
    spoken[0] = 0;
    ticker += TICKS * 100;
    realtime += 1000;
}

static __attribute__((unused)) void give(int cn, int ID) {
    give_char_item(cn, new_item(ID));
}

// ----- playing without a window: seen and heard as ever -----

static int npc_seconds; // that pass with each step, for drivers that go by the clock

static void run_npc(int patience) {
    realtime += npc_seconds;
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

// ----- repeating never pays -----

static __attribute__((unused)) void repeat_npc(int id, int state) {
    int before[MAXQUEST], n, gold;

    meet(PC); // whatever they have to give now, they give
    meet(PC);
    exp_paid = gold_paid = 0;
    gold = ch[PC].gold;
    for (n = 0; n < MAXQUEST; n++) before[n] = quest_of(PC)[n].done;
    for (n = 0; n < 3; n++) {
        hear(PC, "repeat");
        meet(PC);
    }
    for (n = 0; n < MAXQUEST; n++) check(quest_of(PC)[n].done == before[n], "npc %d state %d: 'repeat' finishes quest %d", id, state, n);
    check(!exp_paid && !gold_paid && ch[PC].gold == gold, "npc %d state %d: 'repeat' pays %d exp, %d gold", id, state, exp_paid, gold_paid);
}

static void make_world(int area) {
    int n;

    ch = calloc(CHARS, sizeof(struct character));
    it = calloc(ITEMS, sizeof(struct item));
    player = calloc(MAXPLAYER, sizeof(struct player *));
    for (n = 1; n < 3; n++) player[n] = calloc(1, sizeof(struct player));
    areaID = area;
}
