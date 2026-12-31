/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Which states of an NPC belong to which quest, see dialogue.h. The states
 * themselves are the drivers' (cameron.c, aston.c): tests/unit/dialogue_test.c
 * plays the drivers in every state against this table.
 */

#include <stdlib.h>

#include "server.h"
#include "drdata.h"
#include "drvlib.h"
#include "death.h"
#include "tool.h"
#include "item_id.h"
#include "quest_exp.h"
#include "cameron.h"
#include "aston.h"
#include "misc2_ppd.h"
#include "military.h"
#include "questlog.h"
#include "dialogue.h"

#define GUILD_MASTER_KILL 16 // check_first_kill() number, see reskin_driver()

static const struct dlg_quest quests[] = {
    // clang-format off
    // driver, quest, from, open, wait, last, skip, item, takes it from-to, money
    {CDR_JAMES, 0, 0, 0, 3, 3, 0, 0, 0, 0, 0, "Visit Lydia in the mage's tower, north of the castle, and ask how she is.", "", NULL},
    {CDR_LYDIA, 0, 0, 0, 4, 4, 0, IID_AREA1_WOODPOTION, 0, 4, 0, "Get Lydia's potion back from the thieves who fled west from the tower.", "A potion", "Hand over the potion."},
    {CDR_GWENDYLON, 1, 0, 0, 5, 5, 0, IID_AREA1_SKELSKULL, 0, 5, MONEY_AREA1_SKULL1, "Find something magical in the old ruin south-east of the tower.", "", "Hand over the skull."},
    {CDR_GWENDYLON, 2, 6, 6, 9, 9, 10, IID_AREA1_WOODSKULL, 6, 9, MONEY_AREA1_SKULL2, "Find the other place with skeletons and bring back the magical item. They might know more in the tavern.", "", "Hand over the second skull."},
    {CDR_GWENDYLON, 3, 10, 10, 12, 12, 13, IID_AREA1_MAGESKULL, 10, 12, MONEY_AREA1_SKULL3, "Find the third skull, adorned with a green jewel.", "", "Hand over the third skull."},
    {CDR_GWENDYLON, 4, 13, 13, 16, 16, 17, IID_AREA1_WARLOCKSKULL, 13, 16, MONEY_AREA1_SKULL4, "Search the mage's tower for the foul magician, kill him and bring back the fourth skull.", "", "Hand over the fourth skull."},
    {CDR_YOAKIN, 5, 0, 2, 4, 4, 0, IID_AREA1_BIGBEAR_TOOTH, 0, 4, MONEY_AREA1_BEARTOOTH, "Kill the huge bear on the path to the city and bring back its teeth.", "", "Hand over the bear's teeth."},
    {CDR_NOOK, 6, 0, 5, 11, 11, 0, IID_AREA1_JESTERCAP, 5, 11, 0, "Hide behind the Brotherhood of Knights at midnight, follow the robber to his hideout and get Nook's cap back.", "", "Hand over the cap."},
    {CDR_GUIWYNN, 7, 0, 0, 5, 5, 0, IID_AREA1_MADPOTION, 0, 5, MONEY_AREA1_MADMAGE1, "Find out what drove the mages mad in the Order, the huge building to the south-east. Bring back anything out of the ordinary.", "", "Hand over the potion."},
    {CDR_GUIWYNN, 8, 6, 6, 8, 8, 11, IID_AREA1_MADNOTE, 6, 8, MONEY_AREA1_MADMAGE2, "Find the recipe of the potion.", "", "Hand over the recipe."},
    {CDR_LOGAIN, 9, 0, 0, 5, 5, 0, IID_AREA1_MADNOTE2, 0, 5, MONEY_AREA1_MADKNIGHT, "Find out where the knights in the Brotherhood, on the eastern edge of town, got their poisoned potions.", "Keys", "Hand over the note."},
    {CDR_RESKIN, 17, 0, 4, 7, 7, 0, 0, 0, 0, 0, "Deal with the new master of the thieves behind the fake wall in the tavern.", "A potion recipe", NULL},

    {CDR_SEYMOUR, 10, 0, 0, 9, 9, 0, IID_AREA2_ZOMBIESKULL1, 9, 9, 0, "Search Loisan's house in Cameron and bring back one of the strange skulls.", "Rank in the Imperial Army", "Hand over the skull."},
    {CDR_SEYMOUR, 11, 10, 10, 11, 11, 12, IID_AREA2_ZOMBIESKULL2, 11, 11, 0, "Search Loisan's house in Aston, on the western side of the street, and bring back a silver skull.", "Army points", "Hand over the silver skull."},
    {CDR_SEYMOUR, 12, 12, 14, 15, 15, 16, IID_AREA2_LOISANNOTE, 15, 15, 0, "Find Loisan, or proof of his whereabouts.", "Army points", "Hand over Loisan's note."},
    {CDR_KELLY, 13, 0, 2, 5, 5, 0, IID_AREA2_CREEPERHEAD, 0, 5, 0, "Slay the huge stone creeper below the park and bring back its head.", "Army points", "Hand over the creeper's head."},
    {CDR_KELLY, 14, 6, 6, 9, 9, 10, 0, 0, 0, 0, "Find the shrines in the underground park. The way in is a hole in the northern part of the forest, in the southern corner of Aston.", "Exp and army points for each shrine", NULL},
    {CDR_KELLY, 15, 10, 14, 15, 16, 19, 0, 0, 0, 0, "Go to the outpost in the swamp north of Aston, speak to Clara and report back.", "Army points", NULL},
    {CDR_KELLY, 60, 17, 20, 25, 25, 26, IID_CALIGARPLAQUE, 25, 25, 500000, "Take Kelly's letter to Gwendylon, find Glori in Caligar and get the Emperor's plaque back.", "", "Hand over the plaque."},
    {CDR_ASTRO2, 16, 0, 0, 4, 4, 0, IID_AREA2_ASTRONOTE, 0, 4, MONEY_AREA3_MOONIES, "Get the astronomer's notes back from the creatures in the telescope garden.", "", "Hand over the notes."},
    {CDR_THOMAS, 18, 0, 0, 1, 0, 0, 0, 0, 0, 0, "Speak to Sir Jones, inside the house.", "", NULL},
    {CDR_SIRJONES, 18, 1, 1, 9, 11, 0, 0, 0, 0, 0, "Slay the toughest creature in the crypt below the Aston graveyard.", "", NULL},
    {CDR_SIRJONES, 19, 12, 12, 14, 14, 14, 0, 0, 0, 0, "Slay the even tougher creature. Its lair is behind the wall in the western corner of the Vampire Lord's room.", "", NULL},
    {CDR_CARLOS, 20, 0, 0, 5, 5, 0, IID_STAFF_DRAGONSTAFF, 0, 5, 0, "Go below the crypt, find out what the noise is and bring back the staff.", "", "Hand over the staff."},
    // clang-format on
};

