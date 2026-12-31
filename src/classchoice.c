/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Class picks: /class, the trainer (Maren in Aston, respec_driver in
 * aston.c) and the messages to clients. The rules are in classpick.c.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "command.h"
#include "config.h"
#include "create.h"
#include "database.h"
#include "drdata.h"
#include "drvlib.h"
#include "ext.h"
#include "log.h"
#include "regen.h"
#include "see.h"
#include "skill.h"
#include "talk.h"
#include "telemetry.h"
#include "tool.h"
#include "classpick.h"
#include "classfight.h"

#define TRAINER_DIST 12 // how near the trainer must be, as for unlearning

struct classpick_ppd *classpick_of(int cn) {
    struct classpick_ppd *p = get_data(cn, DRD_CLASSPICK_PPD, sizeof(struct classpick_ppd));

    return p && p->version > 0 ? p : NULL;
}

// The price of a change in demon essences. Here is the place to take them
// (essence_pay(cn, essence) of the force weld, docs/forceweld.md); until
// that is part of the game every change is free.
int classpick_pay(int cn, int essence) {
    return 1;
}

static const char *pool_name(int pool) {
    return pool == POOL_WARRIOR ? "warrior" : "mage";
}

static void changed(int cn) {
    update_char(cn);
    ch[cn].flags |= CF_UPDATE;
    classchoice_send(cn);
}

// what he can take now, as "Warcry, Charge"
static void list_open(const struct classpick_ppd *p, int cn, int pool, char *buf, int size) {
    int n, v, len = 0;

    buf[0] = 0;
    for (n = 0; n < PICK_POOL; n++) {
        v = classpick_skill(pool, n);
        if (!classpick_has(p, v) && len < size) len += snprintf(buf + len, size - len, "%s%s", len ? ", " : "", skill[v].name);
    }
}

static void remind(int cn) {
    struct classpick_ppd *p = classpick_of(cn);
    char buf[120];
    int pool;

    if (!classpick_on() || !p) return;

    for (pool = 0; pool < POOLS; pool++) {
        if (!classpick_open(p, cn, pool)) continue;
        list_open(p, cn, pool, buf, sizeof(buf));
        log_char(cn, LOG_SYSTEM, 0, "\260c2Thou mayest choose a %s skill: %s. Type /class pick and its name.", pool_name(pool), buf);
    }
}

void classchoice_new(int cn) {
    struct classpick_ppd *p;

    if (!classpick_on()) return; // made with the switch off: a character of 3.5 for good
    if (!(p = set_data(cn, DRD_CLASSPICK_PPD, sizeof(struct classpick_ppd)))) return;
    classpick_start(p, cn);
}

// before update_char() of a login
void classchoice_login(int cn) {
    struct classpick_ppd *p = classpick_of(cn);

    if (p && classpick_fit(p, cn)) dlog(cn, 0, "skills fitted to his class picks, switch %s", classpick_on() ? "on" : "off");
}

void classchoice_enter(int cn) {
    if (!classpick_on()) return;
    classchoice_send(cn);
    remind(cn);
}

void classchoice_levelup(int cn) {
    if (!classpick_on() || ch[cn].level != PICK_LEVEL2) return;
    classchoice_send(cn);
    remind(cn);
}

void classchoice_seyan(int cn) {
    struct classpick_ppd *p = classpick_of(cn);

    if (!p) {
        if (!classpick_on()) return;
        if (!(p = set_data(cn, DRD_CLASSPICK_PPD, sizeof(struct classpick_ppd)))) return;
    }
    classpick_seyan(p, cn);
    changed(cn);
    remind(cn);
}

