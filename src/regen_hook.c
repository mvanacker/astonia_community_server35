/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Regeneration out of combat: the game's side, see regen.h.
 */

#include <stdlib.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "ext.h"
#include "regen.h"
#include "drdata.h"
#include "drvlib.h"
#include "preconnect_logic.h"

struct seam_ppd {
    int fight, pvp; // ticks his regeneration still waits
    int busy; // ticks since regen_ticker
    int left; // unix time he left, 0: nothing carried
};

static struct regen_mark marks[TOTAL_MAXCHARS];

static struct regen_mark *mark_of(int cn) {
    struct regen_mark *mark = marks + cn;

    if (mark->serial != ch[cn].serial) {
        mark->serial = ch[cn].serial;
        mark->fight = mark->pvp = 0;
    }
    return mark;
}

static int is_char(int cn) {
    return cn > 0 && cn < MAXCHARS && ch[cn].flags;
}

void regen_reset(int cn) {
    if (!is_char(cn)) return;
    marks[cn].serial = ch[cn].serial;
    marks[cn].fight = marks[cn].pvp = 0;
    regen_note(marks + cn, ticker, 0);
}

void regen_carry(int cn) {
    struct seam_ppd *ppd = set_data(cn, DRD_SEAM_PPD, sizeof(struct seam_ppd));
    struct regen_mark *mark;

    if (!ppd || !is_char(cn)) return;
    mark = mark_of(cn);
    ppd->fight = max(0, mark->fight - ticker);
    ppd->pvp = max(0, mark->pvp - ticker);
    ppd->busy = max(0, ticker - ch[cn].regen_ticker);
    ppd->left = time_now;
}

void regen_arrive(int cn, int seam) {
    struct seam_ppd *ppd = get_data(cn, DRD_SEAM_PPD, sizeof(struct seam_ppd));
    int since;

    if (!ppd || !ppd->left) return;
    if (seam && is_char(cn)) {
        since = max(0, time_now - ppd->left - 1); // whole seconds only: in doubt he waits
        marks[cn].fight = marks[cn].pvp = 0;
        if (ppd->fight > 0) marks[cn].fight = ticker + pc_carry_ticks(ppd->fight, since, TICKS, REGEN_TIME_PVP);
        if (ppd->pvp > 0) marks[cn].pvp = ticker + pc_carry_ticks(ppd->pvp, since, TICKS, REGEN_TIME_PVP);
        ch[cn].regen_ticker = ticker - min(ppd->busy, REGEN_TIME + 1);
    }
    ppd->left = 0;
}

void regen_fight(int cn, int co) {
    int pvp = is_char(cn) && is_char(co) && cn != co && (ch[cn].flags & CF_PLAYER) && (ch[co].flags & CF_PLAYER);

    if (is_char(cn)) regen_note(mark_of(cn), ticker, pvp);
    if (is_char(co)) regen_note(mark_of(co), ticker, pvp);
}

void regen_chase(int cn, int co) {
    if (!is_char(cn) || !is_char(co)) return;
    regen_note(mark_of(co), ticker, 0);
}

int regen_is_free(int cn) {
    return is_char(cn) && regen_state(mark_of(cn), ticker) == REGEN_FREE;
}

// Paid by the tick, not by the action: act_idle() pays whole actions when
// they end, which would make the rate depend on how long a step takes. So
// it leaves the hp and mana of players to us, and nothing is paid twice
// when an order cuts an idle action short (wake() in player_driver.c).
void regen_tick(int cn) {
    int co, m, full;

    if (!(ch[cn].flags & CF_PLAYER) || (ch[cn].flags & CF_DEAD)) return;

    if (regen_action_hostile(ch[cn].action)) regen_note(mark_of(cn), ticker, 0);
    if (regen_action_help(ch[cn].action) && (co = ch[cn].act1) != cn && is_char(co)) regen_note_help(mark_of(cn), mark_of(co));

    if (regen_state(mark_of(cn), ticker) != REGEN_FREE) return;

    if (ch[cn].x < 1 || ch[cn].x > MAXMAP - 2 || ch[cn].y < 1 || ch[cn].y > MAXMAP - 2) return;
    m = ch[cn].x + ch[cn].y * MAXMAP;
    if (map[m].flags & MF_NOREGEN) return;

    full = ch[cn].value[0][V_HP] * POWERSCALE;
    if (ch[cn].hp < full && areaID != 33) {
        ch[cn].hp = min(full, ch[cn].hp + regen_per_tick(ch[cn].value[0][V_REGENERATE]));
        ch[cn].flags |= CF_SMALLUPDATE;
    }

    full = ch[cn].value[0][V_MANA] * POWERSCALE;
    if (ch[cn].mana < full) {
        ch[cn].mana = min(full, ch[cn].mana + regen_per_tick(ch[cn].value[0][V_MEDITATE]));
        ch[cn].flags |= CF_SMALLUPDATE;
    }
}

void regen_send(int nr) {
    unsigned char state;
    int cn;

    if (!player[nr] || player[nr]->client_version < EXT_PROTOCOL) return;
    if (!is_char(cn = player[nr]->cn)) return;

    state = regen_state(mark_of(cn), ticker);
    if (state == player[nr]->combat_sent) return;

    if (!ext_send(nr, EXT_SV_COMBAT, &state, 1)) return;
    if (!player[nr]) return; // psend() may drop the player
    player[nr]->combat_sent = state;
}
