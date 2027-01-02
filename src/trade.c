/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Trade between two players (Astonia 4), the game's side. See trade.h.
 *
 * A trade belongs to two characters and is found by them, never by a number a
 * client sends. standing() says whether they may trade at all and compare()
 * whether everything on offer is still there and the same; both are asked
 * every tick and before every step. Nothing leaves a backpack before both have
 * confirmed, so a trade that ends in any other way has nothing to put back.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#include "date.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "database.h"
#include "drvlib.h"
#include "exchange.h"
#include "ext.h"
#include "ignore.h"
#include "log.h"
#include "los.h"
#include "mem.h"
#include "regen.h"
#include "see.h"
#include "skill.h"
#include "talk.h"
#include "telemetry.h"
#include "tool.h"
#include "traderule.h"
#include "trade.h"

#define HELLO 1 // version of the window a client must have
#define LOOK_TEXT 6000 // ITEMDESC number of descriptions, plus 12 * side + place
#define LOOKS_PER_SECOND 24
#define MAXTRADE (MAXPLAYER / 2)
#define BACKPACK 30 // first slot

enum { SV_INVITED = 1,
       SV_INVITE_OVER,
       SV_STATE,
       SV_PLACE,
       SV_END,
       SV_NOTICE,
       SV_ASKED };
enum { CL_HELLO,
       CL_ASK,
       CL_ANSWER,
       CL_OFFER,
       CL_GOLD,
       CL_ACCEPT,
       CL_BACK,
       CL_CONFIRM,
       CL_CLOSE,
       CL_LOOK,
       CL_WITHDRAW };
enum { OVER_TIME = 1,
       OVER_GONE,
       OVER_ANSWERED };
enum { END_DONE = 1,
       END_YOU,
       END_OTHER,
       END_FAR,
       END_FIGHT,
       END_DEAD,
       END_GONE,
       END_NOTHERE };

struct one { // a player of a trade or an invitation, and the connection he had then
    int cn, serial, nr;
};

struct deal {
    unsigned int id;
    int since; // realtime
    struct one who[2];
    struct trade t;
    struct told { // what each client knows
        unsigned int rev;
        int ok[2];
        int in[2][TRADE_PLACES], marked[2][TRADE_PLACES];
    } told[2];
};

struct invite {
    struct one from, to;
    int until;
};

static struct deal *deal[MAXTRADE];
static struct invite invite[MAXPLAYER]; // by the connection of who asks: one each

// by connection, for the character that plays on it
static struct asker {
    int cn, serial;
    int asked; // tick of his last invitation
    int looks, look_tick;
    unsigned int no_ID; // he said no to this character
    int no_until;
} asker[MAXPLAYER];

// ----- who is who -----

static int is_player(int cn) {
    int nr;

    if (cn < 1 || cn >= MAXCHARS || !(ch[cn].flags & CF_USED) || !(ch[cn].flags & CF_PLAYER) || (ch[cn].flags & CF_AREACHANGE)) return 0;
    nr = ch[cn].player;
    return nr > 0 && nr < MAXPLAYER && player[nr] && (int)player[nr]->cn == cn && player[nr]->state == ST_NORMAL && ch[cn].x && ch[cn].driver != CDR_LOSTCON;
}

static struct one one(int cn) {
    return (struct one){cn, ch[cn].serial, ch[cn].player};
}

static int is_here(const struct one *w) {
    return is_player(w->cn) && ch[w->cn].serial == w->serial && (int)ch[w->cn].player == w->nr;
}

static struct asker *asker_of(int cn) {
    struct asker *a = asker + ch[cn].player;

    if (a->cn != cn || a->serial != (int)ch[cn].serial) {
        memset(a, 0, sizeof(*a));
        a->cn = cn;
        a->serial = ch[cn].serial;
        a->asked = ticker - TRADE_ASK_WAIT;
    }
    return a;
}

static struct deal *deal_of(int cn, int *side) {
    int n, s;

