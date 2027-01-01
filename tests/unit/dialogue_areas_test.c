/*
 * Unit test for the dialogue windows and quest markers outside Cameron and
 * Aston, see dialogue_test.c for how it works. Built once for each file of NPC
 * drivers (-DAREA_exkordon and so on).
 *
 * 1. For every NPC in every state and several situations: the marker says what
 *    the driver then really does, a page has text, and opening it costs nothing.
 * 2. Every quest giver has a choice that leads on while their quest is open.
 * 3. Some quests through the window, as a client would play them.
 */

#include "dialogue_world.h"
#include "military.h"
#include "exkordon.h"
#include "nomad_ppd.h"
#include "caligar_ppd.h"
#include "arkhata.h"

// ----- more of the world -----

static int kills;
static int remembers; // Rouven has sent him to Carlos

int mem_check_driver(int cn, int co, int nr) {
    return remembers;
}
int mem_add_driver(int cn, int co, int nr) {
    remembers = 1;
    return 1;
}

void loot_on_ground(int cn) {
}
void killshare_credit(int victim, int killer, void (*credit)(int victim, int cn)) {
    if (ch[killer].flags & CF_PLAYER) credit(victim, killer);
}
char *nextnv(char *ptr, char *name, char *value) {
    return NULL;
}
int tabunga(int cn, int co, char *ptr) {
    return 0;
}
int give_money(int cn, int val, char *reason) {
    gold_paid += val;
    return 1;
}
int remove_item_char(int in) {
    int cn = it[in].carried, n;

    for (n = 0; n < INVENTORYSIZE; n++) {
        if (ch[cn].item[n] == in) ch[cn].item[n] = 0;
    }
    if (ch[cn].citem == in) ch[cn].citem = 0;
    return 1;
}
int teleport_char_driver(int cn, int x, int y) {
    distance = 100;
    return 1;
}
int kill_char(int cn, int co) {
    kills++;
    return 1;
}
char *Sirname(int cn) {
    return "Sir";
}
char *hename(int cn) {
    return "he";
}
int sound_area(int x, int y, int type) {
    return 0;
}
int spell_self_driver(int cn) {
    return 0;
}
int regenerate_driver(int cn) {
    return 0;
}
int fight_driver_update(int cn) {
    return 0;
}
int fight_driver_attack_visible(int cn, int nomove) {
    return 0;
}
int fight_driver_add_enemy(int cn, int co, int hurtme, int visible) {
    return 1;
}
void standard_message_driver(int cn, struct msg *msg, int agressive, int helper) {
}
int do_walk(int cn, int dir) {
    return 0;
}

// ----- who and what -----

#define F_NOGIVE 1
static struct {
    int id;
    int last; // state
    int flags;
} npcs[] = {
#if defined(AREA_exkordon)
#define AREA_NR 17
    {CDR_TWOBARKEEPER, 2, F_NOGIVE},
    {CDR_TWOTHIEFGUARD, 3, F_NOGIVE},
    {CDR_TWOTHIEFMASTER, 21},
    {CDR_TWOSANWYN, 8},
    {CDR_TWOSKELLY, 3},
    {CDR_TWOALCHEMIST, 5},
#elif defined(AREA_swamp)
#define AREA_NR 15
    {CDR_SWAMPCLARA, 17},
#elif defined(AREA_forest)
#define AREA_NR 16
    {CDR_FORESTWILLIAM, 7},
    {CDR_FORESTIMP, 11},
    {CDR_FORESTHERMIT, 8, F_NOGIVE},
#elif defined(AREA_below_aston2)
#define AREA_NR 26
    {CDR_SMUGGLECOM, 11},
    {CDR_ROUVEN, 13},
#elif defined(AREA_bran_forest)
#define AREA_NR 28
    {CDR_ARISTOCRAT, 8},
    {CDR_YOATIN, 9},
#elif defined(AREA_brannington)
#define AREA_NR 29
    {CDR_COUNTBRAN, 4},
    {CDR_COUNTESSABRAN, 3, F_NOGIVE},
    {CDR_DAUGHTERBRAN, 3, F_NOGIVE},
    {CDR_SPIRITBRAN, 6},
    {CDR_GUARDBRAN, 8, F_NOGIVE},
    {CDR_BRENNETHBRAN, 15},
    {CDR_FORESTBRAN, 4},
    {CDR_BROKLIN, 18},
    {CDR_GRINNICH, 4},
    {CDR_SHANRA, 5},
#elif defined(AREA_nomad)
#define AREA_NR 19
    {DLG_NOMAD + 1, 10},
    {DLG_NOMAD + 2, 2},
    {DLG_NOMAD + 3, 2},
    {DLG_NOMAD + 4, 6},
    {DLG_NOMAD + 5, 5},
    {DLG_NOMAD + 6, 2},
#elif defined(AREA_caligar)
#define AREA_NR 36
    {CDR_CALIGARGLORI, 18},
    {CDR_CALIGARARQUIN, 6},
    {CDR_CALIGARSMITH, 8, F_NOGIVE},
    {CDR_CALIGARHOMDEN, 12},
#elif defined(AREA_arkhata)
#define AREA_NR 37
    {CDR_RAMMY, 20},
    {CDR_JAZ, 9},
    {CDR_FIONA, 20},
    {CDR_RAMIN, 16},
    {DLG_MONK + 1, 30},
    {DLG_MONK + 2, 30},
    {DLG_MONK + 3, 30},
    {DLG_MONK + 4, 30, F_NOGIVE},
    {CDR_CAPTAIN, 10},
    {CDR_JUDGE, 6},
    {CDR_JADA, 6},
    {CDR_POTMAKER, 4},
    {CDR_HUNTER, 10},
    {CDR_THAIPAN, 9},
    {CDR_TRAINER, 8},
    {CDR_KIDNAPPEE, 5},
    {CDR_ARKHATACLERK, 6},
    {CDR_KRENACH, 5},
#endif
};
#define NPCS ((int)(sizeof(npcs) / sizeof(npcs[0])))

