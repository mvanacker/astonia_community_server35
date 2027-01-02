/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The dialogue window, see dialogue.h and docs/dialogue.md.
 *
 * An NPC talks from its driver: it reads messages (saw someone, heard text, was
 * given something) and says a line. For a window the server gives the NPC such
 * messages itself, one at a time in a queue of their own, runs the driver after
 * each until it is quiet, and sends what it said as one page with the choices
 * that make sense now. All of that happens in dialogue_tick(), because a driver
 * may do anything to the player (Gwendylon teleports them to another area).
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "log.h"
#include "talk.h"
#include "act.h"
#include "create.h"
#include "mem.h"
#include "notify.h"
#include "drdata.h"
#include "drvlib.h"
#include "libload.h"
#include "sector.h"
#include "see.h"
#include "tool.h"
#include "trade.h"
#include "database.h"
#include "item_id.h"
#include "cameron.h"
#include "questlog.h"
#include "ext.h"
#include "skill.h"
#include "respec.h"
#include "dialogue.h"
#include "exchange.h"
#include "market.h"

// char_dist(): a straight tile counts 2, a diagonal one 3
#define OPEN_DIST 10 // 5 straight tiles, most NPCs don't talk to anyone further away
#define CLOSE_DIST 12
#define STAY_TIME (TICKS * 120) // the NPC stands still for an open window, but no longer than this without an answer
#define BUSY_WAIT (TICKS * 3) // how long to wait for an NPC that is walking or casting
#define MAX_STEPS 40 // driver calls per page, far more than the longest briefing has lines
#define MARKER_TICKS 6 // how often markers are compared

#define TEXT_MAX 6000
#define LABEL_MAX 80

// client features (EXT_CL_DIALOG kind 0)
#define SUB_MARKERS 1
#define SUB_WINDOWS 2

// how the text of a page is told
#define TELL_LIVE 0 // aloud, as always
#define TELL_WINDOW 1 // the player heard it before: only in the window

struct dlg_choice {
    int type;
    int arg; // IID or quest number
    char word[LABEL_MAX];
    char label[LABEL_MAX];
};

struct dlg_session {
    unsigned int id;
    int cn, npc;
    int topic; // which of the NPC's states, see dlg_topic(): the same while it is being played
    unsigned int npc_serial;
    int hp;
    int page;

    // requests from the client, handled in dialogue_tick()
    int want_open, want_choice; // character number + 1, choice + 1
    int last_open; // ticker

    int answered; // ticker of the player's last click in the window
    int npc_hp; // of the NPC then

    // while the NPC is being played
    int playing;
    int since; // ticker, for BUSY_WAIT
    int trade; // open the store instead
    int msg; // NT_ of the next message
    int item; // for NT_GIVE: IID
    char word[LABEL_MAX]; // for NT_TEXT
    int tell;
    int heard; // lines before this state are known, and the state never falls behind it, -1: off
    int steps, quiet;
    int fallback; // if the NPC says nothing: 1 greeting was forced, repeat a story next, 2 say hello next, 3 done
    int briefed; // the page tells the quest

    int refused; // ingredients Reskin didn't want
    int offered; // the ingredient in his hands

    char text[TEXT_MAX];
    int len;

    int choices;
    struct dlg_choice choice[DLG_MAX_CHOICES];
};

static struct dlg_session sessions[MAXPLAYER];
static struct dlg_session *active; // whose NPC's driver is running right now

// ---- called by the drivers and talk.c ----

int dlg_subject(int cn, int npc) {
    if (active && active->cn == cn && active->npc == npc) return active->topic;
    return dlg_topic(cn, npc);
}

int dlg_talking(int cn, int co) {
    return active && active->npc == cn && active->cn == co;
}