const struct dlg_quest *dlg_quest_row(int driver, int nr) {
    int n;

    for (n = 0; n < (int)ARRAYSIZE(quests); n++) {
        if (quests[n].driver == driver && !nr--) return quests + n;
    }
    return NULL;
}

int *dlg_state(int cn, int driver) {
    struct area1_ppd *a1 = NULL;
    struct area3_ppd *a3 = NULL;
    struct staffer_ppd *staff;

    switch (driver) {
    case CDR_GWENDYLON:
    case CDR_YOAKIN:
    case CDR_TERION:
    case CDR_JAMES:
    case CDR_NOOK:
    case CDR_LYDIA:
    case CDR_RESKIN:
    case CDR_GUIWYNN:
    case CDR_LOGAIN:
        if (!(a1 = set_data(cn, DRD_AREA1_PPD, sizeof(struct area1_ppd)))) return NULL;
        break;
    case CDR_SEYMOUR:
    case CDR_KELLY:
    case CDR_ASTRO2:
    case CDR_THOMAS:
    case CDR_SIRJONES:
        if (!(a3 = set_data(cn, DRD_AREA3_PPD, sizeof(struct area3_ppd)))) return NULL;
        break;
    }

    switch (driver) {
    case CDR_GWENDYLON:
        return &a1->gwendy_state;
    case CDR_YOAKIN:
        return &a1->yoakin_state;
    case CDR_TERION:
        return &a1->terion_state;
    case CDR_JAMES:
        return &a1->james_state;
    case CDR_NOOK:
        return &a1->nook_state;
    case CDR_LYDIA:
        return &a1->lydia_state;
    case CDR_RESKIN:
        return &a1->reskin_state;
    case CDR_GUIWYNN:
        return &a1->guiwynn_state;
    case CDR_LOGAIN:
        return &a1->logain_state;
    case CDR_SEYMOUR:
        return &a3->seymour_state;
    case CDR_KELLY:
        return &a3->kelly_state;
    case CDR_ASTRO2:
        return &a3->astro2_state;
    case CDR_THOMAS:
    case CDR_SIRJONES:
        return &a3->crypt_state;
    case CDR_CARLOS:
        if (!(staff = set_data(cn, DRD_STAFFER_PPD, sizeof(struct staffer_ppd)))) return NULL;
        return &staff->carlos_state;
    }
    return NULL;
}