static const char *why(int res) {
    switch (res) {
    case PICK_OK:
        return "Done.";
    case PICK_OFF:
        return "Skills cannot be chosen in this world.";
    case PICK_OLD:
        return "Thou hast learned all the skills of thy class the old way. Maren in Aston can let thee choose anew.";
    case PICK_NOT_A_PICK:
        return "That is not a skill thy class can choose.";
    case PICK_HAVE:
        return "Thou hast chosen that skill already.";
    case PICK_FULL:
        return "Thou hast made all thy choices. Maren in Aston can change one.";
    case PICK_LEVEL:
        return "The second choice comes at level 10.";
    case PICK_NOT_CHOSEN:
        return "Thou hast not chosen the skill thou wouldst give up.";
    case PICK_SAME_POOL:
        return "A warrior's skill can only give way to a warrior's skill, and a mage's to a mage's.";
    default:
        return "Thou canst not pay for that.";
    }
}

static int pick(int cn, int v) {
    struct classpick_ppd none = {0}, *p = classpick_of(cn);
    int res = classpick_choose(p ? p : &none, cn, v);

    if (res == PICK_OK) {
        changed(cn);
        dlog(cn, 0, "chose %s", skill[v].name);
        tel("classpick", "id=%d lvl=%d what=pick skill=%d from=0 essence=0", ch[cn].ID, ch[cn].level, v);
        log_char(cn, LOG_SYSTEM, 0, "\260c2Thou hast learned %s.%s", skill[v].name, classpick_is_new(v) ? " Raise it with /class raise." : "");
        remind(cn);
    } else log_char(cn, LOG_SYSTEM, 0, "%s", why(res));

    return res;
}

static int change(int cn, int from, int to, char *reply, int size) {
    struct classpick_ppd none = {0}, *p = classpick_of(cn), try;
    int res, essence, before;

    if (!p) p = &none;
    essence = classpick_change_price(p);

    if (!regen_is_free(cn)) {
        snprintf(reply, size, "Not while thy blood is up, %s. Come back when thou hast caught thy breath.", ch[cn].name);
        return PICK_PRICE;
    }

    // would it work? He pays only if so
    try = *p;
    if (!classpick_on()) res = PICK_OFF;
    else if (p->version < 1) res = PICK_OLD;
    else res = PICK_OK;
    if (res == PICK_OK && classpick_has(p, from) && !classpick_has(p, to) && classpick_pool(from) == classpick_pool(to) && essence && !classpick_pay(cn, essence)) res = PICK_PRICE;

    if (res == PICK_OK) {
        before = ch[cn].exp_used;
        if ((res = classpick_change(&try, cn, from, to)) == PICK_OK) {
            *p = try;
            changed(cn);
            dlog(cn, 0, "gave up %s for %s, %d essence", skill[from].name, skill[to].name, essence);
            tel("classpick", "id=%d lvl=%d what=change skill=%d from=%d essence=%d", ch[cn].ID, ch[cn].level, to, from, essence);
            snprintf(reply, size, "It is done. Thou hast forgotten %s and learned %s, which is %d now. %d experience is thine to spend.", skill[from].name, skill[to].name, ch[cn].value[1][to], before - ch[cn].exp_used);
            return res;
        }
    }
    snprintf(reply, size, "%s", why(res));

    return res;
}

static int anew(int cn, char *reply, int size) {
    struct classpick_ppd *p = classpick_of(cn);
    int before = ch[cn].exp_used;

    if (!classpick_on()) snprintf(reply, size, "%s", why(PICK_OFF));
    else if (p) snprintf(reply, size, "Thou hast chosen already. Say change, the skill to forget, to, and the skill to learn.");
    else if (!regen_is_free(cn)) snprintf(reply, size, "Not while thy blood is up, %s.", ch[cn].name);
    else if ((p = set_data(cn, DRD_CLASSPICK_PPD, sizeof(struct classpick_ppd)))) {
        classpick_start(p, cn);
        changed(cn);
        dlog(cn, 0, "gave up the old way to choose his skills, %d exp freed", before - ch[cn].exp_used);
        tel("classpick", "id=%d lvl=%d what=anew skill=0 from=0 essence=0", ch[cn].ID, ch[cn].level);
        snprintf(reply, size, "It is done. The %d experience is thine to spend again. Now choose.", before - ch[cn].exp_used);
        remind(cn);
        return 1;
    } else return 0;

    return 1;
}