int dlg_holds(int cn) {
    for (int nr = 0; nr < MAXPLAYER; nr++) {
        struct dlg_session *s = sessions + nr;

        if (s->npc != cn || s->trade || !player[nr] || (int)player[nr]->cn != s->cn || ch[cn].serial != s->npc_serial) continue;
        if (ticker - s->answered < STAY_TIME && ch[cn].hp >= s->npc_hp) return 1;
    }
    return 0;
}

static void add_line(struct dlg_session *s, const char *text) {
    int len = strlen(text);

    if (s->len + len + 2 > TEXT_MAX) return;
    if (s->len) s->text[s->len++] = '\n';
    memcpy(s->text + s->len, text, len + 1);
    s->len += len;
}

int dlg_capture(int cn, const char *text) {
    if (!active || active->npc != cn) return 0;

    add_line(active, text);
    return active->tell == TELL_WINDOW;
}

void dlg_note(int cn, const char *text) {
    if (active && active->cn == cn) add_line(active, text);
}

// ---- messages ----

struct wire {
    unsigned char buf[TEXT_MAX + 2048];
    int len;
};

static void put(struct wire *w, unsigned int val, int bytes) {
    while (bytes-- && w->len < (int)sizeof(w->buf)) {
        w->buf[w->len++] = val & 255;
        val >>= 8;
    }
}

// a string with its length in front, without colour codes
static void put_text(struct wire *w, const char *text, int lenbytes) {
    int start = w->len, len;

    put(w, 0, lenbytes);
    while (*text && w->len < (int)sizeof(w->buf) - 512) {
        if (*(unsigned char *)text == 176 && text[1] == 'c' && isdigit((unsigned char)text[2])) {
            text += (text[2] == '1' && isdigit((unsigned char)text[3])) ? 4 : 3;
            continue;
        }
        put(w, *(unsigned char *)text++, 1);
        if (lenbytes == 1 && w->len - start > 255) break;
    }
    len = w->len - start - lenbytes;
    w->buf[start] = len & 255;
    if (lenbytes > 1) w->buf[start + 1] = len >> 8;
}

static void close_session(int nr, int reason) {
    struct dlg_session *s = sessions + nr;
    struct wire w = {.len = 0};

    put(&w, 2, 1);
    put(&w, s->id, 4);
    put(&w, reason, 1);
    s->npc = s->playing = s->trade = s->want_choice = 0;
    ext_send(nr, EXT_SV_DIALOG, w.buf, w.len);
}

static void send_quest(struct wire *w, int cn, const struct dlg_quest *q) {
    int state = *dlg_state(cn, q->driver), minlevel, maxlevel, have, need;
    int first = !questlog_count(cn, q->qnr);

    questlog_levels(q->qnr, &minlevel, &maxlevel);
    dlg_progress(cn, q, &have, &need);

    put(w, q->qnr, 1);
    put(w, state < q->wait ? DLG_MARK_QUEST : have >= need ? DLG_MARK_HANDIN
                                                           : DLG_MARK_WAITING,
        1);
    put(w, minlevel, 1);
    put(w, maxlevel, 1);
    put(w, questlog_exp(cn, q->qnr), 4);
    put(w, first || q->qnr == 60 ? q->money : 0, 4);
    put(w, have, 1);
    put(w, need, 1);
    put_text(w, questlog_name(q->qnr), 1);
    put_text(w, q->goal, 1);
    put_text(w, q->reward, 1);
}

static void send_page(int nr) {
    struct dlg_session *s = sessions + nr;
    static struct wire w;
    const struct dlg_quest *q;
    int n;

    w.len = 0;
    put(&w, 1, 1);
    put(&w, s->id, 4);
    put(&w, ++s->page, 2);
    put(&w, s->npc, 2);
    put_text(&w, s->text, 2);

    q = dlg_current(s->cn, s->topic);
    if (q && questlog_isopen(s->cn, q->qnr) && *dlg_state(s->cn, q->driver) > q->from) {
        put(&w, 1, 1);
        send_quest(&w, s->cn, q);
    } else put(&w, 0, 1);

    put(&w, s->choices, 1);
    for (n = 0; n < s->choices; n++) {
        put(&w, n, 1);
        put(&w, s->choice[n].type, 1);
        put_text(&w, s->choice[n].label, 1);
    }
    ext_send(nr, EXT_SV_DIALOG, w.buf, w.len);
}