int *dlg_seen_timer(int cn, int driver) {
    struct area1_ppd *a1;

    if (!(a1 = set_data(cn, DRD_AREA1_PPD, sizeof(struct area1_ppd)))) return NULL;

    switch (driver) {
    case CDR_GWENDYLON:
        return &a1->gwendy_seen_timer;
    case CDR_YOAKIN:
        return &a1->yoakin_seen_timer;
    case CDR_LYDIA:
        return &a1->lydia_seen_timer;
    case CDR_RESKIN:
        return &a1->reskin_seen_timer;
    case CDR_GUIWYNN:
        return &a1->guiwynn_seen_timer;
    case CDR_LOGAIN:
        return &a1->logain_seen_timer;
    }
    return NULL;
}

// Do other quests or the driver's own level checks hold the NPC back?
static int held_back(int cn, const struct dlg_quest *q, int state) {
    struct area1_ppd *a1;
    struct area3_ppd *a3;

    if (!(a1 = set_data(cn, DRD_AREA1_PPD, sizeof(struct area1_ppd)))) return 1;
    if (!(a3 = set_data(cn, DRD_AREA3_PPD, sizeof(struct area3_ppd)))) return 1;

    switch (q->qnr) {
    case 0:
        return q->driver == CDR_JAMES && a1->lydia_state >= 6; // they have helped her already
    case 5:
        return a1->logain_state < 6;
    case 6:
        return a1->gwendy_state < 13;
    case 7:
        return a1->gwendy_state < 17;
    case 9:
        return a1->guiwynn_state < 11;
    case 17:
        if (state < 1 && (a1->gwendy_state < 6 || a1->terion_state < 4)) return 1;
        return state < 4 && a1->logain_state <= 8;
    case 13:
        return state < 2 && a3->seymour_state < 16;
    case 15:
        return state < 14 && ch[cn].level < 22;
    case 60:
        return state < 20 && ch[cn].level < 56;
    case 18:
        return q->driver == CDR_THOMAS && ch[cn].level <= 18;
    }
    return 0;
}

int dlg_blocked(int cn, const struct dlg_quest *q) {
    int *state = dlg_state(cn, q->driver);

    if (!state) return 1;
    // already started; but Yoakin starts over in the middle when he hasn't seen them for a while
    if (*state > q->open && !(q->qnr == 5 && *state == 3)) return 0;

    return held_back(cn, q, *state);
}

int dlg_ready(int cn, const struct dlg_quest *q) {
    struct area3_ppd *a3;

    if (q->item) return 0;
    if (q->qnr == 17) return check_first_kill(cn, GUILD_MASTER_KILL);
    if (!(a3 = set_data(cn, DRD_AREA3_PPD, sizeof(struct area3_ppd)))) return 0;

    switch (q->qnr) {
    case 14:
        return a3->kelly_found1 + a3->kelly_found2 + a3->kelly_found3 > a3->kelly_found_cnt || a3->kelly_found_cnt == 3;
    case 15:
        return a3->clara_state >= 5 || a3->kelly_state == 16;
    case 18:
        return q->driver == CDR_SIRJONES && a3->crypt_state >= 10 && a3->crypt_state <= 11;
    }
    return 0;
}

void dlg_progress(int cn, const struct dlg_quest *q, int *have, int *need) {
    struct area3_ppd *a3;

    *need = 1;
    if (q->item) *have = has_item(cn, q->item) ? 1 : 0;
    else *have = dlg_ready(cn, q) ? 1 : 0;

    if (q->qnr == 14 && (a3 = set_data(cn, DRD_AREA3_PPD, sizeof(struct area3_ppd)))) {
        *have = a3->kelly_found1 + a3->kelly_found2 + a3->kelly_found3;
        *need = 3;
    }
}

int dlg_takes(const struct dlg_quest *q, int state) {
    return q->item && state >= q->give_from && state <= q->give_to;
}