static struct staffer_ppd *staffer(int cn) {
    return set_data(cn, DRD_STAFFER_PPD, sizeof(struct staffer_ppd));
}
static struct twocity_ppd *twocity(int cn) {
    return set_data(cn, DRD_TWOCITY_PPD, sizeof(struct twocity_ppd));
}
static struct caligar_ppd *caligar(int cn) {
    return set_data(cn, DRD_CALIGAR_PPD, sizeof(struct caligar_ppd));
}
static struct arkhata_ppd *arkhata(int cn) {
    return set_data(cn, DRD_ARKHATA_PPD, sizeof(struct arkhata_ppd));
}
static struct nomad_ppd *nomads(int cn) {
    return set_data(cn, DRD_NOMAD_PPD, sizeof(struct nomad_ppd));
}

void bookcase(int in, int cn);

static void setup_id(int id, int flags) {
    static char *monk[] = {"", "Gregor", "Johan", "Johnatan", "Tracy"};
    struct nomad_data *dat;

    setup(id);
    if (id >= DLG_MONK) {
        ch[NPC].driver = CDR_ARKHATAMONK;
        strcpy(ch[NPC].name, monk[id - DLG_MONK]);
    } else if (id >= DLG_NOMAD) {
        ch[NPC].driver = CDR_NOMAD;
        dat = set_data(NPC, DRD_NOMADDRIVER, sizeof(struct nomad_data));
        dat->nr = id - DLG_NOMAD;
    }
    if (flags & F_NOGIVE) ch[NPC].flags |= CF_NOGIVE;
    kills = remembers = 0;
    check(dlg_id(NPC) == id, "id %d is %d", id, dlg_id(NPC));
}

static struct vault_ppd *vault(int cn) {
    return set_data(cn, DRD_VAULT_PPD, sizeof(struct vault_ppd));
}

#if defined(AREA_below_aston2)
int it_driver(int nr, int in, int cn);

static int count_item(int ID) {
    int n, cnt = ch[PC].citem && it[ch[PC].citem].ID == ID;

    for (n = 0; n < INVENTORYSIZE; n++) cnt += ch[PC].item[n] && it[ch[PC].item[n]].ID == ID;
    return cnt;
}

static void search(int kind, int arg) {
    int in = new_item(0);

    it[in].drdata[0] = kind;
    it[in].drdata[1] = arg;
    it_driver(IDR_STAFFER, in, PC);
}

static void test_rouven(void) {
    struct quest *quest;
    struct vault_ppd *ppd;
    struct page *p;
    int exp;

    // he sends everybody to Carlos first, and the vault gives nothing to those who have no quest (v3 did)
    setup(CDR_ROUVEN);
    remembers = 0;
    quest = quest_of(PC);
    ppd = vault(PC);
    p = open_npc(PC);
    check(strstr(p->text, "talk to Carlos first") && !ppd->rouven_state && !quest[62].flags, "Carlos first: %s", p->text);
    search(4, 0);
    search(5, 0);
    search(5, 1);
    search(5, 2);
    check(!quest[62].done && !ppd->rouven_state && !count_item(IID_VAULT_JOURNAL) && !count_item(IID_VAULT_RITUAL), "nothing without a quest");

    // the curse: seen at the skulls, paid at Rouven's
    ppd->carlos_state = 4;
    quest[61].flags = QF_OPEN;
    exp = exp_paid;
    p = open_npc(PC);
    check(ppd->rouven_state == 5 && p->quest.qnr == 62 && quest[62].flags == QF_OPEN, "the curse: %s", p->text);
    search(5, 1);
    check(!count_item(IID_VAULT_JOURNAL), "no journal yet");
    search(4, 0);
    check(ppd->rouven_state == 6 && !quest[62].done, "skulls seen");
    search(4, 0);
    check(ppd->rouven_state == 6, "twice");
    p = open_npc(PC);
    check(quest[62].done == 1 && ppd->rouven_state == 10 && p->quest.qnr == 63 && strstr(p->text, "tax collectors"), "reported: %s", p->text);

    // the journal: one at a time, again when it is lost
    search(5, 0);
    check(!count_item(IID_VAULT_JOURNAL), "an ordinary shelf");
    search(5, 1);
    search(5, 1);
    check(count_item(IID_VAULT_JOURNAL) == 1, "%d journals", count_item(IID_VAULT_JOURNAL));
    open_npc(PC);
    p = choose_label(PC, "Hand over the journal");
    check(quest[63].done == 1 && !count_item(IID_VAULT_JOURNAL) && ppd->rouven_state == 13 && strstr(p->text, "Take this key"), "the key: %s", p->text);
    check(count_item(IID_VAULT_KEY1) == 1, "%d keys", count_item(IID_VAULT_KEY1));
    search(5, 1);
    check(!count_item(IID_VAULT_JOURNAL), "no second journal");
    hear(PC, "repeat");
    meet(PC);
    check(count_item(IID_VAULT_KEY1) == 1 && ppd->rouven_state == 13, "no second key");
    destroy_item_byID(PC, IID_VAULT_KEY1);
    hear(PC, "repeat");
    meet(PC);
    check(count_item(IID_VAULT_KEY1) == 1 && quest[62].done == 1 && quest[63].done == 1, "a lost key is replaced");

    // the scroll is for Carlos
    search(5, 2);
    search(5, 2);
    check(count_item(IID_VAULT_RITUAL) == 1, "%d scrolls", count_item(IID_VAULT_RITUAL));
    check(!questlog_can_reopen(PC, 62) && !questlog_can_reopen(PC, 63) && exp_paid >= exp, "once");
}
#endif