// ---- choices ----

static struct dlg_choice *add_choice(struct dlg_session *s, int type, int arg, const char *label) {
    struct dlg_choice *c;

    if (s->choices >= DLG_MAX_CHOICES) return NULL;

    c = s->choice + s->choices++;
    bzero(c, sizeof(*c));
    c->type = type;
    c->arg = arg;
    snprintf(c->label, sizeof(c->label), "%s", label);
    return c;
}

// The words an NPC marks in its text (colour 4) are what it wants to hear.
static int add_words(struct dlg_session *s) {
    char *ptr, *end, word[LABEL_MAX];
    int n, repeat = 0;
    struct dlg_choice *c;

    for (ptr = s->text; (ptr = strstr(ptr, "\260c4")); ptr = end) {
        ptr += 3;
        if (!(end = strstr(ptr, "\260c0"))) break;
        if (end - ptr < 1 || end - ptr >= LABEL_MAX) continue;
        while (*ptr == ' ' && ptr < end - 1) ptr++;
        memcpy(word, ptr, end - ptr);
        word[end - ptr] = 0;

        if (!strcasecmp(word, "repeat")) {
            repeat = 1;
            continue;
        }
        for (n = 0; n < s->choices; n++) {
            if (!strcasecmp(s->choice[n].word, word)) break;
        }
        if (n < s->choices) continue;
        if (!(c = add_choice(s, DLG_CHOICE_WORD, 0, word))) break;
        c->label[0] = toupper((unsigned char)c->label[0]);
        snprintf(c->word, sizeof(c->word), "%s", word);
    }
    return repeat;
}

// The next of this NPC's old quests that can be done again, starting with row *row.
static const struct dlg_quest *old_quest(struct dlg_session *s, int *row) {
    const struct dlg_quest *q;

    while ((q = dlg_quest_row(s->topic, (*row)++))) {
        if (questlog_can_reopen(s->cn, q->qnr)) return q;
    }
    return NULL;
}

// Backpack slot (30 and up) of a new alchemy ingredient, -1 if there is none, 0 for the cursor.
static int find_ingredient(struct dlg_session *s) {
    struct area1_ppd *ppd = set_data(s->cn, DRD_AREA1_PPD, sizeof(struct area1_ppd));
    int n, in, bit;

    if (!ppd) return -1;

    for (n = 29; n < INVENTORYSIZE; n++) {
        in = n == 29 ? ch[s->cn].citem : ch[s->cn].item[n];
        if (!in || it[in].ID != IID_ALCHEMY_INGREDIENT) continue;
        bit = 1 << (it[in].drdata[0] & 31);
        if (!((ppd->reskin_got_bits | s->refused) & bit)) return n == 29 ? 0 : n;
    }
    return -1;
}

// Maren: a few values to unlearn; any other one can be typed.
static void add_unlearn(struct dlg_session *s) {
    int v[DLG_MAX_CHOICES - 1], n, count, value;
    char buf[LABEL_MAX];
    struct dlg_choice *c;

    count = respec_suggest(s->cn, v, DLG_MAX_CHOICES - 1);
    for (n = 0; n < count; n++) {
        value = ch[s->cn].value[1][v[n]] - 1;
        snprintf(buf, sizeof(buf), "Lower %s to %d, %d exp back.", skill[v[n]].name, value, raise_cost(v[n], value));
        if ((c = add_choice(s, DLG_CHOICE_WORD, 0, buf))) snprintf(c->word, sizeof(c->word), "unlearn %s", skill[v[n]].name);
    }
}

