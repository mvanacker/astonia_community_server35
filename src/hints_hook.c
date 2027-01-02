/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * When the hints for newcomers come, see hints.h.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "server.h"
#include "aston.h"
#include "area.h"
#include "cameron.h"
#include "create.h"
#include "database.h"
#include "date.h"
#include "dialogue.h"
#include "drdata.h"
#include "drvlib.h"
#include "log.h"
#include "questlog.h"
#include "see.h"
#include "skill.h"
#include "talk.h"
#include "tool.h"
#include "hints.h"

#define ANY_LEVEL 20 // strong enough for all of them but the first
#define PAUSE 20 // seconds between two hints
#define PAUSE_FIGHT 5 // the same for one that can't wait
#define QUIET (60 * 3)
#define SIGHT 10 // tiles around the player in which enemies count
#define TOGETHER 5 // so close two enemies come as a pair
#define TORCHES 5 // given in a character's life

static struct hints_ppd *ppd_of(int cn) {
    return set_data(cn, DRD_HINTS_PPD, sizeof(struct hints_ppd));
}

static int hero_of(int cn) {
    return ch[cn].flags & CF_WARRIOR ? HINT_FIGHTER : HINT_MAGE;
}

static int show(int cn, struct hints_ppd *p, unsigned int moments) {
    int nr = hint_pick(p, ch[cn].level, hero_of(cn), moments);

    if (nr < 0) return 0;
    hint_mark(p, nr);
    p->last = realtime;
    if (hint[nr].moment & HN_LOGIN) log_char(cn, LOG_SYSTEM, 0, hint[nr].text, ch[cn].name);
    else log_char(cn, LOG_SYSTEM, 0, "%s", hint[nr].text);
    return 1;
}

static int is_threat(int cn, int co) {
    return !(ch[co].flags & (CF_PLAYER | CF_PLAYERLIKE | CF_DEAD)) && ch[co].driver == CDR_SIMPLEBADDY && ch[co].level + 2 >= ch[cn].level && can_attack(cn, co) && char_see_char(cn, co);
}

static int sees_pair(int cn) {
    int x, y, n, co, cnt = 0, foe[16];

    for (y = max(1, ch[cn].y - SIGHT); y <= min(MAXMAP - 2, ch[cn].y + SIGHT); y++) {
        for (x = max(1, ch[cn].x - SIGHT); x <= min(MAXMAP - 2, ch[cn].x + SIGHT); x++) {
            if (!(co = map[x + y * MAXMAP].ch) || !is_threat(cn, co)) continue;
            for (n = 0; n < cnt; n++)
                if (max(abs(ch[foe[n]].x - x), abs(ch[foe[n]].y - y)) <= TOGETHER) return 1;
            if (cnt < (int)ARRAYSIZE(foe)) foe[cnt++] = co;
        }
    }
    return 0;
}

// In the dark he needs a torch in his hand. Whoever has none gets one, a few times.
static unsigned int dark(int cn, struct hints_ppd *p) {
    int n, in, right;

    n = ch[cn].x + ch[cn].y * MAXMAP;
    if (map[n].light >= 8 || (dlight * map[n].dlight) / 256 >= 8) return 0;

    if ((in = ch[cn].item[WN_LHAND]) && it[in].driver == IDR_TORCH) return it[in].drdata[0] ? 0 : HN_DARK_HAND;
    for (n = 30; n < INVENTORYSIZE; n++)
        if ((in = ch[cn].item[n]) && it[in].driver == IDR_TORCH) return HN_DARK_BAG;

    if (p->torches >= TORCHES) return 0;
    if (!(in = create_item("torch"))) return 0;
    right = ch[cn].item[WN_RHAND];
    if (!ch[cn].item[WN_LHAND] && !(right && (it[right].flags & IF_WNTWOHANDED))) {
        ch[cn].item[WN_LHAND] = in;
        it[in].carried = cn;
        ch[cn].flags |= CF_ITEMS;
        dlog(cn, in, "took torch from hints");
        log_char(cn, LOG_SYSTEM, 0, "There is a torch in your hand now.");
        p->torches++;
        return HN_DARK_GIVEN;
    }
    if (!give_char_item(cn, in)) {
        destroy_item(in);
        return 0;
    }
    log_char(cn, LOG_SYSTEM, 0, "There is a torch in your backpack now.");
    p->torches++;
    return HN_DARK_BAG;
}