static int state_of(int id) {
    return *dlg_state(PC, id);
}

// what somebody could bring to these NPCs besides the item in their quest's row
static int parts[] = {IID_AREA17_PALACENOTE1, IID_AREA17_PALACENOTE2, IID_AREA17_PALACENOTE3, IID_STAFF_SMUGGLEPEARLS, IID_STAFF_SMUGGLERING, IID_STAFF_SMUGGLECAPE, IID_STAFF_SMUGGLENECKLACE,
    IID_STAFF_COUNTJEWEL, IID_STAFF_COUNTESSAJEWEL, IID_STAFF_DAUGHTERJEWEL, IID_ARKHATA_LETTER1, IID_ARKHATA_LETTER2, IID_ARKHATA_LETTER3, IID_ARKHATA_LETTER4, IID_ARKHATA_MONKPART1,
    IID_ARKHATA_MONKPART2, IID_ARKHATA_MONKPART3, IID_ARKHATA_NOTE1, IID_ARKHATA_NOTE2, IID_ARKHATA_NOTE3, IID_ARKHATA_BUDDA, IID_AREA19_KIR, IID_AREA19_WOLFSSKIN, IID_AREA19_WOLFSSKIN2, IID_STAFF_FORESTMAP};

static int by_talking(int qnr) { // the item stays in the backpack
    return qnr == 56 || qnr == 57 || qnr == 58;
}

// variant bits
#define V_MET 1 // conditions of other quests are met
#define V_ITEM 2 // carries the item(s)
#define V_DONE 4 // the quests this NPC gives were all done before
#define V_READY 8 // kills and what others have done
#define V_LOW 16 // low level
#define V_COUNT 32

static void give_part(int ID) {
    int in = new_item(ID);

    if (ID == IID_AREA19_SALT) *(unsigned int *)it[in].drdata = 100;
    if (ID == IID_AREA19_WOLFSSKIN || ID == IID_AREA19_WOLFSSKIN2) *(unsigned int *)it[in].drdata = 2;
    give_char_item(PC, in);
}

static void prepare(int nr, int state, int variant) {
    int id = npcs[nr].id, n;
    const struct dlg_quest *q;
    struct quest *quest;

    setup_id(id, npcs[nr].flags);
    quest = quest_of(PC);
    ch[PC].level = variant & V_LOW ? 1 : 60;
    ch[PC].exp_used = 1000;
    ch[PC].gold = 100000000;

    if (variant & V_MET) {
        area3(PC)->kelly_state = 18;
        area3(PC)->hermit_state = 5;
        twocity(PC)->sanwyn_state = 6;
        if (id != CDR_COUNTBRAN) staffer(PC)->countbran_bits = 7;
        staffer(PC)->guardbran_state = 7;
        caligar(PC)->glori_state = id == CDR_CALIGARSMITH ? 16 : 12;
        arkhata(PC)->rammy_state = id == CDR_GUARDBRAN ? 0 : 18;
        arkhata(PC)->fiona_state = 4;
        arkhata(PC)->ramin_state = 12;
        arkhata(PC)->monk_state = 29;
        arkhata(PC)->captain_state = 5;
        arkhata(PC)->judge_state = 6;
        arkhata(PC)->pot_state = 4;
        arkhata(PC)->trainer_state = 1;
        nomads(PC)->tribe_member = TM_TRIBE1;
        nomads(PC)->nomad_state[1] = 9;
        vault(PC)->carlos_state = 4;
    }
    if (variant & V_READY) {
        caligar(PC)->watch_flag = 7;
        arkhata(PC)->kid_state = 5;
        arkhata(PC)->letter_bits = 2 | 4 | 8;
        if (id == CDR_GUARDBRAN) arkhata(PC)->rammy_state = 1;
        twocity(PC)->thief_killed[2] = 3;
    }
    arkhata(PC)->clerk_time = realtime - 100;
    *dlg_state(PC, id) = state;
    if (id == CDR_COUNTESSABRAN && state == 3) staffer(PC)->countbran_bits |= 8; // has thanked and paid
    if (id == CDR_DAUGHTERBRAN && state == 3) staffer(PC)->countbran_bits |= 16;
    if (id == CDR_SMUGGLECOM) staffer(PC)->smugglecom_bits = state > 6 || (variant & V_READY) ? 15 : 1;
    if (id == CDR_TWOSANWYN) twocity(PC)->sanwyn_bits = state > 6 ? 7 : 1;
    if (id == CDR_ARKHATACLERK) arkhata(PC)->clerk_bits = state > 5 ? 7 : 0;
    if (id == CDR_TWOTHIEFMASTER) { // the tools go with the state
        if (state >= 11) give_part(IID_AREA17_LOCKPICK);
        if (state >= 15) give_part(IID_AREA17_SEWERKEY1);
        if (state >= 18) give_part(IID_AREA17_SEWERKEY2);
        if (state >= 20) give_part(IID_AREA17_PALACEKEY3);
    }

    for (n = 0; (q = dlg_quest_row(id, n)); n++) {
        if (state > q->last || (variant & V_DONE)) {
            quest[q->qnr].done = 1;
            quest[q->qnr].flags = QF_DONE;
        }
        if ((state > q->open || by_talking(q->qnr)) && state >= q->from && state <= q->last) quest[q->qnr].flags = QF_OPEN;
        if ((variant & V_ITEM) && q->item) give_part(q->item);
    }
    if (id == CDR_KRENACH) quest[78].flags = state > 1 ? QF_DONE : QF_OPEN;
    if (variant & V_ITEM) {
        for (n = 0; n < (int)(sizeof(parts) / sizeof(parts[0])); n++) {
            if (parts[n] == IID_AREA19_KIR && id == DLG_NOMAD + 5) continue; // in the row
            give_part(parts[n]);
        }
        if (AREA_NR == 36) {
            give_part(IID_CALIGAROBELISK1);
            give_part(IID_CALIGAROBELISK2);
            give_part(IID_CALIGAROBELISK3);
            give_part(IID_CALIGARKEYP1);
            give_part(IID_CALIGARKEYP2);
            give_part(IID_CALIGARKEYP3);
            give_part(IID_CALIGARDUNGEONKEY);
        }
    }
}