static void make_choices(struct dlg_session *s) {
    const struct dlg_quest *q, *old;
    int driver, state, row = 0, n, item, repeat;
    char buf[LABEL_MAX], *label, *word;
    struct dlg_choice *c;

    s->choices = 0;
    if (!dlg_current(s->cn, s->topic)) s->topic = dlg_topic(s->cn, s->npc);
    driver = s->topic;
    q = dlg_current(s->cn, driver);
    state = q ? *dlg_state(s->cn, driver) : 0;

    if (q && dlg_takes(q, state) && dlg_carries(s->cn, q->item)) add_choice(s, DLG_CHOICE_GIVE, q->item, q->give);
    for (n = 0; s->choices < 2 && (item = dlg_handin(s->cn, driver, n, &label)); n++) add_choice(s, DLG_CHOICE_GIVE, item, label);

    if (driver == CDR_RESKIN && (n = find_ingredient(s)) >= 0) {
        n = n ? ch[s->cn].item[n] : ch[s->cn].citem;
        snprintf(buf, sizeof(buf), "Sell the %.60s.", it[n].name);
        add_choice(s, DLG_CHOICE_GIVE, IID_ALCHEMY_INGREDIENT, buf);
    }
    if (driver == CDR_GWENDYLON && has_item(s->cn, IID_CALIGARLETTER)) add_choice(s, DLG_CHOICE_GIVE, IID_CALIGARLETTER, "Hand over Kelly's letter.");

    repeat = add_words(s);
    if (driver == CDR_RESPEC) add_unlearn(s);
    if ((label = dlg_request(s->cn, driver, &word)) && (c = add_choice(s, DLG_CHOICE_WORD, 0, label))) snprintf(c->word, sizeof(c->word), "%s", word);
    if (dlg_opener(driver)) { // their words lead on
        add_choice(s, DLG_CHOICE_BYE, 0, "Farewell.");
        return;
    }

    if (q && !s->briefed && !dlg_blocked(s->cn, q) && (repeat || state >= q->wait) && questlog_isopen(s->cn, q->qnr)) add_choice(s, DLG_CHOICE_AGAIN, 0, "Tell me again.");

    if ((!q || !questlog_isopen(s->cn, q->qnr)) && (old = old_quest(s, &row))) {
        if (old_quest(s, &row)) add_choice(s, DLG_CHOICE_OLDWORK, 0, "Is there old work I could do again?");
        else {
            snprintf(buf, sizeof(buf), "Do it again: %s.", questlog_name(old->qnr));
            add_choice(s, DLG_CHOICE_REOPEN, old->qnr, buf);
        }
    }
    add_choice(s, DLG_CHOICE_BYE, 0, "Farewell.");
}

static void show_old_work(int nr) {
    struct dlg_session *s = sessions + nr;
    const struct dlg_quest *q;
    int row = 0;

    s->choices = 0;
    while ((q = old_quest(s, &row))) add_choice(s, DLG_CHOICE_REOPEN, q->qnr, questlog_name(q->qnr));
    if (!s->choices) add_choice(s, DLG_CHOICE_BYE, 0, "Farewell.");
    s->len = s->text[0] = 0;
    send_page(nr);
}

// ---- playing the NPC ----

static void start_playing(struct dlg_session *s, int msg) {
    s->playing = 1;
    s->since = ticker;
    s->msg = msg;
    s->tell = TELL_LIVE;
    s->heard = -1;
    s->steps = s->quiet = 0;
    s->fallback = 2;
    s->briefed = 0;
    s->len = s->text[0] = 0;
}

// The NPC tells the quest again from its first line. The lines the player knows
// stay in the window, new ones are said aloud.
static void replay_from(struct dlg_session *s, int from) {
    int *state = dlg_state(s->cn, s->topic);

    s->heard = *state;
    *state = from;
}