// line is what the trainer heard, as in 'Name says: "change warcry to charge"'
int classchoice_trainer(int cn, const char *line, char *reply, int size) {
    const char *p = strchr(line, '"'), *to, *end;
    int from, v;

    if (!classpick_on() || !p) return 0;
    p++;
    while (isspace((unsigned char)*p)) p++;

    if (!strncasecmp(p, "choose anew", 11)) {
        const char *q = p + 11;

        while (isspace((unsigned char)*q)) q++;
        if (!strncasecmp(q, "yes", 3)) return anew(cn, reply, size);
        snprintf(reply, size, "Then thou wilt forget all the skills thy class can choose from, get all their experience back and choose again. There is no way back to having them all. Say choose anew yes if thou art certain.");
        return 1;
    }
    if (strncasecmp(p, "change", 6) || isalnum((unsigned char)p[6])) return 0;
    p += 6;
    while (isspace((unsigned char)*p)) p++;

    for (end = p; *end && *end != '"'; end++);
    while (end > p && !isalnum((unsigned char)end[-1])) end--;
    for (to = p; to + 4 <= end && strncasecmp(to, " to ", 4); to++);
    if (to + 4 > end) {
        snprintf(reply, size, "Say change, the skill to forget, to, and the skill to learn, as in: change warcry to charge.");
        return 1;
    }
    from = classpick_find(p, to - p);
    v = classpick_find(to + 4, end - to - 4);
    if (from == -1 || v == -1) {
        snprintf(reply, size, "%s", why(PICK_NOT_A_PICK));
        return 1;
    }
    change(cn, from, v, reply, size);

    return 1;
}

static int near_trainer(int cn) {
    int co;

    for (co = getfirst_char(); co; co = getnext_char(co)) {
        if (ch[co].driver == CDR_RESPEC && char_dist(cn, co) <= TRAINER_DIST && char_see_char(cn, co)) return 1;
    }
    return 0;
}

static void show(int cn) {
    struct classpick_ppd *p = classpick_of(cn);
    int n;

    if (!classpick_on() || !p) {
        log_char(cn, LOG_SYSTEM, 0, "%s", why(classpick_on() ? PICK_OLD : PICK_OFF));
        return;
    }
    for (n = 0; n < PICKS_MAX; n++) {
        if (p->pick[n]) log_char(cn, LOG_SYSTEM, 0, "%s: %d (%d raised)", skill[p->pick[n]].name, ch[cn].value[0][p->pick[n]], ch[cn].value[1][p->pick[n]]);
    }
    if (!p->pick[0]) log_char(cn, LOG_SYSTEM, 0, "Thou hast not chosen a skill yet.");
    remind(cn);
}

// today's client has no button for the new skills
static void raise(int cn, char *ptr) {
    struct classpick_ppd *p = classpick_of(cn);
    char *num = ptr + strlen(ptr);
    int v, times = 1, done = 0;

    while (num > ptr && isdigit((unsigned char)num[-1])) num--;
    if (*num) times = atoi(num);

    v = classpick_find(ptr, num - ptr);
    if (!classpick_on() || !p || v == -1 || !classpick_has(p, v)) {
        log_char(cn, LOG_SYSTEM, 0, "Thou canst raise the skills thou hast chosen: /class raise charge 5.");
        return;
    }
    while (done < times && done < 100 && raise_value(cn, v)) done++;
    if (done) classchoice_send(cn);
    log_char(cn, LOG_SYSTEM, 0, "%s is %d now%s", skill[v].name, ch[cn].value[1][v], done < times ? ". Thou canst not raise it further yet." : ".");
}