    if (cn < 1) return NULL;
    for (n = 0; n < MAXTRADE; n++) {
        if (!deal[n]) continue;
        for (s = 0; s < 2; s++) {
            if (deal[n]->who[s].cn != cn || deal[n]->who[s].serial != (int)ch[cn].serial) continue;
            if (side) *side = s;
            return deal[n];
        }
    }
    return NULL;
}

// May these two trade? Returns why not (END_...), 0: yes. Both must be here already
static int standing(int cn, int co) {
    if ((ch[cn].flags | ch[co].flags) & CF_DEAD) return END_DEAD;
    if (abs((int)ch[cn].x - (int)ch[co].x) > TRADE_TILES || abs((int)ch[cn].y - (int)ch[co].y) > TRADE_TILES) return END_FAR;
    if (!los_can_see(cn, ch[cn].x, ch[cn].y, ch[co].x, ch[co].y, DISTMAX)) return END_FAR;
    if (!regen_is_free(cn) || !regen_is_free(co)) return END_FIGHT;
    if (can_attack(cn, co) || can_attack(co, cn)) return END_NOTHERE;
    return 0;
}

static const char *why_not(int why) {
    switch (why) {
    case END_DEAD:
        return "One of you is dead.";
    case END_FAR:
        return "You have to stand close together, in sight of each other.";
    case END_FIGHT:
        return "One of you is fighting.";
    case END_NOTHERE:
        return "You can't trade with somebody you could attack.";
    default:
        return "That isn't possible now.";
    }
}

// ----- messages -----

struct out {
    unsigned char buf[2048];
    int len;
};

static void put(struct out *o, unsigned int val, int size) {
    while (size-- && o->len < (int)sizeof(o->buf)) {
        o->buf[o->len++] = val & 255;
        val >>= 8;
    }
}

static void put_str(struct out *o, const char *s) {
    int len = min((int)strlen(s), 255);

    if (o->len + 1 + len > (int)sizeof(o->buf)) len = 0;
    put(o, len, 1);
    memcpy(o->buf + o->len, s, len);
    o->len += len;
}

static void send_out(int nr, const struct out *o) {
    ext_send(nr, EXT_SV_TRADE, o->buf, o->len);
}

static unsigned int get(const unsigned char *p, int size) {
    unsigned int val = 0;

    while (size--) val = val << 8 | p[size];
    return val;
}

static int left(int until) { return max(0, until - ticker); }

static void notice(const struct deal *d, int cn, const char *format, ...) __attribute__((format(printf, 3, 4)));
static void notice(const struct deal *d, int cn, const char *format, ...) {
    struct out o = {.len = 0};
    char text[200];
    va_list args;

    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    put(&o, SV_NOTICE, 1);
    put(&o, d->id, 4);
    put_str(&o, text);
    send_out(ch[cn].player, &o);
}

static void line(struct out *o, int *cnt, int type, const char *format, ...) __attribute__((format(printf, 4, 5)));
static void line(struct out *o, int *cnt, int type, const char *format, ...) {
    char text[100];
    va_list args;

    if (o->len + 2 + (int)sizeof(text) > (int)sizeof(o->buf)) return;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    put(o, type, 1);
    put_str(o, text);
    (*cnt)++;
}

