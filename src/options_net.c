/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The options of a character for his client, see options.h. Commands and
 * skills change them in many places, so nobody has to report a change: the
 * list is made anew now and then and sent when it is another one.
 */

#include <string.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#include "database.h"
#include "drdata.h"
#include "ext.h"
#include "hints.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "starter.h"
#include "tool.h"
#include "options.h"

static struct {
    int cn, serial; // who asked, 0: nobody
    int len;
    unsigned char sent[1 + OPT_MAX * OPTION_SIZE];
} told[MAXPLAYER];

static int load(int cn, struct option_state *s) {
    struct starter_ppd *gifts = set_data(cn, DRD_STARTER_PPD, sizeof(struct starter_ppd));
    struct hints_ppd *tips = set_data(cn, DRD_HINTS_PPD, sizeof(struct hints_ppd));
    struct lostcon_ppd *lost = set_data(cn, DRD_LOSTCON_PPD, sizeof(struct lostcon_ppd));

    if (!gifts || !tips || !lost) return 0;

    s->gifts_off = gifts->off;
    s->hints_off = tips->off;
    s->lost = *lost;
    s->nomove = (ch[cn].flags & CF_NOMOVE) != 0;
    s->warcry = ch[cn].value[1][V_WARCRY] > 0;
    s->shield = ch[cn].value[1][V_MAGICSHIELD] > 0;
    s->pulse = ch[cn].value[1][V_PULSE] > 0;
    s->bless = ch[cn].value[1][V_BLESS] > 0;
    return 1;
}

static void store(int cn, const struct option_state *s) {
    struct starter_ppd *gifts = set_data(cn, DRD_STARTER_PPD, sizeof(struct starter_ppd));
    struct hints_ppd *tips = set_data(cn, DRD_HINTS_PPD, sizeof(struct hints_ppd));
    struct lostcon_ppd *lost = set_data(cn, DRD_LOSTCON_PPD, sizeof(struct lostcon_ppd));

    if (!gifts || !tips || !lost) return;

    gifts->off = s->gifts_off;
    tips->off = s->hints_off;
    *lost = s->lost;
    if (s->nomove) ch[cn].flags |= CF_NOMOVE;
    else ch[cn].flags &= ~CF_NOMOVE;
}

static void tell(int nr, int cn, int always) {
    unsigned char buf[1 + OPT_MAX * OPTION_SIZE];
    struct option_state s;
    int len;

    if (!load(cn, &s)) return;
    len = option_pack(&s, buf);
    if (!always && len == told[nr].len && !memcmp(buf, told[nr].sent, len)) return;
    memcpy(told[nr].sent, buf, len);
    told[nr].len = len;
    ext_send(nr, EXT_SV_OPTIONS, buf, len);
}

void options_receive(int nr, const unsigned char *data, int len) {
    struct option_state s;
    int cn, value;

    if (nr < 1 || nr >= MAXPLAYER || !player[nr] || player[nr]->state != ST_NORMAL) return;
    if (!(cn = player[nr]->cn) || len < 1) return;

    switch (data[0]) {
    case OPTIONS_ASK:
        break;
    case OPTIONS_SET:
        if (len < 4) return;
        value = (short)(data[2] | data[3] << 8);
        if (load(cn, &s) && option_set(&s, data[1], value)) {
            store(cn, &s);
            dlog(cn, 0, "set option %d to %d", data[1], value);
        }
        break;
    default:
        return;
    }
    told[nr].cn = cn;
    told[nr].serial = ch[cn].serial;
    tell(nr, cn, 1);
}

void options_tick(int nr) {
    int cn = player[nr]->cn;

    if (!cn || told[nr].cn != cn || told[nr].serial != ch[cn].serial) return;
    if ((ticker + nr) % (TICKS / 2)) return;
    tell(nr, cn, 0);
}