static void start_opening(struct dlg_session *s) {
    int driver = s->topic = dlg_topic(s->cn, s->npc), *statep, *timer, line;
    const struct dlg_quest *q;

    start_playing(s, NT_CHAR);

    if (dlg_opener(driver)) {
        s->msg = NT_TEXT;
        snprintf(s->word, sizeof(s->word), "%s", dlg_opener(driver));
        s->tell = TELL_WINDOW;
        return;
    }

    q = dlg_current(s->cn, driver);
    statep = dlg_state(s->cn, driver);

    if ((line = dlg_last_line(driver, *statep)) >= 0 && (!q || dlg_blocked(s->cn, q) || dlg_question(driver, *statep))) { // an answer is due, or a last line worth hearing again
        replay_from(s, line);
    } else if (q && *statep > q->open && *statep < q->wait) { // heard a part of it
        s->briefed = 1;
        replay_from(s, q->open);
    } else if (q && *statep < q->wait) { // not heard any of it
        s->briefed = 1;
    } else {
        // nothing new: the NPC's greeting for someone who was away, unless they have something to say
        if (!q || !dlg_ready(s->cn, q)) {
            if ((timer = dlg_seen_timer(s->cn, driver))) *timer = 0;
            if (timer || dlg_stories(driver, *statep)) s->fallback = 1;
        }
    }
}

// Take the item out of the player's hands or backpack and into the NPC's.
static int hand_over(struct dlg_session *s) {
    int cn = s->cn, npc = s->npc, in = 0, n, wanted;

    if (ch[npc].citem || (ch[npc].flags & CF_NOGIVE)) return 0;
    wanted = dlg_carries(cn, s->item);

    if (s->item == IID_ALCHEMY_INGREDIENT) {
        if ((n = find_ingredient(s)) < 0) return 0;
    } else {
        for (n = 29; n < INVENTORYSIZE; n++) {
            in = n == 29 ? ch[cn].citem : ch[cn].item[n];
            if (in && in == wanted) break;
        }
        if (n == INVENTORYSIZE) return 0;
        if (n == 29) n = 0;
    }
    if (n && trade_refuses(cn, ch[cn].item[n])) return 0;
    if (n) {
        in = ch[cn].item[n];
        ch[cn].item[n] = 0;
    } else {
        in = ch[cn].citem;
        ch[cn].citem = 0;
    }
    if (s->item == IID_ALCHEMY_INGREDIENT) s->refused |= 1 << (it[in].drdata[0] & 31); // offer it once

    ch[cn].flags |= CF_ITEMS;
    exchange_left(cn, in);
    ch[npc].citem = in;
    ch[npc].flags |= CF_ITEMS;
    it[in].carried = npc;

    dlog(cn, in, "gave %s to %s (dialogue)", it[in].name, ch[npc].name);
    log_char(cn, LOG_SYSTEM, 0, "You gave a %s (%s) to %s.", it[in].name, it[in].description, ch[npc].name);

    return in;
}

static int gone(int nr, struct dlg_session *s) {
    return !player[nr] || player[nr]->state != ST_NORMAL || (int)player[nr]->cn != s->cn || !ch[s->cn].flags;
}

// Give the NPC one message and run its driver. Returns 0 if the player is gone.
static int step(int nr, struct dlg_session *s) {
    int npc = s->npc, in, type = s->msg;
    struct msg *queue, *queue_last, *msg, *next;
    char buf[256];

    if (type == NT_GIVE && !(in = hand_over(s))) type = NT_CHAR;

    // a queue with nothing but our message
    queue = ch[npc].msg;
    queue_last = ch[npc].msg_last;
    ch[npc].msg = ch[npc].msg_last = NULL;

    if (type == NT_TEXT) {
        snprintf(buf, sizeof(buf), "%s says: \"%s\"", ch[s->cn].name, s->word);
        notify_char(npc, NT_TEXT, LOG_TALK, (int)xstrdup(buf, IM_TALK), s->cn);
    } else if (type == NT_GIVE) notify_char(npc, NT_GIVE, s->cn, in, 0);
    else notify_char(npc, NT_CHAR, s->cn, 0, 0);

    s->msg = NT_CHAR;

    active = s;
    ch[npc].duration = ch[npc].step = ch[npc].action = 0;
    char_driver(ch[npc].driver, CDT_DRIVER, npc, 1, AC_IDLE);
    active = NULL;

    if (!ch[npc].flags) { // the driver removed the NPC, and its messages with it
        for (msg = queue; msg; msg = next) {
            next = msg->next;
            free_msg(msg);
        }
        return !gone(nr, s);
    }

    // what is left are the NPC's own words and noises
    purge_messages(npc);
    ch[npc].msg = queue;
    ch[npc].msg_last = queue_last;

    if (ch[npc].action != AC_IDLE) set_sector(ch[npc].x, ch[npc].y);

    return !gone(nr, s);
}