// Everything that makes one item worth more than another that looks the same
static void put_lines(struct out *o, const struct item *in) {
    int at = o->len, cnt = 0, n, v, s, e;
    char strength[40];

    put(o, 0, 1);
    for (n = 0; n < MAXMOD; n++) {
        if (!(v = in->mod_value[n]) || (s = in->mod_index[n]) < 0 || s >= V_MAX) continue;
        e = item_effect(in, n);
        if (s == V_ARMOR || s == V_WEAPON) line(o, &cnt, 1, "%s %+.2f", skill[s].name, v / 20.0);
        else if (e != v) line(o, &cnt, 1, "%s %+d (base %+d)", skill[s].name, e, v);
        else line(o, &cnt, 1, "%s %+d", skill[s].name, v);
    }
    for (n = 0; n < MAXMOD; n++) {
        if ((v = in->mod_value[n]) && (s = -in->mod_index[n]) > 0 && s < V_MAX) line(o, &cnt, 2, "Needs %s %d", skill[s].name, v);
    }
    if (in->min_level) line(o, &cnt, 2, "Needs level %d", in->min_level);
    if (in->max_level) line(o, &cnt, 2, "Only up to level %d", in->max_level);
    if (in->needs_class & 1) line(o, &cnt, 2, "Only for warriors");
    if (in->needs_class & 2) line(o, &cnt, 2, "Only for mages");
    if (in->needs_class & 4) line(o, &cnt, 2, "Only for Seyan'Du");
    if (in->needs_class & 8) line(o, &cnt, 2, "Only for arches");
    if (in->driver == IDR_FLASK && in->drdata[2]) line(o, &cnt, 3, "Lasts %d minutes", in->drdata[3]);
    if (in->driver == IDR_DECAYITEM) line(o, &cnt, 3, "%d%% of its time is used up", *(unsigned short *)(in->drdata + 5) ? 100 * *(unsigned short *)(in->drdata + 3) / *(unsigned short *)(in->drdata + 5) : 0);
    if (strength_text(strength, sizeof(strength), in)) line(o, &cnt, 3, "%s", strength);
    else if (in->complexity) line(o, &cnt, 3, "Magic strength %u of %u", in->quality, in->complexity);
    if (in->flags & IF_NOENHANCE) line(o, &cnt, 3, "Can't be enhanced");
    o->buf[at] = cnt;
}

static void send_place(const struct deal *d, int to, int side, int n) {
    const struct trade_place *p = d->t.side[side].place + n;
    struct out o = {.len = 0};

    put(&o, SV_PLACE, 1);
    put(&o, d->id, 4);
    put(&o, side != to, 1);
    put(&o, n, 1);
    put(&o, left(p->marked), 2);
    put(&o, p->in != 0, 1);
    if (p->in) {
        put(&o, side == to ? p->slot : 0, 1);
        put(&o, p->copy.sprite, 4);
        put_str(&o, p->copy.name);
        put_str(&o, p->copy.description);
        put_lines(&o, &p->copy);
    }
    send_out(d->who[to].nr, &o);
}

static void send_state(const struct deal *d, int to) {
    int co = d->who[!to].cn, n, side;
    struct out o = {.len = 0};

    put(&o, SV_STATE, 1);
    put(&o, d->id, 4);
    put(&o, d->t.rev, 4);
    put(&o, d->t.stage, 1);
    put(&o, trade_flags(&d->t, to), 1);
    put(&o, left(d->t.locked), 2);
    put(&o, co, 2);
    put(&o, ch[co].ID, 4);
    put(&o, ch[co].level, 1);
    put(&o, (ch[co].flags & CF_WARRIOR ? 1 : 0) | (ch[co].flags & CF_MAGE ? 2 : 0) | (ch[co].flags & CF_ARCH ? 4 : 0), 1);
    put_str(&o, ch[co].name);
    for (n = 0; n < 2; n++) {
        side = n ? !to : to;
        put(&o, d->t.side[side].ok, 1);
        put(&o, d->t.side[side].gold, 4);
        put(&o, left(d->t.side[side].gold_marked), 2);
    }
    send_out(d->who[to].nr, &o);
}

// ----- the trade -----

