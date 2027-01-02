/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Kinds of pentagram demons: the game's side, see demonkind.h.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "create.h"
#include "drdata.h"
#include "drvlib.h"
#include "sector.h"
#include "telemetry.h"
#include "tool.h"
#include "death.h"
#include "demonkind.h"

int pents_dense = 1; // server.c sets it from the config
int party_pents = 1; // this too

int pents_dense_here(void) {
    return pents_dense && pent_area(areaID);
}

void demonkind_make(int cn, int kind) {
    struct demonkind_data *dat;

    if (kind < DEMONKIND_NONE || kind >= DEMONKINDS) return;
    if (kind == DEMONKIND_CASTER && !ch[cn].value[1][V_FIRE]) kind = DEMONKIND_ICE;
    if (!(dat = set_data(cn, DRD_DEMONKIND, sizeof(struct demonkind_data)))) return;
    if (dat->kind) return; // the values are changed once

    dat->kind = kind;
    demonkind_values(kind, ch[cn].value[1]);
    update_char(cn);
    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
    ch[cn].mana = ch[cn].value[0][V_MANA] * POWERSCALE;
    ch[cn].sprite = demonkind_sprite(ch[cn].sprite, kind);
    set_sector(ch[cn].x, ch[cn].y);
}

void demonkind_boss(int cn) {
    demonkind_make(cn, DEMONKIND_BIG);
    ch[cn].value[1][V_HP] = ch[cn].value[1][V_HP] * HELLBOSS_HEALTH / 100;
    update_char(cn);
    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
}

void demonkind_mates(const int *cn, int cnt) {
    struct demonkind_data *dat;
    int n, m, slot;

    for (n = 0; n < cnt; n++) {
        if (!(dat = set_data(cn[n], DRD_DEMONKIND, sizeof(struct demonkind_data)))) continue;
        for (m = slot = 0; m < cnt && slot < DEMONKIND_GROUP - 1; m++) {
            if (m == n) continue;
            dat->mate[slot] = cn[m];
            dat->serial[slot++] = ch[cn[m]].serial;
        }
    }
}

static struct demonkind_data *data_of(int cn) {
    if (ch[cn].driver != CDR_PENTER && ch[cn].driver != CDR_MISSIONLORD) return NULL;
    return get_data(cn, DRD_DEMONKIND, sizeof(struct demonkind_data));
}

int demonkind_of(int cn) {
    struct demonkind_data *dat = data_of(cn);

    return dat ? dat->kind : DEMONKIND_NONE;
}

int demonkind_score(int cn, int score, int killer) {
    int kind = demonkind_of(cn);

    return kind ? demonkind_exp(kind, ch[cn].level, killer) : score;
}

int demonkind_counts(int cn) {
    struct demonkind_data *dat = data_of(cn);
    int n, co;

    if (!dat) return 1;

    for (n = 0; n < DEMONKIND_GROUP - 1; n++) {
        if (!(co = dat->mate[n])) continue;
        if (ch[co].flags && !(ch[co].flags & CF_DEAD) && ch[co].serial == dat->serial[n]) return 0;
    }
    return 1;
}

void demonkind_knows(int nr, const unsigned char *data, int len) {
    int knows;

    if (!player[nr] || len < 1) return;
    knows = min(data[0], KNOWS_MOST);
    if (player[nr]->knows_kinds == knows) return;

    player[nr]->knows_kinds = knows;
    player_reset_map_cache(nr); // send what is in view again
}

static struct pentstat {
    int swings, hits, kills, groups, more, levels, exp;
} pents;

void pentstat_swing(int cn, int co, int dam, int direct) {
    if (ch[co].driver != CDR_PENTER || !(ch[cn].flags & CF_PLAYER)) return;
    if (direct) pents.swings++;
    if (dam) pents.hits++;
}

void pentstat_kill(int cn, int killer) {
    if (ch[cn].driver != CDR_PENTER || !(ch[killer].flags & CF_PLAYER)) return;
    pents.kills++;
    pents.levels += ch[cn].level;
    pents.exp += kill_score(cn, killer);
    if (demonkind_counts(cn)) pents.groups++;
}

void pentstat_more(void) {
    pents.more++;
}

void pentstat_flush(void) {
    if (!pents.kills) return;
    tel("pents", "dense=%d players=%d kills=%d groups=%d more=%d swings=%d hits=%d demon=%d exp=%d", pents_dense, online, pents.kills, pents.groups, pents.more, pents.swings, pents.hits, pents.levels / pents.kills, pents.exp);
    memset(&pents, 0, sizeof(pents));
}

void pentstat_tick(void) {
    if (ticker % (TICKS * 60) == 0) pentstat_flush();
}

int demonkind_special(int level) {
    return RANDOM(DENSE_ANYSLOT) ? 0 : demonkind_anyslot(level);
}

int demonkind_anyslot(int level) {
    return create_special_item_any(demonkind_tier(level), 10000, level);
}

int demonkind_armor(int level) {
    return RANDOM(DENSE_GEAR) ? 0 : demonkind_piece(level);
}

// Demon armor of Astonia 3, looks more than protection (zones/generic/demonskin.itm).
int demonkind_piece(int level) {
    static const char *const piece[] = {"sleeves", "leggings", "helmet", "armor", "bracelet", "trousers", "hat", "vest", "earrings", "earrings", "boots", "boots"};
    char name[80];

    snprintf(name, sizeof(name), "demon_%s%d", piece[RANDOM(ARRAYSIZE(piece))], demonkind_gear(level));
    return create_item(name);
}