int classchoice_command(int cn, char *ptr) {
    int len, v;

    if ((len = cmdcmp(ptr, "classpicks", 10)) && (ch[cn].flags & CF_GOD)) { // for tests: this area server only, until it stops
        ptr += len;
        while (isspace((unsigned char)*ptr)) ptr++;
        if (!strncasecmp(ptr, "on", 2)) config_data.class_picks = 1;
        else if (!strncasecmp(ptr, "off", 3)) config_data.class_picks = 0;
        log_char(cn, LOG_SYSTEM, 0, "Class picks are %s in area %d.", classpick_on() ? "on" : "off", areaID);
        return 1;
    }
    if (!(len = cmdcmp(ptr, "class", 5))) return -1;
    if (!classpick_on()) return -1; // no such command in 3.5

    ptr += len;
    while (isspace((unsigned char)*ptr)) ptr++;

    if (!strncasecmp(ptr, "pick ", 5)) {
        ptr += 5;
        if ((v = classpick_find(ptr, strlen(ptr))) == -1) log_char(cn, LOG_SYSTEM, 0, "%s", why(PICK_NOT_A_PICK));
        else pick(cn, v);
    } else if (!strncasecmp(ptr, "raise ", 6)) raise(cn, ptr + 6);
    else show(cn);

    return 1;
}

// ----- messages, docs/protocol.md -----

void classchoice_send(int cn) {
    unsigned char buf[8 + POOLS * PICK_POOL * 6];
    struct classpick_ppd *p = classpick_of(cn);
    int nr = ch[cn].player, pool, n, v, len = 6, cnt = 0;

    if (!(ch[cn].flags & CF_PLAYER) || !nr || !player[nr]) return;

    buf[0] = 1;
    buf[1] = (classpick_on() ? 1 : 0) | (p ? 0 : 2);
    buf[2] = p ? classpick_open(p, cn, POOL_WARRIOR) : 0;
    buf[3] = p ? classpick_open(p, cn, POOL_MAGE) : 0;
    buf[4] = p ? classpick_change_price(p) : 0;

    for (pool = 0; pool < POOLS; pool++) {
        if (!classpick_uses_pool(ch[cn].flags, pool)) continue;
        for (n = 0; n < PICK_POOL; n++) {
            v = classpick_skill(pool, n);
            if (!p && classpick_is_new(v)) continue;
            buf[len++] = v;
            buf[len++] = pool;
            buf[len++] = p ? classpick_has(p, v) : 1;
            buf[len++] = ch[cn].value[1][v];
            buf[len++] = ch[cn].value[0][v] & 255;
            buf[len++] = ch[cn].value[0][v] >> 8;
            cnt++;
        }
    }
    buf[5] = cnt;
    ext_send(nr, EXT_SV_CLASS, buf, len);
}

void classchoice_receive(int nr, const unsigned char *data, int len) {
    char reply[256];
    int cn;

    if (len < 1 || nr < 1 || nr >= MAXPLAYER || !player[nr]) return;
    cn = player[nr]->cn;
    if (cn < 1 || cn >= MAXCHARS || !(ch[cn].flags & CF_PLAYER)) return;

    switch (data[0]) {
    case 1: // how do things stand?
        classchoice_send(cn);
        break;
    case 2: // pick [skill]
        if (len >= 2) pick(cn, data[1]);
        break;
    case 3: // change [skill given up] [skill learned]
        if (len < 3) break;
        if (!near_trainer(cn)) snprintf(reply, sizeof(reply), "Only Maren in Aston can do that.");
        else change(cn, data[1], data[2], reply, sizeof(reply));
        log_char(cn, LOG_SYSTEM, 0, "%s", reply);
        break;
    case 4: // use [skill] [character, 0: whoever he fights or is near]
        if (len >= 4) classfight_cast(cn, data[1], data[2] + data[3] * 256);
        break;
    default:
        break; // a newer client may know more than we do
    }
}