static void end_deal(struct deal *d, int why, int by) {
    static const char *reason[] = {
        "", "", "", "", "you are too far apart, or out of sight", "there is a fight", "there was a death", "somebody left", "you can't trade here"};
    int n, s, mine;

    for (s = 0; s < 2; s++) {
        const char *name = ch[d->who[!s].cn].serial == d->who[!s].serial && ch[d->who[!s].cn].name[0] ? ch[d->who[!s].cn].name : "the other";
        struct out o = {.len = 0};
        char text[160];

        if (!is_here(d->who + s)) continue;
        mine = why == END_YOU && s != by ? END_OTHER : why;
        if (mine == END_DONE) snprintf(text, sizeof(text), "The trade with %.40s is done.", name);
        else if (mine == END_YOU) snprintf(text, sizeof(text), "You ended the trade with %.40s. Nothing has changed hands.", name);
        else if (mine == END_OTHER) snprintf(text, sizeof(text), "%.40s ended the trade. Nothing has changed hands.", name);
        else snprintf(text, sizeof(text), "The trade is over: %s. Nothing has changed hands.", reason[mine]);
        put(&o, SV_END, 1);
        put(&o, d->id, 4);
        put(&o, mine, 1);
        put_str(&o, text);
        send_out(d->who[s].nr, &o);
        log_char(d->who[s].cn, LOG_SYSTEM, 0, "%s", text);
    }
    for (n = 0; n < MAXTRADE; n++)
        if (deal[n] == d) deal[n] = NULL;
    xfree(d);
}

// Is what is on offer still there, and the same? Returns 1 if not; it is a change then
static int compare(struct deal *d) {
    int s, n, in, cn, found = 0;

    for (s = 0; s < 2; s++) {
        cn = d->who[s].cn;
        for (n = 0; n < TRADE_PLACES; n++) {
            const struct trade_place *p = d->t.side[s].place + n;

            if (!p->in) continue;
            in = ch[cn].item[p->slot];
            if (in < 1 || in >= MAXITEM || it[in].carried != cn) in = 0;
            if (trade_look(&d->t, s, n, in, it + in, ticker)) found |= 1 << s;
        }
        if (trade_look_gold(&d->t, s, ch[cn].gold, ticker)) found |= 1 << s;
    }
    for (s = 0; s < 2 && found; s++) {
        if (!(found & 1 << s)) continue;
        notice(d, d->who[s].cn, "Something you offered is gone or has changed.");
        notice(d, d->who[!s].cn, "Something %s offered is gone or has changed.", ch[d->who[s].cn].name);
    }
    return found != 0;
}

// Would the exchange work? Tells both if not
static int possible(const struct deal *d) {
    int s, n, in, cn, co, gives, gets;

    for (s = 0; s < 2; s++) { // what s gets
        cn = d->who[s].cn;
        co = d->who[!s].cn;
        gives = trade_count(&d->t, s);
        gets = trade_count(&d->t, !s);
        if (!trade_room(cnt_free_inv(cn), gives, gets)) {
            n = gets - gives - cnt_free_inv(cn);
            notice(d, cn, "Your backpack is too full: you need room for %d more.", n);
            notice(d, co, "%s's backpack is too full for that.", ch[cn].name);
            return 0;
        }
        if (!trade_gold_fits(ch[cn].gold, d->t.side[s].gold, d->t.side[!s].gold)) {
            notice(d, cn, "Your purse can't hold that much gold.");
            notice(d, co, "%s's purse can't hold that much gold.", ch[cn].name);
            return 0;
        }
        for (n = 0; n < TRADE_PLACES; n++) {
            if (!(in = d->t.side[!s].place[n].in) || (!trade_item_refused(it + in) && can_carry(cn, in, 1))) continue;
            notice(d, cn, "You can't carry the %s.", it[in].name);
            notice(d, co, "%s can't carry the %s.", ch[cn].name, it[in].name);
            return 0;
        }
    }
    return 1;
}