// the driver steps over a quest that is done when it gets to it
static int skipped(int cn, const struct dlg_quest *q, int state) {
    if (!q->skip || state > q->open) return 0;
    if (q->qnr == 60) return questlog_count(cn, 60) > 0;
    return questlog_isdone(cn, q->qnr);
}

const struct dlg_quest *dlg_current(int cn, int driver) {
    const struct dlg_quest *q;
    int n, state, *statep;

    if (!(statep = dlg_state(cn, driver))) return NULL;
    state = *statep;

    for (n = 0; (q = dlg_quest_row(driver, n)); n++) {
        if (state < q->from || state > q->last) continue;
        if (skipped(cn, q, state) && !held_back(cn, q, state)) {
            state = q->skip;
            continue;
        }
        return q;
    }
    return NULL;
}

int dlg_last_line(int driver, int state) {
    if (driver == CDR_JAMES && state == 5) return 4; // advice
    if (driver == CDR_LYDIA && state == 7) return 6; // go and see her father
    if (driver == CDR_GWENDYLON && state == 18) return 17;
    if (driver == CDR_SEYMOUR && state == 17) return 16; // go and see Kelly
    if (driver == CDR_SIRJONES && state == 5) return 4; // his question
    if (driver == CDR_SIRJONES && state == 7) return 6; // his better offer
    return -1;
}

char *dlg_opener(int driver) {
    if (driver == CDR_RUBY) return "repeat";
    if (driver == CDR_MILITARY_MASTER) return "repeat";
    if (driver == CDR_PROFESSOR) return "teach";
    if (driver == CDR_RESPEC) return "unlearn";
    if (driver == CDR_GEARSMITH) return "repeat";
    return NULL;
}

int dlg_stories(int driver, int state) {
    if (driver == CDR_TERION) return 1;
    return driver == CDR_NOOK && state >= 12 && state <= 15;
}

static int useful(int cn, int npc) {
    int *state;

    switch (ch[npc].driver) {
    case CDR_JAMES: // advice
    case CDR_RESPEC:
    case CDR_GEARSMITH:
    case CDR_RUBY:
    case CDR_MILITARY_MASTER:
    case CDR_MILITARY_ADVISOR:
    case CDR_GATE_WELCOME:
    case CDR_PROFESSOR:
    case CDR_BANK:
    case CDR_TRADER:
    case CDR_ARENAMANAGER:
    case CDR_CLUBMASTER:
    case CDR_CLANMASTER:
        return 1;
    case CDR_RESKIN: // buys ingredients
        return (state = dlg_state(cn, CDR_RESKIN)) && *state >= 3;
    case CDR_KELLY: // pays for swamp beast heads
        return (state = dlg_state(cn, CDR_KELLY)) && *state >= 17 && *state <= 19;
    case CDR_GWENDYLON:
        return has_item(cn, IID_CALIGARLETTER);
    }
    return 0;
}

int dlg_marker(int cn, int npc, int *flags) {
    const struct dlg_quest *q;
    struct military_ppd *mil;
    int state = 0, minlevel, maxlevel;

    *flags = 0;
    if (ch[npc].flags & (CF_PLAYER | CF_DEAD)) return DLG_MARK_NONE;

    if ((q = dlg_current(cn, ch[npc].driver))) {
        state = *dlg_state(cn, q->driver);

        if (state >= q->wait && questlog_isdone(cn, q->qnr)) q = NULL; // done, but the NPC has nothing new
    }

    if (q && q->item && has_item(cn, q->item) && (dlg_takes(q, state) || dlg_takes(q, q->open) || !dlg_blocked(cn, q))) return DLG_MARK_HANDIN;

    if (q && !dlg_blocked(cn, q)) {
        if (dlg_ready(cn, q)) return DLG_MARK_HANDIN;
        if (state >= q->wait) return DLG_MARK_WAITING;

        questlog_levels(q->qnr, &minlevel, &maxlevel);
        if (ch[cn].level < minlevel) *flags |= DLG_MARKF_LEVEL;
        return DLG_MARK_QUEST;
    }

    if (ch[npc].driver == CDR_MILITARY_MASTER && (mil = set_data(cn, DRD_MILITARY_PPD, sizeof(struct military_ppd))) && mil->mis.count)
        return mission_solved(&mil->mis) ? DLG_MARK_HANDIN : DLG_MARK_WAITING;

    if (ch[npc].store) return DLG_MARK_MERCHANT;
    if (useful(cn, npc)) return DLG_MARK_USEFUL;

    return DLG_MARK_NONE;
}