static int npc_busy(int npc) {
    return ch[npc].action != AC_IDLE;
}

static void say_word(struct dlg_session *s, const char *word) {
    s->msg = NT_TEXT;
    s->tell = TELL_WINDOW;
    s->quiet = 0;
    snprintf(s->word, sizeof(s->word), "%s", word);
}

static void play(int nr) {
    struct dlg_session *s = sessions + nr;
    int driver = s->topic, *statep, before, len, tell, msg, restored = 0;

    while (s->steps < MAX_STEPS) {
        if (npc_busy(s->npc)) {
            if (ticker - s->since < BUSY_WAIT) return; // go on in the next tick
            if (!s->len) {
                if (s->heard >= 0 && (statep = dlg_state(s->cn, driver)) && *statep < s->heard) *statep = s->heard;
                close_session(nr, DLG_CLOSE_BUSY);
                return;
            }
            break;
        }

        statep = dlg_state(s->cn, driver);
        before = statep ? *statep : 0;
        len = s->len;
        msg = s->msg;
        tell = s->tell;
        if (s->heard >= 0 && before < s->heard) s->tell = TELL_WINDOW;
        if (s->fallback == 1 && msg == NT_CHAR) s->tell = TELL_WINDOW; // the forced greeting

        s->steps++;
        if (!step(nr, s)) {
            s->npc = s->playing = 0;
            return;
        }
        s->tell = tell;
        if (s->len && (s->heard < 0 || !statep || *statep >= s->heard) && dlg_topic(s->cn, s->npc) != driver) break; // one quest at a time
        if (s->heard >= 0 && msg == NT_CHAR && statep && *statep < before) s->heard = -1; // the NPC starts over: a tool is lost

        if (s->len != len || msg != NT_CHAR || (statep && *statep != before)) {
            s->quiet = 0;
            if (s->fallback == 1 && s->len != len) s->fallback = 3;
            continue;
        }

        if (++s->quiet < (statep ? 1 : 2)) continue;

        // nothing to say: then an old story, or at least hello
        if (!s->len) {
            if (s->fallback == 1 && statep && dlg_stories(driver, *statep)) {
                if (s->heard < 0) s->heard = *statep;
                say_word(s, "repeat");
                s->fallback = 2;
                continue;
            }
            if (s->fallback < 3) {
                say_word(s, "hello");
                s->fallback = 3;
                continue;
            }
        }
        break;
    }

    // a condition may hold the NPC back half way through a repetition: nobody forgets what they knew
    if (s->heard >= 0 && (statep = dlg_state(s->cn, driver)) && *statep < s->heard) {
        *statep = s->heard;
        restored = !dlg_question(driver, s->heard);
    }
    if (restored) { // the question isn't open any more
        char *ptr;

        for (ptr = s->text; (ptr = strstr(ptr, "\260c4")); ptr += 3) ptr[2] = '0';
    }

    if (!s->len) {
        char buf[80];

        snprintf(buf, sizeof(buf), "%s has nothing new to say.", ch[s->npc].name);
        add_line(s, buf);
    }

    s->playing = 0;
    make_choices(s);
    send_page(nr);
}

// ---- requests ----

