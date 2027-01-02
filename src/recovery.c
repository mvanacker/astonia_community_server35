/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Item recovery (Astonia 4), see recovery.h and docs/recovery.md. The rules
 * are in recoveryrule.c.
 */

#include <ctype.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "create.h"
#include "database.h"
#include "drdata.h"
#include "drvlib.h"
#include "ext.h"
#include "log.h"
#include "statistics.h"
#include "bond.h"
#include "talk.h"
#include "tool.h"
#include "recoveryrule.h"
#include "recovery.h"
#include "econ.h"
#include "weaponrule.h"

#define SHORT_LIST 10 // entries /recover shows, the rest with "/recover list"
#define LOOK_TEXT 4000 // ITEMDESC number of look answers, plus what the client sent (0 to 999)
#define REQUESTS_PER_SECOND 8

struct recovery_state {
    int cn, serial; // whose state this is
    int since, requests;
    int cnt, shown[RECOVERY_MAX]; // IDs in the last list in the chat, so its numbers stay valid
};

static struct recovery_state state[MAXPLAYER];

static struct recovery_state *state_of(int cn) {
    int nr = ch[cn].player;
    struct recovery_state *s;

    if (nr < 1 || nr >= MAXPLAYER || !player[nr]) return NULL;
    s = state + nr;
    if (s->cn != cn || s->serial != ch[cn].serial) {
        memset(s, 0, sizeof(*s));
        s->cn = cn;
        s->serial = ch[cn].serial;
    }
    return s;
}

// The character's kept items, without those that are too old. NULL: written
// by a server with another layout, so hands off.
static struct recovery_ppd *kept(int cn) {
    struct recovery_ppd *ppd = set_data(cn, DRD_RECOVERY_PPD, sizeof(struct recovery_ppd));

    if (!ppd) return NULL;
    if (!ppd->format) ppd->format = RECOVERY_FORMAT;
    if (ppd->format != RECOVERY_FORMAT) {
        elog("recovery: %s has items in format %d, this server knows %d", ch[cn].name, ppd->format, RECOVERY_FORMAT);
        return NULL;
    }
    recovery_expire(ppd, time_now);

    return ppd;
}

int recovery_store(int cn, int in, int paid) {
    struct recovery_ppd *ppd;

    if (!(ch[cn].flags & CF_PLAYER) || !recovery_keeps(it + in)) return 0; // no need for a data block
    if ((it[in].flags & IF_BONDTAKE) && it[in].ownerID != ch[cn].ID) return 0; // could not come back
    if (!bond_mine(cn, in) || it[in].armory) return 0;
    if (!(ppd = kept(cn))) return 0;

    return recovery_add(ppd, it + in, paid, time_now);
}

static int free_places(int cn) {
    int n, cnt = 0;

    for (n = 30; n < INVENTORYSIZE; n++)
        if (!ch[cn].item[n]) cnt++;

    return cnt;
}

// Brings the items with these IDs back into the backpack, all or none.
static int take_back(int cn, struct recovery_ppd *ppd, const int *ids, int cnt, int *price) {
    int slots[RECOVERY_MAX], in[RECOVERY_MAX], n, i, res;

    *price = 0;
    if (ch[cn].flags & CF_DEAD) return RECOVERY_NOTNOW;
    if ((res = recovery_check(ppd, ids, cnt, free_places(cn), ch[cn].gold, time_now, slots, price)) != RECOVERY_OK) return res;

    for (i = 0; i < cnt; i++) {
        if (!(in[i] = alloc_item())) break;
        it[in[i]] = ppd->slot[slots[i]].item;
        weaponrule_handless(it + in[i]);
        it[in[i]].flags |= IF_USED;
        it[in[i]].serial = serin++;
        if (!can_carry(cn, in[i], 1)) {
            free_item(in[i]);
            break;
        }
    }
    if (i < cnt) {
        while (i--) free_item(in[i]);
        elog("recovery: could not make %d items for %s", cnt, ch[cn].name);
        return RECOVERY_NOTNOW;
    }

    // From here on nothing can fail. Backpack, purse and the kept items go
    // into the database in one write (save_char), so no step can be lost.
    for (i = 0, n = 30; i < cnt; i++) {
        while (ch[cn].item[n]) n++;
        ch[cn].item[n] = in[i];
        it[in[i]].carried = cn;
        if (it[in[i]].driver) call_item(it[in[i]].driver, in[i], 0, ticker + 1); // as at login
        econ_item(cn, ECON_JUNK, in[i], 1);
        dlog(cn, in[i], "recovered %s (%s), destroyed %d minutes ago", it[in[i]].name, it[in[i]].description, (time_now - ppd->slot[slots[i]].time) / 60);
    }
    if (*price) {
        take_money_for(cn, *price, ECON_JUNK);
        stats_update(cn, 0, -*price);
    }
    recovery_done(ppd, slots, cnt, time_now);
    ch[cn].flags |= CF_ITEMS;

    return RECOVERY_OK;
}