static void exchange_now(struct deal *d) {
    int s, n, m, in, cn, co, worth[2] = {0, 0}, cnt[2];

    // everything is checked: compare() and possible() were asked in this very moment
    for (s = 0; s < 2; s++) {
        cn = d->who[s].cn;
        for (n = 0; n < TRADE_PLACES; n++)
            if (d->t.side[s].place[n].in) ch[cn].item[d->t.side[s].place[n].slot] = 0;
    }
    for (s = 0; s < 2; s++) { // s gives, co gets
        cn = d->who[s].cn;
        co = d->who[!s].cn;
        cnt[s] = trade_count(&d->t, s);
        for (n = 0, m = BACKPACK; n < TRADE_PLACES; n++) {
            if (!(in = d->t.side[s].place[n].in)) continue;
            while (m < INVENTORYSIZE && ch[co].item[m]) m++;
            if (m == INVENTORYSIZE) { // can't be, possible() counted
                elog("trade: no room for %s (%d) with %s, item lost", it[in].name, in, ch[co].name);
                break;
            }
            ch[co].item[m] = in;
            it[in].carried = co;
            it[in].flags |= IF_FORCEUPDATE; // the slot may have held one that looks the same
            worth[s] += it[in].value;
            dlog(cn, in, "traded %s to %s", it[in].name, ch[co].name);
            dlog(co, in, "got %s from %s in a trade", it[in].name, ch[cn].name);
            log_char(cn, LOG_SYSTEM, 0, "You gave %s the %s (%s).", ch[co].name, it[in].name, it[in].description);
            log_char(co, LOG_SYSTEM, 0, "%s gave you the %s (%s).", ch[cn].name, it[in].name, it[in].description);
        }
        if (d->t.side[s].gold) {
            dlog(cn, 0, "traded %.2fG to %s", d->t.side[s].gold / 100.0, ch[co].name);
            dlog(co, 0, "got %.2fG from %s in a trade", d->t.side[s].gold / 100.0, ch[cn].name);
            log_char(cn, LOG_SYSTEM, 0, "You gave %s %.2fG.", ch[co].name, d->t.side[s].gold / 100.0);
            log_char(co, LOG_SYSTEM, 0, "%s gave you %.2fG.", ch[cn].name, d->t.side[s].gold / 100.0);
        }
    }
    for (s = 0; s < 2; s++) {
        cn = d->who[s].cn;
        ch[cn].gold = ch[cn].gold - d->t.side[s].gold + d->t.side[!s].gold;
        ch[cn].flags |= CF_ITEMS;
    }
    exchange(d->who[0].cn, d->who[1].cn);

    cn = d->who[0].cn;
    co = d->who[1].cn;
    tel("trade", "id1=%d lvl1=%d items1=%d worth1=%d gold1=%u id2=%d lvl2=%d items2=%d worth2=%d gold2=%u secs=%d",
        ch[cn].ID, ch[cn].level, cnt[0], worth[0], d->t.side[0].gold, ch[co].ID, ch[co].level, cnt[1], worth[1], d->t.side[1].gold, realtime - d->since);
    end_deal(d, END_DONE, 0);
}

// Both still there and allowed to trade? Ends it if not
static int still(struct deal *d) {
    int why = is_here(d->who) && is_here(d->who + 1) ? standing(d->who[0].cn, d->who[1].cn) : END_GONE;

    if (!why) return 1;
    end_deal(d, why, 0);
    return 0;
}

static void open_deal(int cn, int co) {
    static unsigned int last;
    struct deal *d;
    int n;

    for (n = 0; n < MAXTRADE && deal[n]; n++);
    if (n == MAXTRADE || !(d = xcalloc(sizeof(struct deal), IM_BASE))) return;
    d->id = ++last;
    d->since = realtime;
    d->who[0] = one(cn);
    d->who[1] = one(co);
    trade_begin(&d->t, ticker);
    deal[n] = d;
}

// ----- invitations -----

static void tell_asked(int nr, int co, int ticks) {
    struct out o = {.len = 0};

    put(&o, SV_ASKED, 1);
    put(&o, co, 2);
    put(&o, ticks, 2);
    send_out(nr, &o);
}

static void end_invite(struct invite *i, int why) {
    struct out o = {.len = 0};

    if (!i->from.cn) return;
    if (is_here(&i->to)) {
        put(&o, SV_INVITE_OVER, 1);
        put(&o, ch[i->from.cn].serial == i->from.serial ? ch[i->from.cn].ID : 0, 4);
        put(&o, why, 1);
        send_out(i->to.nr, &o);
    }
    if (is_here(&i->from)) tell_asked(i->from.nr, i->to.cn, 0);
    memset(i, 0, sizeof(*i));
}