// ----- 1. every state -----

static void check_marker(int nr, int state, int variant) {
    int id = npcs[nr].id, mark, flags, n, item, state2, opened = 0, finished = 0, minlevel, maxlevel, cur_done = 0;
    const struct dlg_quest *q, *cur;
    struct quest before[MAXQUEST], *quest;
    char name[120], *label;

    sprintf(name, "npc %d state %d variant %d", id, state, variant);
    prepare(nr, state, variant);
    quest = quest_of(PC);
    memcpy(before, quest, sizeof(before));
    mark = dlg_marker(PC, NPC, &flags);
    cur = dlg_current(PC, id);
    check(state_of(id) == state && !memcmp(before, quest, sizeof(before)), "%s: asking for the marker changed something", name);

    if ((item = dlg_handin(PC, id, 0, &label))) {
        check(mark == DLG_MARK_HANDIN && label[0], "%s: marker %d with something to hand in", name, mark);
        check(!(ch[NPC].flags & CF_NOGIVE), "%s: takes nothing", name);
        hand(PC, item);
        for (n = 30; n < INVENTORYSIZE; n++) {
            if (ch[PC].item[n] && it[ch[PC].item[n]].ID == item) break;
        }
        check(n == INVENTORYSIZE || item == IID_AREA19_KIR, "%s: gave item %X back", name, item);
        return;
    }

    if (cur && cur->qnr == 25 && state == 9 && mark == DLG_MARK_HANDIN) hear(PC, "I am done");
    meet(PC);
    state2 = state_of(id);
    for (n = 0; (q = dlg_quest_row(id, n)); n++) {
        if (quest[q->qnr].flags == QF_OPEN && before[q->qnr].flags != QF_OPEN) opened = 1;
        if (quest[q->qnr].done > before[q->qnr].done) finished = 1;
        if (cur == q && quest[q->qnr].done > before[q->qnr].done) cur_done = 1;
    }

    switch (mark) {
    case DLG_MARK_QUEST:
        check(cur != NULL, "%s: quest marker without a quest", name);
        if (!cur) break;
        check(state2 > state, "%s: quest marker, but the NPC has nothing to say", name);
        check(!finished || by_talking(cur->qnr) || (variant & V_READY), "%s: quest marker, but talking finishes the quest", name);
        check(quest[cur->qnr].flags == QF_OPEN || finished, "%s: quest marker, but quest %d isn't open after talking", name, cur->qnr);
        questlog_levels(cur->qnr, &minlevel, &maxlevel);
        check(!!(flags & DLG_MARKF_LEVEL) == (ch[PC].level < minlevel), "%s: level flag", name);
        break;
    case DLG_MARK_HANDIN:
        if (id == CDR_FORESTIMP && state == 3) {
            check(quest[22].done > before[22].done, "%s: the bears don't count", name);
            break;
        }
        check(cur != NULL, "%s: hand-in marker without a quest", name);
        if (!cur) break;
        if (cur->item) {
            hand(PC, cur->item);
            check(quest[cur->qnr].done > before[cur->qnr].done || cur->qnr == 78, "%s: hand-in marker, but quest %d isn't done after giving the item", name, cur->qnr);
            if (cur->qnr == 78) check(state2 == 28 && state_of(id) == 29, "%s: the dictionary", name);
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
        for (n = 0; (q = dlg_quest_row(id, n)); n++) {
            struct quest was = quest[q->qnr];

            if (!q->item || !(variant & V_ITEM)) continue;
            hand(PC, q->item);
            check(quest[q->qnr].done == was.done, "%s: marker %d, but the item finishes quest %d", name, mark, q->qnr);
        }
        break;
    }
    if (mark != DLG_MARK_QUEST) check(!flags, "%s: marker %d with flags", name, mark);
}

static void test_states(void) {
    int n, state, variant, now, id;
    struct page *p;

    for (n = 0; n < NPCS; n++) {
        id = npcs[n].id;
        for (state = 0; state <= npcs[n].last; state++) {
            if ((id == CDR_KRENACH && state == 1) || (id == CDR_RAMMY && state == 18)) continue; // they don't stop there
            for (variant = 0; variant < V_COUNT; variant++) {
                prepare(n, state, variant);
                repeat_npc(id, state);
                check_marker(n, state, variant);

                prepare(n, state, variant);
                p = open_npc(PC);
                now = state_of(id);
                check(p->kind == 1 && p->text[0], "npc %d state %d variant %d: no text (kind %d reason %d)", id, state, variant, p->kind, p->reason);
                check(now >= state || id == CDR_TWOTHIEFMASTER || (id == CDR_KIDNAPPEE && now == 2), "npc %d state %d variant %d: fell back to %d", id, state, variant, now);
                check(!ch[NPC].citem && !ch[NPC].msg, "npc %d state %d: something left with the NPC", id, state);
                if (p->kind == 1 && distance < 10 && find_choice(p, "Tell me again") >= 0) {
                    p = choose_label(PC, "Tell me again");
                    check(p->kind == 1 && p->text[0], "npc %d state %d variant %d: no text again", id, state, variant);
                    check(!strstr(p->text, "nothing new"), "npc %d state %d variant %d: doesn't tell it again", id, state, variant);
                    check(state_of(id) >= now, "npc %d state %d variant %d: telling it again went back to %d", id, state, variant, state_of(id));
                    check(!spoken[0], "npc %d state %d variant %d: told again aloud: %s", id, state, variant, spoken);
                }
            }
        }
    }
}

// ----- 2. every quest leads somewhere -----

static int leads_on(struct page *p) {
    int n;

    for (n = 0; n < p->choices; n++) {
        if (p->choice[n].type != DLG_CHOICE_BYE) return 1;
    }
    return 0;
}

static void test_choices(void) {
    const struct dlg_quest *q;
    struct page *p;
    int n, i, m;

    for (n = 0; n < NPCS; n++) {
        for (i = 0; (q = dlg_quest_row(npcs[n].id, i)); i++) {
            if (q->wait == q->open) continue; // Krenach, who only listens

            // told, waiting
            prepare(n, q->wait, V_MET);
            quest_of(PC)[q->qnr].flags = QF_OPEN;
            p = open_npc(PC);
            check(leads_on(p), "npc %d quest %d: only farewell while waiting: %s", npcs[n].id, q->qnr, p->text);
            check(p->quests == 1 && p->quest.goal[0] && strlen(p->quest.goal) < 250 && p->quest.need > 0, "npc %d quest %d: no goal", npcs[n].id, q->qnr);
            check(find_choice(p, "Farewell") == p->choices - 1, "npc %d quest %d: farewell comes last", npcs[n].id, q->qnr);

            // the item at hand: it is offered, and handing it in through the window finishes the quest
            if (!q->item || q->qnr == 78) continue;
            prepare(n, q->give_to, V_MET);
            quest_of(PC)[q->qnr].flags = QF_OPEN;
            give_part(q->item);
            p = open_npc(PC);
            m = quest_of(PC)[q->qnr].done;
            check(p->quest.state == DLG_MARK_HANDIN && p->quest.have == p->quest.need, "npc %d quest %d: %d of %d", npcs[n].id, q->qnr, p->quest.have, p->quest.need);
            p = choose_label(PC, q->give);
            check(quest_of(PC)[q->qnr].done == m + 1, "npc %d quest %d: not done", npcs[n].id, q->qnr);
            check(p->kind == 1 && p->text[0], "npc %d quest %d: no thanks", npcs[n].id, q->qnr);
        }
    }
}

// ----- 3. whole quests -----

// a line of docs/story-texts.md: said once their story is over, again when
// asked, and not twice
static __attribute__((unused)) void clue(int id, int flags, int state, char *text) {
    struct page *p;

    setup_id(id, flags);
    *dlg_state(PC, id) = state;
    p = open_npc(PC);
    check(strstr(p->text, text) && strstr(spoken, text), "the clue '%s': %s", text, p->text);
    state = state_of(id);
    p = open_npc(PC);
    check(state_of(id) == state && !spoken[0], "the clue '%s' is told aloud once", text);
    check(strstr(p->text, text) != NULL, "the clue '%s' again: %s", text, p->text);
}

static void test_area(void) {
    struct page *p = NULL;

    (void)p;

#ifdef AREA_exkordon
    setup_id(CDR_TWOTHIEFGUARD, F_NOGIVE);
    p = open_npc(PC);
    check(twocity(PC)->thief_state == 2 && strstr(p->text, "HALT!") && strstr(p->text, "become a member"), "the guard's offer: %s", p->text);
    p = choose_label(PC, "Pay a fee");
    check(strstr(p->text, "enough money") && twocity(PC)->thief_state == 2, "no money: %s", p->text);
    ch[PC].gold = 20000;
    p = open_npc(PC);
    p = choose_label(PC, "Pay a fee");
    check(ch[PC].gold == 10000 && twocity(PC)->thief_state == 4 && strstr(p->text, "guild master"), "a member: %s", p->text);

    // the same state goes on with the guild master
    setup_id(CDR_TWOTHIEFMASTER, 0);
    twocity(PC)->thief_state = 4;
    p = open_npc(PC);
    check(twocity(PC)->thief_state == 9 && p->quest.qnr == 25 && p->quest.state == DLG_MARK_WAITING && find_choice(p, "I am done") >= 0, "the robbers: %s", p->text);
    p = choose_label(PC, "I am done");
    check(strstr(p->text, "not killed a single robber") && twocity(PC)->thief_state == 9 && find_choice(p, "I am done") >= 0, "no robbers: %s", p->text);
    twocity(PC)->thief_killed[1] = 30;
    p = open_npc(PC);
    check(p->quest.state == DLG_MARK_HANDIN, "robbers count");
    p = choose_label(PC, "I am done");
    check(exp_paid == 10000 && has_item(PC, 0) && strstr(p->text, "Nicely done"), "%d exp: %s", exp_paid, p->text);

    // a lost lockpick, told again: he starts over, and that stays so
    setup_id(CDR_TWOTHIEFMASTER, 0);
    twocity(PC)->thief_state = 13;
    questlog_open(PC, 26);
    p = open_npc(PC);
    p = choose_label(PC, "Tell me again");
    check(strstr(p->text, "lost thine lockpick") && twocity(PC)->thief_state == 9 && quest_of(PC)[25].flags == QF_OPEN && p->quest.qnr == 25, "state %d: %s", twocity(PC)->thief_state, p->text);

    // Sanwyn's three papers, one by one and all from one window
    setup_id(CDR_TWOSANWYN, 0);
    give_part(IID_AREA17_PALACENOTE1);
    give_part(IID_AREA17_PALACENOTE2);
    give_part(IID_AREA17_PALACENOTE3);
    p = open_npc(PC);
    check(p->quest.qnr == 29 && p->quest.have == 3 && p->quest.need == 3 && find_choice(p, "first") >= 0 && find_choice(p, "second") >= 0, "papers: %d of %d", p->quest.have, p->quest.need);
    choose_label(PC, "first");
    p = choose_label(PC, "second");
    check(p->quest.have == 3 && find_choice(p, "first") < 0, "one paper is left: %d", p->quest.have);
    p = choose_label(PC, "third");
    check(quest_of(PC)[29].done == 1 && strstr(p->text, "Dirty hands indeed"), "papers: %s", p->text);
    open_npc(PC);
    check(quest_of(PC)[29].done == 1, "paid once");

    // passes
    setup_id(CDR_TWOBARKEEPER, F_NOGIVE);
    ch[PC].gold = 15000;
    open_npc(PC);
    p = choose_label(PC, "Buy pass");
    check(ch[PC].gold == 0 && twocity(PC)->citizen_status == 1, "a pass: %s", p->text);
    p = open_npc(PC);
    check(find_choice(p, "Buy pass") < 0, "no second pass");

    // every random book of the library has a text
    int n, in = new_item(1), seen = 0;

    setup_id(CDR_TWOSKELLY, 0);
    for (n = 0; n < 2000; n++) {
        system_chat[0] = 0;
        bookcase(in, PC);
        check(!strstr(system_chat, "After reading the title"), "a book without a text: %s", system_chat);
        if (strstr(system_chat, "signs the plaque before he is crowned")) seen |= 1;
        if (strstr(system_chat, "plus one berry")) seen |= 2; // the recipe is still there
    }
    check(seen == 3, "books seen: %d", seen);
#endif

#ifdef AREA_swamp
    setup_id(CDR_SWAMPCLARA, 0);
    area3(PC)->kelly_state = 15;
    p = open_npc(PC);
    check(area3(PC)->clara_state == 5 && strstr(p->text, "deliver this report") && !p->quests, "the report: %s", p->text);
    area3(PC)->kelly_state = 18;
    p = open_npc(PC);
    check(area3(PC)->clara_state == 9 && p->quest.qnr == 21 && !strstr(p->text, "deliver this report"), "the mission: %s", p->text);
    p = open_npc(PC);
    p = choose_label(PC, "Tell me again");
    check(strstr(p->text, "immune to our attacks") && !spoken[0], "again: %s", p->text);
    area3(PC)->clara_state = 14;
    p = open_npc(PC);
    check(quest_of(PC)[21].done == 1 && strstr(p->text, "Well done"), "done: %s", p->text);
    clue(CDR_SWAMPCLARA, 0, 15, "They were running.");
#endif

#ifdef AREA_forest
    setup_id(CDR_FORESTWILLIAM, 0);
    p = open_npc(PC);
    check(p->quest.qnr == 22 && p->quest.need == 21 && find_choice(p, "Imp") >= 0, "William: %s", p->text);
    p = choose_label(PC, "Imp");
    check(p->text[0] && !strstr(p->text, "nothing new"), "about the imp: %s", p->text);
    area3(PC)->imp_state = 2;
    area3(PC)->imp_kills = 7;
    p = open_npc(PC);
    check(p->quest.have == 7, "bears: %d", p->quest.have);

    // the imp vanishes, his page stays
    setup_id(CDR_FORESTIMP, 0);
    area3(PC)->imp_state = 3;
    questlog_open(PC, 22);
    p = open_npc(PC);
    check(quest_of(PC)[22].done == 1 && area3(PC)->william_state == 3 && strstr(p->text, "run back to William"), "imp: %s", p->text);
    ch[NPC].flags |= CF_INVISIBLE;
    tick(PC);
    check(parse(PC)->kind == 1, "the page stays");
    clue(CDR_FORESTHERMIT, F_NOGIVE, 6, "I found no door.");
#endif

#ifdef AREA_below_aston2
    setup_id(CDR_SMUGGLECOM, 0);
    give_part(IID_STAFF_SMUGGLEBOOK);
    open_npc(PC);
    p = choose_label(PC, "the book");
    check(quest_of(PC)[35].done == 1 && p->quest.qnr == 36 && p->quest.need == 4, "the list: %s", p->text);
    give_part(IID_STAFF_SMUGGLEPEARLS);
    give_part(IID_STAFF_SMUGGLERING);
    give_part(IID_STAFF_SMUGGLECAPE);
    p = open_npc(PC);
    check(p->quest.have == 3 && p->choices == 4 && !strcmp(p->choice[3].label, "Farewell."), "%d of 4, %d choices", p->quest.have, p->choices);
    choose_label(PC, "pearls");
    choose_label(PC, "ring");
    p = choose_label(PC, "cape");
    check(p->quest.have == 3 && p->quest.state == DLG_MARK_WAITING && !quest_of(PC)[36].done, "one is missing");
    give_part(IID_STAFF_SMUGGLENECKLACE);
    open_npc(PC);
    p = choose_label(PC, "necklace");
    check(quest_of(PC)[36].done == 1 && p->quest.qnr == 37, "the leader: %s", p->text);
    staffer(PC)->smugglecom_state = 9;
    p = open_npc(PC);
    check(quest_of(PC)[37].done == 1 && find_choice(p, "old work") >= 0, "the end: %s", p->text);
    p = choose_label(PC, "old work");
    check(p->choices == 2 && find_choice(p, "Contraband") < 0, "two quests can be done again"); // the third has never worked
    p = choose_label(PC, "Smuggler Book");
    check(quest_of(PC)[35].flags == QF_OPEN && p->quest.qnr == 35, "again");
    check(!questlog_can_reopen(PC, 37), "one of a series");
    clue(CDR_SMUGGLECOM, 0, 10, "went to Brannington");
    test_rouven();
#endif

#ifdef AREA_brannington
    setup_id(CDR_COUNTBRAN, 0);
    give_part(IID_STAFF_COUNTESSAJEWEL);
    p = open_npc(PC);
    check(p->quest.have == 1 && p->quest.need == 3 && p->quest.money == 50000, "jewels");
    choose_label(PC, "Countess' jewel");
    check(staffer(PC)->countbran_bits == 2 && gold_paid == 12500, "hers: %d", gold_paid);
    give_part(IID_ARKHATA_LETTER3);
    open_npc(PC);
    choose_label(PC, "letter");
    check(arkhata(PC)->letter_bits == 4, "the judge's letter");

    setup_id(CDR_BROKLIN, 0);
    staffer(PC)->broklin_state = 15;
    p = open_npc(PC);
    check(find_choice(p, "Thousand gold") >= 0 && find_choice(p, "Five thousand silver") >= 0, "trade: %s", p->text);

    // the guard waits for the jewels, and says so again when asked
    setup_id(CDR_GUARDBRAN, F_NOGIVE);
    p = open_npc(PC);
    check(!p->quests && strstr(p->text, "welcome to the town"), "the guard: %s", p->text);
    staffer(PC)->countbran_bits = 7;
    p = open_npc(PC);
    check(p->quest.qnr == 64 && strstr(p->text, "My cousin is a scout"), "his cousin: %s", p->text);
    clue(CDR_SPIRITBRAN, 0, 5, "Do as Moakin did");
#endif

#ifdef AREA_nomad
    int in;

    setup_id(DLG_NOMAD + 1, 0);
    p = open_npc(PC);
    check(p->quest.qnr == 32 && p->quest.need == 100 && find_choice(p, "Llakal Sla") >= 0, "Kalanur: %s", p->text);
    p = choose_label(PC, "Llakal Sla");
    check(strstr(p->text, "three dice") != NULL, "the game: %s", p->text);
    in = new_item(IID_AREA19_SALT);
    *(unsigned int *)it[in].drdata = 40;
    give_char_item(PC, in);
    p = open_npc(PC);
    check(p->quest.have == 40 && find_choice(p, "salt") < 0, "%d ounces", p->quest.have);
    *(unsigned int *)it[in].drdata = 100;
    p = open_npc(PC);
    choose_label(PC, "100 ounces");
    check(quest_of(PC)[32].done == 1 && (nomads(PC)->tribe_member & TM_TRIBE1), "a member");

    setup_id(DLG_NOMAD + 2, 0);
    nomads(PC)->tribe_member = TM_TRIBE1;
    p = open_npc(PC);
    check(p->choices == 4 && find_choice(p, "Good dice") >= 0, "dice: %s", p->text);
    p = choose_label(PC, "Good dice");
    check(strstr(p->text, "enough salt") != NULL, "no salt: %s", p->text);
    clue(DLG_NOMAD + 4, 0, 4, "who carries the news to her");
#endif

#ifdef AREA_caligar
    setup_id(CDR_CALIGARGLORI, 0);
    caligar(PC)->watch_flag = 3;
    p = open_npc(PC);
    check(p->quest.qnr == 55 && p->quest.have == 2 && p->quest.need == 3, "Glori: %d of %d", p->quest.have, p->quest.need);
    caligar(PC)->watch_flag = 7;
    p = open_npc(PC);
    check(quest_of(PC)[55].done == 1 && p->quest.qnr == 56 && p->quest.need == 3, "the obelisks: %s", p->text);

    setup_id(CDR_CALIGARSMITH, F_NOGIVE);
    caligar(PC)->glori_state = 16;
    ch[PC].gold = 600000;
    give_part(IID_CALIGARKEYP1);
    give_part(IID_CALIGARKEYP2);
    give_part(IID_CALIGARKEYP3);
    p = open_npc(PC);
    check(find_choice(p, "Yes, Okay") >= 0 && find_choice(p, "No, not today") >= 0, "the smith: %s", p->text);
    p = choose_label(PC, "No, not today");
    check(ch[PC].gold == 600000 && p->text[0], "not today: %s", p->text);
    open_npc(PC);
    p = choose_label(PC, "Yes, Okay");
    check(ch[PC].gold == 100000 && !has_item(PC, IID_CALIGARKEYP1) && strstr(p->text, "receive a key"), "the key: %s", p->text);
    arkhata(PC)->monk_state = 21;
    ch[PC].gold = 1000000;
    p = open_npc(PC);
    p = choose_label(PC, "Pay 10000g");
    check(ch[PC].gold == 0 && strstr(p->text, "dictionary"), "the dictionary: %s", p->text);

    // a part of the chest's key is no ring
    setup_id(CDR_CALIGARHOMDEN, 0);
    caligar(PC)->homden_state = 4;
    questlog_open(PC, 59);
    give_part(IID_CALIGARPALACEKEYPART);
    p = open_npc(PC);
    check(find_choice(p, "ring") < 0, "no ring: %s", p->text);
    hand(PC, IID_CALIGARPALACEKEYPART);
    check(!quest_of(PC)[59].done && has_item(PC, IID_CALIGARPALACEKEYPART), "he keeps his key part");

    clue(CDR_CALIGARHOMDEN, 0, 10, "but not his signature");
#endif

#ifdef AREA_arkhata
    int n;

    setup_id(CDR_ARKHATACLERK, 0);
    arkhata(PC)->captain_state = 5;
    p = open_npc(PC);
    check(p->quest.qnr == 76 && find_choice(p, "Aye") >= 0, "the clerk: %s", p->text);
    p = choose_label(PC, "Aye");
    check(arkhata(PC)->clerk_state == 5 && find_choice(p, "another watch") >= 0, "the time runs"); // no watch from the stubbed create_item()
    p = choose_label(PC, "another watch");
    check(strstr(p->text, "stopwatch") != NULL, "a watch: %s", p->text);
    give_part(IID_ARKHATA_NOTE3);
    give_part(IID_ARKHATA_NOTE1);
    give_part(IID_ARKHATA_NOTE2);
    open_npc(PC);
    choose_label(PC, "first");
    p = choose_label(PC, "third");
    check(p->quest.have == 3 && arkhata(PC)->clerk_state == 5, "one note left");
    choose_label(PC, "second");
    check(quest_of(PC)[76].done == 1 && arkhata(PC)->clerk_state == 6, "done, whichever note comes last");
    realtime += 10000;
    p = open_npc(PC);
    check(!strstr(p->text, "too late"), "and he isn't late afterwards: %s", p->text);

    // too late: he has another try to offer, again and again, also to who failed long ago
    for (n = 0; n < 3; n++) {
        setup_id(CDR_ARKHATACLERK, 0);
        arkhata(PC)->captain_state = 5;
        arkhata(PC)->clerk_state = n < 2 ? 5 : 6;
        arkhata(PC)->clerk_time = realtime - 10000;
        arkhata(PC)->clerk_bits = 3;
        questlog_open(PC, 76);
        p = open_npc(PC);
        check(!!strstr(p->text, "failed me") == (n < 2) && strstr(p->text, "next transport") && p->quest.qnr == 76 && p->quest.have == 0, "another try: %s", p->text);
        p = choose_label(PC, "Aye");
        check(arkhata(PC)->clerk_state == 5 && arkhata(PC)->clerk_time == realtime, "the time runs again");
        if (n == 0) {
            realtime += 10000;
            p = open_npc(PC);
            check(strstr(p->text, "failed me") && find_choice(p, "Aye") >= 0, "failed twice: %s", p->text);
            choose_label(PC, "Aye");
        }
        give_part(IID_ARKHATA_NOTE1);
        give_part(IID_ARKHATA_NOTE2);
        give_part(IID_ARKHATA_NOTE3);
        open_npc(PC);
        choose_label(PC, "first");
        choose_label(PC, "second");
        choose_label(PC, "third");
        check(quest_of(PC)[76].done == 1 && quest_of(PC)[76].flags == QF_DONE, "done at last");
        p = open_npc(PC);
        check(!strstr(p->text, "next transport"), "and that was it: %s", p->text);
    }

    // a part of the golems' key is no dictionary
    setup_id(DLG_MONK + 3, 0);
    arkhata(PC)->monk_state = 28;
    questlog_open(PC, 78);
    give_part(IID_ARKHATA_AKEY1);
    p = open_npc(PC);
    check(find_choice(p, "dictionary") < 0, "no dictionary: %s", p->text);
    hand(PC, IID_ARKHATA_AKEY1);
    check(!quest_of(PC)[78].done && has_item(PC, IID_ARKHATA_AKEY1), "he keeps his key part");
    give_part(IID_ARKHATA_DICTIONARY);
    open_npc(PC);
    choose_label(PC, "dictionary");
    check(arkhata(PC)->monk_state > 28 && !has_item(PC, IID_ARKHATA_DICTIONARY) && has_item(PC, IID_ARKHATA_AKEY1), "the dictionary goes, the key part stays");

    // Fiona's offer stays open between fights
    setup_id(CDR_FIONA, 0);
    arkhata(PC)->fiona_state = 9;
    p = open_npc(PC);
    check(find_choice(p, "Enter") >= 0 && arkhata(PC)->fiona_state == 9, "Fiona: %s", p->text);

    // each monk takes his own part of the key
    setup_id(DLG_MONK + 2, 0);
    arkhata(PC)->monk_state = 12;
    arkhata(PC)->monk_bits = 5;
    questlog_open(PC, 69);
    give_part(IID_ARKHATA_MONKPART3);
    open_npc(PC);
    choose_label(PC, "part of the key");
    check(quest_of(PC)[69].done == 1 && arkhata(PC)->monk_state == 13, "the third part");
    clue(CDR_JADA, 0, 5, "a name on the hilt: Cerasa");
#endif
}

int main(void) {
    make_world(AREA_NR);

    npc_seconds = 5;
    test_states();
    test_choices();
    test_area();

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