static int can_raise(int cn) {
    static const int main_skill[] = {V_SWORD, V_TWOHAND, V_ATTACK, V_PARRY, V_FLASH, V_MAGICSHIELD};
    int n, v;

    for (n = 0; n < (int)ARRAYSIZE(main_skill); n++)
        if ((v = ch[cn].value[1][main_skill[n]]) && ch[cn].exp - ch[cn].exp_used >= raise_cost(main_skill[n], v)) return 1;
    return 0;
}

static int near_chest(int cn) {
    int x = ch[cn].x, y = ch[cn].y;

    return areaID == 1 && ((x >= 74 && x <= 78 && y >= 148 && y <= 152) || (x >= 196 && x <= 201 && y >= 160 && y <= 166));
}

static int has_quest(int cn) {
    int n;

    for (n = 0; n < MAXQUEST; n++)
        if (questlog_isopen(cn, n)) return 1;
    return 0;
}

static int has_potion(int cn) {
    int n, in;

    for (n = 30; n < INVENTORYSIZE; n++)
        if ((in = ch[cn].item[n]) && it[in].driver == IDR_POTION && it[in].drdata[1]) return 1;
    return 0;
}

static unsigned int moments(int cn, struct hints_ppd *p) {
    struct area1_ppd *a1 = set_data(cn, DRD_AREA1_PPD, sizeof(struct area1_ppd));
    unsigned int now = 0;
    int section;

    if (realtime - ch[cn].login_time < PAUSE) now |= HN_LOGIN;
    if (has_quest(cn)) now |= HN_QUEST;
    else if (areaID == 1 && !questlog_count(cn, 0) && realtime - ch[cn].login_time > 60) now |= HN_IDLE;
    if (areaID == 1 && a1 && dlg_aston_word(cn, a1->logain_state)) now |= HN_ASTON;
    if (questlog_count(cn, 4) > 0) now |= HN_REDO;

    now |= dark(cn, p);

    section = get_section(ch[cn].x, ch[cn].y);
    if (areaID == 1 && (section < 55 || section > 57)) {
        now |= HN_WOODS;
        if (ch[cn].value[1][V_WARCRY]) now |= HN_WARCRY;
        if (ch[cn].value[1][V_BLESS] && ch[cn].value[1][V_MAGICSHIELD]) now |= HN_BLESS;
        if (ch[cn].value[1][V_FLASH]) now |= HN_FLASH;
    }

    if (ch[cn].merchant) now |= HN_SHOP;
    if (near_chest(cn)) now |= HN_CHEST;
    if (p->holds && realtime - p->holds > 30) now |= HN_HOLDS;
    if (can_raise(cn)) now |= HN_RAISE;
    if (realtime - p->last > QUIET) {
        now |= HN_QUIET;
        if (has_potion(cn)) now |= HN_POTION;
    }
    return now;
}

void hints_check(int cn) {
    struct hints_ppd *p = ppd_of(cn);

    if (!p) return;
    if (!ch[cn].citem) p->holds = 0;
    else if (!p->holds) p->holds = realtime;
    if (p->off || hint_pick(p, ANY_LEVEL, hero_of(cn), ~0u) < 0) return;

    if (realtime - ch[cn].login_time < 5) { // let him look around first
        p->last = ch[cn].login_time - PAUSE / 2;
        return;
    }
    if (realtime - p->last > PAUSE_FIGHT && hint_pick(p, ch[cn].level, hero_of(cn), HN_PAIR) >= 0 && sees_pair(cn) && show(cn, p, HN_PAIR)) return;
    if (realtime - p->last > PAUSE) show(cn, p, moments(cn, p));
}

// What can't wait for its turn: cn just saw it.
void hints_moment(int cn, unsigned int moment) {
    struct hints_ppd *p = ppd_of(cn);

    if (p && realtime - p->last > PAUSE / 2) show(cn, p, moment);
}

void hints_cmd(int cn, char *cmd) {
    struct hints_ppd *p = ppd_of(cn);
    int torches;

    if (!p) return;
    while (isspace(*cmd)) cmd++;

    if (!strncasecmp(cmd, "on", 2)) {
        p->off = 0;
        log_char(cn, LOG_SYSTEM, 0, "Hints are on. Each comes once.");
    } else if (!strncasecmp(cmd, "off", 3)) {
        p->off = 1;
        log_char(cn, LOG_SYSTEM, 0, "Hints are off.");
    } else if (!strncasecmp(cmd, "reset", 5)) {
        torches = p->torches; // no more free torches for that
        bzero(p, sizeof(*p));
        p->torches = torches;
        log_char(cn, LOG_SYSTEM, 0, "All hints will come once more.");
    } else log_char(cn, LOG_SYSTEM, 0, "/hints off, /hints on, or /hints reset.");
}