static char *duration(char *buf, int size, int seconds) {
    int nr, days = seconds >= RECOVERY_DAY;

    nr = days ? seconds / RECOVERY_DAY : seconds / 3600;
    if (!days && !nr) snprintf(buf, size, "less than an hour");
    else snprintf(buf, size, "%d %s%s", nr, days ? "day" : "hour", nr == 1 ? "" : "s");

    return buf;
}

// How long to wait: rounded up, so nobody comes back too early
static char *waiting(char *buf, int size, int seconds) {
    int unit = seconds > RECOVERY_DAY ? RECOVERY_DAY : 3600;

    return duration(buf, size, (seconds + unit - 1) / unit * unit);
}

static void say_result(int cn, struct recovery_ppd *ppd, int res, int cnt, int price) {
    char buf[40];

    switch (res) {
    case RECOVERY_OK:
        log_char(cn, LOG_SYSTEM, 0, "\260c1Recovered %d item%s. You can do this again in %d days.", cnt, cnt == 1 ? "" : "s", RECOVERY_PAUSE / RECOVERY_DAY);
        if (price) log_char(cn, LOG_SYSTEM, 0, "You returned the %dG %dS the trash bin paid.", price / 100, price % 100);
        break;
    case RECOVERY_NOTHING:
        log_char(cn, LOG_SYSTEM, 0, "Name the numbers in the list, as in: /recover take 1 3 5-8");
        break;
    case RECOVERY_WAIT:
        log_char(cn, LOG_SYSTEM, 0, "You can recover items again in %s.", waiting(buf, sizeof(buf), recovery_wait(ppd, time_now)));
        break;
    case RECOVERY_GONE:
        log_char(cn, LOG_SYSTEM, 0, "Not all of these can be recovered any more. Type /recover for a new list.");
        break;
    case RECOVERY_TOOMANY:
        log_char(cn, LOG_SYSTEM, 0, "You can recover %d item%s at a time.", RECOVERY_PER_USE, RECOVERY_PER_USE == 1 ? "" : "s");
        break;
    case RECOVERY_NOROOM:
        log_char(cn, LOG_SYSTEM, 0, "You need %d free places in your backpack and have %d.", cnt, free_places(cn));
        break;
    case RECOVERY_NOGOLD:
        log_char(cn, LOG_SYSTEM, 0, "You need %dG %dS: what the trash bin paid for them.", price / 100, price % 100);
        break;
    default:
        log_char(cn, LOG_SYSTEM, 0, "You cannot recover items right now.");
    }
}

static void show_list(int cn, struct recovery_ppd *ppd, struct recovery_state *s, int max) {
    int slots[RECOVERY_MAX], n, wait;
    struct recovery_item *r;
    char buf[40];

    s->cnt = recovery_list(ppd, slots);
    if (!s->cnt) {
        log_char(cn, LOG_SYSTEM, 0, "You have not destroyed anything of value in the last %d days.", RECOVERY_KEEP / RECOVERY_DAY);
        return;
    }
    log_char(cn, LOG_SYSTEM, 0, "\260c5Destroyed items, most valuable first:");
    for (n = 0; n < s->cnt; n++) {
        r = ppd->slot + slots[n];
        s->shown[n] = r->id;
        if (n < max) log_char(cn, LOG_SYSTEM, 0, "%d: %s (%s ago)", n + 1, r->item.description[0] ? r->item.description : r->item.name, duration(buf, sizeof(buf), time_now - r->time));
    }
    if (s->cnt > max) log_char(cn, LOG_SYSTEM, 0, "And %d more: /recover list", s->cnt - max);

    if ((wait = recovery_wait(ppd, time_now))) say_result(cn, ppd, RECOVERY_WAIT, 0, 0);
    else log_char(cn, LOG_SYSTEM, 0, "/recover look 1 describes one, /recover take 1 3 5-8 brings them back. You can do this once every %d days, so take all you want at once.", RECOVERY_PAUSE / RECOVERY_DAY);
}

static const char *word(const char *text, const char *want) {
    int len = strlen(want);

    if (strncasecmp(text, want, len) || (text[len] && !isspace((unsigned char)text[len]))) return NULL;
    for (text += len; isspace((unsigned char)*text); text++);
    return text;
}