// The invitation cn has from somebody
static struct invite *invited(int cn) {
    int n;

    for (n = 1; n < MAXPLAYER; n++)
        if (invite[n].from.cn && invite[n].to.cn == cn && invite[n].to.serial == (int)ch[cn].serial) return invite + n;
    return NULL;
}

static void ask(int cn, int co) {
    struct asker *a = asker_of(cn);
    struct invite *i;
    struct out o = {.len = 0};
    int why;

    if (co < 1 || co >= MAXCHARS || co == cn || !(ch[co].flags & CF_PLAYER) || !char_see_char(cn, co)) return;
    if (deal_of(cn, NULL)) {
        log_char(cn, LOG_SYSTEM, 0, "You are trading already.");
        return;
    }
    if ((i = invited(cn)) && i->from.cn == co && is_here(&i->from) && !deal_of(co, NULL)) { // both want to
        if ((why = standing(cn, co))) {
            log_char(cn, LOG_SYSTEM, 0, "%s", why_not(why));
            return;
        }
        end_invite(i, OVER_ANSWERED);
        end_invite(invite + ch[cn].player, OVER_ANSWERED);
        open_deal(co, cn);
        return;
    }
    if (ticker - a->asked < TRADE_ASK_WAIT) {
        log_char(cn, LOG_SYSTEM, 0, "You have just asked somebody. Wait a moment.");
        return;
    }
    if (ignoring(co, ch[cn].ID)) {
        log_char(cn, LOG_SYSTEM, 0, "%s is ignoring you.", ch[co].name);
        return;
    }
    if (!is_player(co)) {
        log_char(cn, LOG_SYSTEM, 0, "%s has lost the connection.", ch[co].name);
        return;
    }
    if ((why = standing(cn, co))) {
        log_char(cn, LOG_SYSTEM, 0, "%s", why_not(why));
        return;
    }
    if (!player[ch[co].player]->knows_trade) {
        a->asked = ticker;
        log_char(cn, LOG_SYSTEM, 0, "%s's client has no trade window, so you can't trade this way. Give things by hand.", ch[co].name);
        log_char(co, LOG_SYSTEM, 0, "%s wants to trade with you, but your client has no trade window.", ch[cn].name);
        return;
    }
    if (deal_of(co, NULL) || (i = invited(co))) {
        log_char(cn, LOG_SYSTEM, 0, i && i->from.cn == cn ? "You have asked %s already." : "%s is busy with another trade.", ch[co].name);
        return;
    }
    if (asker_of(co)->no_ID == ch[cn].ID && left(asker_of(co)->no_until)) {
        log_char(cn, LOG_SYSTEM, 0, "%s just said no. You can ask again in %d seconds.", ch[co].name, left(asker_of(co)->no_until) / TICKS + 1);
        return;
    }

    i = invite + ch[cn].player;
    end_invite(i, OVER_GONE); // whoever he asked before
    i->from = one(cn);
    i->to = one(co);
    i->until = ticker + TRADE_INVITE;
    a->asked = ticker;

    put(&o, SV_INVITED, 1);
    put(&o, ch[cn].ID, 4);
    put(&o, cn, 2);
    put(&o, TRADE_INVITE, 2);
    put(&o, ch[cn].level, 1);
    put_str(&o, ch[cn].name);
    send_out(ch[co].player, &o);
    tell_asked(i->from.nr, co, TRADE_INVITE);
    log_char(cn, LOG_SYSTEM, 0, "You ask %s to trade.", ch[co].name);
}

