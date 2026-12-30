/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Kinds of pentagram demons: the game's side, see demonkind.h.
 */

#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "create.h"
#include "drdata.h"
#include "sector.h"
#include "demonkind.h"

void demonkind_make(int cn, int kind) {
    struct demonkind_data *dat;

    if (kind < DEMONKIND_NONE || kind >= DEMONKINDS) return;
    if (!(dat = set_data(cn, DRD_DEMONKIND, sizeof(struct demonkind_data)))) return;
    if (dat->kind) return; // the values are changed once

    dat->kind = kind;
    demonkind_values(kind, ch[cn].value[1]);
    update_char(cn);
    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
    ch[cn].mana = ch[cn].value[0][V_MANA] * POWERSCALE;
    ch[cn].sprite = demonkind_rule[kind].sprite;
    set_sector(ch[cn].x, ch[cn].y);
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
    if (ch[cn].flags & CF_PLAYER) return NULL;
    return get_data(cn, DRD_DEMONKIND, sizeof(struct demonkind_data));
}

int demonkind_of(int cn) {
    struct demonkind_data *dat = data_of(cn);

    return dat ? dat->kind : DEMONKIND_NONE;
}

int demonkind_score(int cn, int score) {
    return demonkind_worth(demonkind_of(cn), score);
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
    if (!player[nr] || len < 1 || player[nr]->knows_kinds == (data[0] != 0)) return;

    player[nr]->knows_kinds = data[0] != 0;
    player_reset_map_cache(nr); // send what is in view again
}