void recovery_command(int cn, const char *args) {
    int places[RECOVERY_MAX], ids[RECOVERY_MAX], slots[RECOVERY_MAX], n, cnt, all, price = 0, res;
    struct recovery_state *s;
    struct recovery_ppd *ppd;
    const char *rest;

    if (!(s = state_of(cn))) return;
    if (!(ppd = kept(cn))) {
        say_result(cn, NULL, RECOVERY_NOTNOW, 0, 0);
        return;
    }
    while (isspace((unsigned char)*args)) args++;

    if ((rest = word(args, "take"))) all = 0;
    else if ((rest = word(args, "look"))) all = 1;
    else {
        show_list(cn, ppd, s, word(args, "list") ? RECOVERY_MAX : SHORT_LIST);
        return;
    }

    if (!s->cnt) { // nothing shown yet, or in another area: the list first
        show_list(cn, ppd, s, SHORT_LIST);
        return;
    }
    cnt = recovery_parse(rest, s->cnt, places);
    if (cnt < 1) {
        say_result(cn, ppd, RECOVERY_NOTHING, 0, 0);
        return;
    }
    for (n = 0; n < cnt; n++) ids[n] = s->shown[places[n]];

    if (all) { // look
        cnt = recovery_list(ppd, slots);
        for (n = 0; n < cnt; n++) {
            if (ppd->slot[slots[n]].id != ids[0]) continue;
            look_item(cn, &ppd->slot[slots[n]].item, -1);
            return;
        }
        say_result(cn, ppd, RECOVERY_GONE, 0, 0);
        return;
    }
    res = take_back(cn, ppd, ids, cnt, &price);
    if (res == RECOVERY_OK) s->cnt = 0;
    say_result(cn, ppd, res, cnt, price);
}

static unsigned char *put32(unsigned char *p, unsigned int v) {
    p[0] = v & 255;
    p[1] = (v >> 8) & 255;
    p[2] = (v >> 16) & 255;
    p[3] = v >> 24;
    return p + 4;
}

static int get32(const unsigned char *p) {
    return (int)(p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24);
}

static void send_list(int nr, const struct recovery_ppd *ppd) {
    unsigned char buf[7 + RECOVERY_MAX * (21 + sizeof(ppd->slot[0].item.name))], *p = buf;
    int slots[RECOVERY_MAX], n, len, cnt = recovery_list(ppd, slots);
    const struct recovery_item *r;

    *p++ = RECOVERY_SV_LIST;
    p = put32(p, recovery_wait(ppd, time_now));
    *p++ = RECOVERY_PER_USE;
    *p++ = cnt;
    for (n = 0; n < cnt; n++) {
        r = ppd->slot + slots[n];
        len = strnlen(r->item.name, sizeof(r->item.name));
        p = put32(p, r->id);
        p = put32(p, r->item.sprite);
        p = put32(p, time_now - r->time);
        p = put32(p, r->paid);
        p = put32(p, r->worth);
        *p++ = len;
        memcpy(p, r->item.name, len);
        p += len;
    }
    ext_send(nr, EXT_SV_RECOVERY, buf, p - buf);
}

void recovery_receive(int nr, const unsigned char *data, int len) {
    int ids[EXT_CL_MAX / 4], slots[RECOVERY_MAX], n, cnt, cn, res, price = 0;
    unsigned char answer[3];
    struct recovery_state *s;
    struct recovery_ppd *ppd;

    if (len < 1 || nr < 1 || nr >= MAXPLAYER || !player[nr]) return;
    cn = player[nr]->cn;
    if (cn < 1 || cn >= MAXCHARS || !(ch[cn].flags & CF_PLAYER) || !(s = state_of(cn))) return;

    if (s->since != time_now) {
        s->since = time_now;
        s->requests = 0;
    }
    if (++s->requests > REQUESTS_PER_SECOND) return;
    ppd = kept(cn);

    switch (data[0]) {
    case RECOVERY_CL_LIST:
        if (ppd) send_list(nr, ppd);
        break;
    case RECOVERY_CL_TAKE: // [id u32]...
        cnt = min((len - 1) / 4, (int)ARRAYSIZE(ids));
        for (n = 0; n < cnt; n++) ids[n] = get32(data + 1 + n * 4);
        res = ppd ? take_back(cn, ppd, ids, cnt, &price) : RECOVERY_NOTNOW;
        say_result(cn, ppd, res, cnt, price);
        answer[0] = RECOVERY_SV_RESULT;
        answer[1] = res;
        answer[2] = cnt;
        ext_send(nr, EXT_SV_RECOVERY, answer, sizeof(answer));
        if (ppd) send_list(nr, ppd);
        break;
    case RECOVERY_CL_LOOK: // [id u32][number for the answer u16]
        if (len < 7 || !ppd) return;
        cnt = recovery_list(ppd, slots);
        for (n = 0; n < cnt; n++)
            if (ppd->slot[slots[n]].id == get32(data + 1)) look_item(cn, &ppd->slot[slots[n]].item, LOOK_TEXT + (data[5] + data[6] * 256) % 1000);
        break;
    default:
        break;
    }
}