static void answer(int cn, unsigned int ID, int yes) {
    struct invite *i = invited(cn);
    struct asker *a;
    int co, why;

    if (!i || !is_here(&i->from) || ch[i->from.cn].ID != ID) return;
    co = i->from.cn;
    if (!yes) {
        a = asker_of(cn);
        a->no_ID = ID;
        a->no_until = ticker + TRADE_NO_WAIT;
        log_char(co, LOG_SYSTEM, 0, "%s doesn't want to trade now.", ch[cn].name);
        end_invite(i, OVER_ANSWERED);
        return;
    }
    if (deal_of(cn, NULL)) {
        log_char(cn, LOG_SYSTEM, 0, "You are trading already.");
        return;
    }
    if (deal_of(co, NULL)) {
        log_char(cn, LOG_SYSTEM, 0, "%s is trading with somebody else now.", ch[co].name);
        end_invite(i, OVER_GONE);
        return;
    }
    if ((why = standing(cn, co))) { // he can step closer and say it again
        log_char(cn, LOG_SYSTEM, 0, "%s", why_not(why));
        return;
    }
    end_invite(i, OVER_ANSWERED);
    end_invite(invite + ch[cn].player, OVER_GONE); // whom he had asked himself
    open_deal(co, cn);
}

// ----- what the client asks for -----

static void offer(struct deal *d, int side, int slot, int on) {
    int cn = d->who[side].cn, co = d->who[!side].cn, in, res;
    const char *why;

    if (slot < BACKPACK || slot >= INVENTORYSIZE || on > 1) return;
    if (!on) {
        trade_take(&d->t, side, slot, ticker);
        return;
    }
    in = ch[cn].item[slot];
    if (in < 1 || in >= MAXITEM || it[in].carried != cn) return;
    if ((why = trade_item_refused(it + in))) {
        char text[120];

        snprintf(text, sizeof(text), why, it[in].name); // why is one of the constants in traderule.c
        notice(d, cn, "%s", text);
        return;
    }
    if (!can_carry(co, in, 1)) {
        notice(d, cn, "%s can't carry the %s.", ch[co].name, it[in].name);
        return;
    }
    res = trade_put(&d->t, side, slot, in, it + in, ticker);
    if (res == TRADE_FULL) notice(d, cn, "You can offer %d items at a time.", TRADE_PLACES);
}

static void look(const struct deal *d, int side, int whose, int place) {
    int cn = d->who[side].cn;
    struct asker *a = asker_of(cn);
    const struct trade_place *p;
    struct item tmp;

    if (whose > 1 || place >= TRADE_PLACES) return;
    if (ticker - a->look_tick >= TICKS) {
        a->look_tick = ticker;
        a->looks = 0;
    }
    if (a->looks++ >= LOOKS_PER_SECOND) return;
    p = d->t.side[whose ? !side : side].place + place;
    if (!p->in) return;
    tmp = p->copy;
    look_item(cn, &tmp, LOOK_TEXT + whose * TRADE_PLACES + place);
}

static void accept_it(struct deal *d, int side, int stage, unsigned int rev) {
    if (compare(d) || !trade_may(&d->t, side, stage, rev, ticker)) return;
    if (!possible(d)) {
        if (stage == TRADE_SURE) trade_back(&d->t, ticker);
        return;
    }
    if (trade_yes(&d->t, side, ticker) && stage == TRADE_SURE) exchange_now(d);
}

