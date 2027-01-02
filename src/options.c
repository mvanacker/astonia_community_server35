/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The rules of the options a player can switch, see options.h.
 */

#include <strings.h>

#include "options.h"

static int add(struct option *opt, int cnt, int id, int type, int value, int low, int high) {
    opt[cnt].id = id;
    opt[cnt].type = type;
    opt[cnt].value = value;
    opt[cnt].low = low;
    opt[cnt].high = high;
    return cnt + 1;
}

static int onoff(struct option *opt, int cnt, int id, int on) {
    return add(opt, cnt, id, OPT_SWITCH, on != 0, 0, 1);
}

int option_list(const struct option_state *s, struct option opt[OPT_MAX]) {
    int n = 0;

    n = onoff(opt, n, OPT_GIFTS, !s->gifts_off);
    n = onoff(opt, n, OPT_HINTS, !s->hints_off);
    n = add(opt, n, OPT_MAXLAG, OPT_NUMBER, s->lost.maxlag ? s->lost.maxlag : MAXLAG_NORMAL, MAXLAG_LOW, MAXLAG_HIGH);
    n = onoff(opt, n, OPT_LIFE, !s->lost.nolife);
    n = onoff(opt, n, OPT_MANA, !s->lost.nomana);
    n = onoff(opt, n, OPT_COMBO, !s->lost.nocombo);
    n = onoff(opt, n, OPT_RECALL, !s->lost.norecall);
    if (s->warcry) n = onoff(opt, n, OPT_WARCRY, !s->lost.nowarcry);
    if (s->shield) n = onoff(opt, n, OPT_SHIELD, !s->lost.noshield);
    if (s->pulse) n = onoff(opt, n, OPT_PULSE, !s->lost.nopulse);
    if (s->bless) n = onoff(opt, n, OPT_AUTOBLESS, s->lost.autobless);
    if (s->pulse) n = onoff(opt, n, OPT_AUTOPULSE, s->lost.autopulse);
    n = onoff(opt, n, OPT_AUTOTURN, s->lost.autoturn);
    n = onoff(opt, n, OPT_FOLLOW, !s->nomove);

    return n;
}

int option_set(struct option_state *s, int id, int value) {
    struct option opt[OPT_MAX];
    int n, cnt = option_list(s, opt);

    for (n = 0; n < cnt && opt[n].id != id; n++);
    if (n == cnt || value < opt[n].low || value > opt[n].high) return 0;

    switch (id) {
    case OPT_GIFTS:
        s->gifts_off = !value;
        break;
    case OPT_HINTS:
        s->hints_off = !value;
        break;
    case OPT_MAXLAG:
        s->lost.maxlag = value;
        break;
    case OPT_LIFE:
        s->lost.nolife = !value;
        break;
    case OPT_MANA:
        s->lost.nomana = !value;
        break;
    case OPT_COMBO:
        s->lost.nocombo = !value;
        break;
    case OPT_RECALL:
        s->lost.norecall = !value;
        break;
    case OPT_WARCRY:
        s->lost.nowarcry = !value;
        break;
    case OPT_SHIELD:
        s->lost.noshield = !value;
        break;
    case OPT_PULSE:
        s->lost.nopulse = !value;
        break;
    case OPT_AUTOBLESS:
        s->lost.autobless = value;
        break;
    case OPT_AUTOPULSE:
        s->lost.autopulse = value;
        break;
    case OPT_AUTOTURN:
        s->lost.autoturn = value;
        break;
    case OPT_FOLLOW:
        s->nomove = !value;
        break;
    default:
        return 0;
    }
    return 1;
}

static unsigned char *put16(unsigned char *p, int v) {
    p[0] = v & 255;
    p[1] = (v >> 8) & 255;
    return p + 2;
}

int option_pack(const struct option_state *s, unsigned char buf[1 + OPT_MAX * OPTION_SIZE]) {
    struct option opt[OPT_MAX];
    int n, cnt = option_list(s, opt);
    unsigned char *p = buf;

    *p++ = cnt;
    for (n = 0; n < cnt; n++) {
        *p++ = opt[n].id;
        *p++ = opt[n].type;
        p = put16(p, opt[n].value);
        p = put16(p, opt[n].low);
        p = put16(p, opt[n].high);
    }
    return p - buf;
}