static void open_window(int nr, int npc) {
    struct dlg_session *s = sessions + nr;
    static unsigned int next_id = 1;
    int cn = player[nr]->cn, reason = 0;

    s->id = next_id++;
    s->cn = cn;
    s->npc = npc;
    s->page = s->playing = s->trade = s->refused = s->want_choice = 0;
    s->hp = ch[cn].hp;
    s->answered = ticker;
    s->npc_hp = npc > 0 && npc < MAXCHARS ? ch[npc].hp : 0;

    if (npc < 1 || npc >= MAXCHARS || !ch[npc].flags || (ch[npc].flags & CF_PLAYER)) reason = DLG_CLOSE_NOTHING;
    else if ((ch[npc].flags | ch[cn].flags) & CF_DEAD) reason = DLG_CLOSE_GONE;
    else if (!char_see_char(cn, npc) || !char_see_char(npc, cn)) reason = DLG_CLOSE_SIGHT;
    else if (!ch[npc].store && ch[npc].driver != CDR_MARKET && !dlg_state(cn, dlg_topic(cn, npc)) && !dlg_opener(ch[npc].driver)) reason = DLG_CLOSE_NOTHING;
    else if (char_dist(cn, npc) > OPEN_DIST) reason = DLG_CLOSE_AWAY;

    if (reason) {
        close_session(nr, reason);
        return;
    }

    s->npc_serial = ch[npc].serial;
    if (ch[npc].store || ch[npc].driver == CDR_MARKET) {
        s->trade = 1;
        s->since = ticker;
        return;
    }
    start_opening(s);
}

static void choose(int nr, int n) {
    struct dlg_session *s = sessions + nr;
    struct dlg_choice c;
    const struct dlg_quest *q;

    if (s->playing || s->trade || n < 0 || n >= s->choices) return;
    c = s->choice[n];
    s->answered = ticker;
    s->npc_hp = ch[s->npc].hp;

    switch (c.type) {
    case DLG_CHOICE_BYE:
        close_session(nr, DLG_CLOSE_CHOICE);
        return;
    case DLG_CHOICE_OLDWORK:
        show_old_work(nr);
        return;
    case DLG_CHOICE_REOPEN:
        if (!questlog_can_reopen(s->cn, c.arg)) return;
        questlog_reopen(s->cn, c.arg);
        start_playing(s, NT_CHAR);
        s->briefed = 1;
        return;
    case DLG_CHOICE_AGAIN:
        start_playing(s, NT_CHAR);
        s->briefed = 1;
        if ((q = dlg_current(s->cn, s->topic))) replay_from(s, dlg_replay_start(q, *dlg_state(s->cn, q->driver)));
        return;
    case DLG_CHOICE_GIVE:
        start_playing(s, NT_GIVE);
        s->item = c.arg;
        return;
    case DLG_CHOICE_WORD:
        start_playing(s, NT_TEXT);
        snprintf(s->word, sizeof(s->word), "%s", c.word);
        return;
    }
}

void dialogue_receive(int nr, const unsigned char *data, int len) {
    struct dlg_session *s = sessions + nr;

    if (len < 1 || player[nr]->state != ST_NORMAL) return;

    switch (data[0]) {
    case 0: // subscribe
        if (len < 2) return;
        player[nr]->dlg_features = data[1];
        bzero(player[nr]->dlgmark, sizeof(player[nr]->dlgmark));
        bzero(s, sizeof(*s));
        return;
    case 1: // open
        if (len < 3 || !(player[nr]->dlg_features & SUB_WINDOWS)) return;
        s->want_open = 1 + data[1] + (data[2] << 8);
        return;
    case 2: // choose
        if (len < 8 || !(player[nr]->dlg_features & SUB_WINDOWS) || !s->npc) return;
        if (*(unsigned int *)(data + 1) != s->id || (data[5] | (data[6] << 8)) != s->page) return; // an old page
        s->want_choice = 1 + data[7];
        return;
    case 3: // close
        if (len < 5 || !(player[nr]->dlg_features & SUB_WINDOWS) || !s->npc) return;
        if (*(unsigned int *)(data + 1) == s->id && !s->playing) s->npc = s->trade = 0;
        return;
    }
}