void trade_receive(int nr, const unsigned char *data, int len) {
    static const int size[] = {2, 3, 6, 7, 9, 9, 5, 9, 5, 7, 1};
    struct deal *d;
    int cn, side = 0, res;

    if (nr < 1 || nr >= MAXPLAYER || !player[nr] || player[nr]->state != ST_NORMAL) return;
    if (len < 1 || data[0] >= ARRAYSIZE(size) || len != size[data[0]]) return;
    if (data[0] == CL_HELLO) {
        player[nr]->knows_trade = data[1] >= HELLO;
        if (player[nr]->knows_trade) tell_asked(nr, 0, 0); // so he knows that we have it too
        return;
    }
    cn = player[nr]->cn;
    if (!player[nr]->knows_trade || !is_player(cn) || (int)ch[cn].player != nr) return;

    switch (data[0]) {
    case CL_ASK:
        ask(cn, get(data + 1, 2));
        return;
    case CL_ANSWER:
        answer(cn, get(data + 1, 4), data[5] == 1);
        return;
    case CL_WITHDRAW:
        end_invite(invite + nr, OVER_GONE);
        return;
    default:
        break;
    }

    if (!(d = deal_of(cn, &side)) || get(data + 1, 4) != d->id || !still(d)) return;
    switch (data[0]) {
    case CL_OFFER:
        offer(d, side, data[5], data[6]);
        break;
    case CL_GOLD:
        res = trade_gold(&d->t, side, get(data + 5, 4), ch[cn].gold, ticker);
        if (res == TRADE_TOO_MUCH) notice(d, cn, "You don't have that much gold.");
        break;
    case CL_ACCEPT:
        accept_it(d, side, TRADE_OFFER, get(data + 5, 4));
        break;
    case CL_CONFIRM:
        accept_it(d, side, TRADE_SURE, get(data + 5, 4));
        break;
    case CL_BACK:
        trade_back(&d->t, ticker);
        break;
    case CL_CLOSE:
        end_deal(d, END_YOU, side);
        break;
    case CL_LOOK:
        look(d, side, data[5], data[6]);
        break;
    default:
        break;
    }
}

// ----- every tick -----

void trade_tick(void) {
    int n;

    for (n = 1; n < MAXPLAYER; n++) {
        if (!invite[n].from.cn) continue;
        if (!is_here(&invite[n].from) || !is_here(&invite[n].to)) end_invite(invite + n, OVER_GONE);
        else if (!left(invite[n].until)) {
            log_char(invite[n].from.cn, LOG_SYSTEM, 0, "%s didn't answer.", ch[invite[n].to.cn].name);
            end_invite(invite + n, OVER_TIME);
        }
    }
    for (n = 0; n < MAXTRADE; n++)
        if (deal[n] && still(deal[n])) compare(deal[n]);
}

void trade_send(int nr) {
    struct deal *d;
    struct told *told;
    int side, s, n;

    if (!player[nr] || !player[nr]->knows_trade || !(d = deal_of(player[nr]->cn, &side)) || d->who[side].nr != nr) return;
    told = d->told + side;
    if (told->rev == d->t.rev && told->ok[0] == d->t.side[0].ok && told->ok[1] == d->t.side[1].ok) return;

    if (!told->rev) send_state(d, side); // so he knows the trade before its first item
    for (s = 0; s < 2; s++) {
        for (n = 0; n < TRADE_PLACES; n++) {
            const struct trade_place *p = d->t.side[s].place + n;

            if (told->in[s][n] == p->in && told->marked[s][n] == p->marked) continue;
            send_place(d, side, s, n);
            told->in[s][n] = p->in;
            told->marked[s][n] = p->marked;
        }
        told->ok[s] = d->t.side[s].ok;
    }
    if (!told->rev && d->t.rev == 1) told->rev = 1;
    else {
        send_state(d, side);
        told->rev = d->t.rev;
    }
}

int trade_open(int cn) { return deal_of(cn, NULL) != NULL; }

int trade_locked(int cn, int in) {
    struct deal *d;
    int side;

    return in && (ch[cn].flags & CF_PLAYER) && (d = deal_of(cn, &side)) && trade_find(&d->t, side, in) >= 0;
}

unsigned int trade_gold_offered(int cn) {
    struct deal *d;
    int side;

    return (ch[cn].flags & CF_PLAYER) && (d = deal_of(cn, &side)) ? d->t.side[side].gold : 0;
}

int trade_refuses(int cn, int in) {
    if (!trade_locked(cn, in)) return 0;
    notice(deal_of(cn, NULL), cn, "The %s is on offer. Take it back first.", it[in].name);
    log_char(cn, LOG_SYSTEM, 0, "The %s is on offer. Take it back first.", it[in].name);
    return 1;
}