// Is there a reason to close the window?
static int check_session(struct dlg_session *s) {
    int cn = s->cn, npc = s->npc;

    if (!ch[npc].flags || ch[npc].serial != s->npc_serial || ((ch[npc].flags | ch[cn].flags) & CF_DEAD)) return DLG_CLOSE_GONE;
    if (char_dist(cn, npc) > CLOSE_DIST) return DLG_CLOSE_AWAY;
    // the imp and the freed student vanish after their last word: it stays to be read
    if (!(ch[npc].flags & CF_INVISIBLE) && !char_see_char(cn, npc)) return DLG_CLOSE_SIGHT;
    if (ch[cn].hp < s->hp) return DLG_CLOSE_FIGHT;
    s->hp = ch[cn].hp;

    return 0;
}

static void abandon(struct dlg_session *s) { // in the middle of a repetition
    int *statep;

    if (s->playing && s->heard >= 0 && (statep = dlg_state(s->cn, s->topic)) && *statep < s->heard) *statep = s->heard;
}

void dialogue_tick(int nr) {
    struct dlg_session *s = sessions + nr;
    int reason, n;

    if (!(player[nr]->dlg_features & SUB_WINDOWS)) return;

    if (s->npc && (int)player[nr]->cn != s->cn) s->npc = 0;
    if (s->npc && (reason = check_session(s))) {
        abandon(s);
        close_session(nr, reason);
        if (!player[nr]) return;
    }

    if (s->want_open && !s->playing && ticker - s->last_open >= TICKS / 4) {
        n = s->want_open - 1;
        s->want_open = 0;
        s->last_open = ticker;
        open_window(nr, n);
    } else if (s->want_choice && s->npc) {
        n = s->want_choice - 1;
        s->want_choice = 0;
        choose(nr, n);
    }
    if (!player[nr] || !s->npc) return;

    if (s->trade) {
        // a walking customer is sent away by check_merchant()
        if (ch[s->cn].action == AC_IDLE) {
            if (ch[s->npc].driver == CDR_MARKET) market_open(s->cn, s->npc);
            else ch[s->cn].merchant = s->npc;
            close_session(nr, DLG_CLOSE_TRADE);
        } else if (ticker - s->since > BUSY_WAIT) close_session(nr, DLG_CLOSE_BUSY);
        return;
    }

    if (s->playing) play(nr);
}

void dialogue_send_markers(int nr) {
    struct wire w;
    int cn, co, x, y, mark, flags;
    unsigned char sig;

    if (!player[nr] || !(player[nr]->dlg_features & SUB_MARKERS)) return;
    if ((ticker + nr) % MARKER_TICKS) return;
    if (!(cn = player[nr]->cn)) return;

    for (co = getfirst_char(); co; co = getnext_char(co)) {
        if (ch[co].flags & CF_PLAYER) continue;

        x = ch[co].x - ch[cn].x + DIST(nr);
        y = ch[co].y - ch[cn].y + DIST(nr);
        if (x < 0 || y < 0 || x > DIST(nr) * 2 || y > DIST(nr) * 2) continue;
        if (player[nr]->cmap[x + y * (DIST(nr) * 2 + 1)].cn != co) continue; // only who the map shows

        mark = dlg_marker(cn, co, &flags);
        sig = mark | (flags << 4);
        if (player[nr]->dlgmark[co] == sig) continue;

        w.len = 0;
        put(&w, co, 2);
        put(&w, mark, 1);
        put(&w, flags, 1);
        if (!ext_send(nr, EXT_SV_MARKER, w.buf, w.len) || !player[nr]) return;
        player[nr]->dlgmark[co] = sig;
    }
}
