/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Hardcore characters in the game: /hardcore and the texts, see hardcore.h.
 */

#include <ctype.h>
#include <strings.h>

#include "server.h"
#include "combat.h"
#include "database.h"
#include "date.h"
#include "drdata.h"
#include "log.h"
#include "player.h"
#include "regen.h"
#include "talk.h"
#include "telemetry.h"
#include "tool.h"
#include "hardcore.h"

static struct {
    int cn, serial; // whose question this is
    struct hardcore_ask ask;
} asked[MAXPLAYER];

int hardcore_no_save(int cn) {
    if (!is_hardcore(cn)) return 0;

    log_char(cn, LOG_SYSTEM, 0, "Hardcore characters get no saves.");
    return 1;
}

static int hours(int level) {
    return death_minutes(level, hardcore_loss(level, level2exp(level), 0)) / 60 + 0.5;
}

static void rules(int cn) {
    log_char(cn, LOG_SYSTEM, 0, "A hardcore character gets %d%% more experience from everything and a %d%% better chance of rare finds, but loses %d times as much when dying and has no saves.", HARDCORE_EXP, HARDCORE_LOOT, HARDCORE_DEATH);
    log_char(cn, LOG_SYSTEM, 0, "One death costs about %d hours of play at level 25, %d at level 50, %d at level 75 and %d at level 100. Level and skills stay, but the lost experience has to be earned again before anything can be raised.",
             hours(25), hours(50), hours(75), hours(100));
}

static const char *why_not(int reason) {
    switch (reason) {
    case HC_OFF:
        return "There are no hardcore characters on this server.";
    case HC_IS:
        return "Thou art a hardcore character already.";
    case HC_LEFT:
        return "Thou gavest up being hardcore. There is no way back.";
    case HC_SEYAN:
        return "Only a new character can become hardcore, not one who started over as a Seyan'Du.";
    case HC_FIGHT:
        return "Thou canst not stop being hardcore in combat, or while something is after thee. Go to a blue square and wait a few seconds.";
    case HC_PLACE:
        return "Thou canst stop being hardcore only on a blue square.";
    default:
        return "Only a new character below level 5 can become hardcore.";
    }
}

_Static_assert(HARDCORE_LEVEL == 5, "why_not() says level 5");

// A new character hears of it until his first experience.
void hardcore_enter(int cn) {
    struct hardcore_ppd *p;

    if (!hardcore_on || ch[cn].exp || !(p = set_data(cn, DRD_HARDCORE_PPD, sizeof(struct hardcore_ppd)))) return;
    if (hardcore_may_join(ch[cn].flags, ch[cn].level, p) != HC_MAY) return;

    log_char(cn, LOG_SYSTEM, 0, "\260c2Hardcore: more experience, but death costs %d times as much. New characters may choose it below level %d, type /hardcore to read more.", HARDCORE_DEATH, HARDCORE_LEVEL);
}

static void join(int cn, struct hardcore_ppd *p) {
    ch[cn].flags |= CF_HARDCORE;
    ch[cn].saves = 0;
    p->since = realtime;
    log_char(cn, LOG_SYSTEM, 0, "\260c3Thou art a hardcore character now. Take care.");
}

// the same combat as for regeneration: a monster still looking for him counts
static int may_leave(int cn) {
    return hardcore_may_leave(!regen_is_free(cn), (map[ch[cn].x + ch[cn].y * MAXMAP].flags & MF_RESTAREA) != 0);
}

static void leave(int cn, struct hardcore_ppd *p) {
    ch[cn].flags &= ~CF_HARDCORE;
    ch[cn].saves = 0; // the next level brings one
    p->left = max(1, realtime);
    log_char(cn, LOG_SYSTEM, 0, "\260c3Thou art a normal character now.");
}

int hardcore_command(int cn, char *ptr) {
    int nr = ch[cn].player, n, may, hardcore = (ch[cn].flags & CF_HARDCORE) != 0;
    struct hardcore_ppd *p;
    struct hardcore_ask *a;
    char word[20];

    if (nr < 1 || nr >= MAXPLAYER || !(ch[cn].flags & CF_PLAYER)) return 1;
    if (!(p = set_data(cn, DRD_HARDCORE_PPD, sizeof(struct hardcore_ppd)))) return 1;

    if (ch[cn].flags & CF_DEAD) return 1; // leaving now would make this death cheap

    while (isspace((unsigned char)*ptr)) ptr++;

    if (ch[cn].flags & CF_GOD) { // for tests: this area server only, until it stops
        if (!strcasecmp(ptr, "switch on")) hardcore_on = 1;
        if (!strcasecmp(ptr, "switch off")) hardcore_on = 0;
        if (!strncasecmp(ptr, "switch", 6)) {
            log_char(cn, LOG_SYSTEM, 0, "Hardcore characters are %s in area %d. Change with /hardcore switch on or off.", hardcore_on ? "on" : "off", areaID);
            return 1;
        }
    }

    for (n = 0; n < (int)sizeof(word) - 1 && isalpha((unsigned char)*ptr);) word[n++] = *ptr++;
    word[n] = 0;

    if (asked[nr].cn != cn || asked[nr].serial != ch[cn].serial) {
        bzero(asked + nr, sizeof(asked[nr]));
        asked[nr].cn = cn;
        asked[nr].serial = ch[cn].serial;
    }
    a = &asked[nr].ask;

    may = hardcore_may_join(ch[cn].flags, ch[cn].level, p);

    switch (hardcore_answer(a, word, realtime)) {
    case HC_ASK1:
        if (a->want == HC_JOIN) {
            if (may != HC_MAY) break;
            rules(cn);
            log_char(cn, LOG_SYSTEM, 0, "\260c3Nobody gives back what a death took, whatever the reason: a lost connection, lag or another player. Is that what thou wantest? Type /hardcore yes");
            return 1;
        }
        if (!hardcore) {
            bzero(a, sizeof(*a));
            log_char(cn, LOG_SYSTEM, 0, "Thou art not a hardcore character.");
            return 1;
        }
        if ((may = may_leave(cn)) != HC_MAY) break;
        log_char(cn, LOG_SYSTEM, 0, "\260c3A normal character loses the mark and the %d%% more experience, and can never be hardcore again. What was lost stays lost. Is that what thou wantest? Type /hardcore yes", HARDCORE_EXP);
        return 1;
    case HC_ASK2:
        if (a->want == HC_JOIN) log_char(cn, LOG_SYSTEM, 0, "\260c3Last question: %d times the loss, no saves, from now on. Type /hardcore sure to become a hardcore character.", HARDCORE_DEATH);
        else log_char(cn, LOG_SYSTEM, 0, "\260c3Last question: there is no way back. Type /hardcore sure to become a normal character.");
        return 1;
    case HC_DONE:
        n = a->want;
        bzero(a, sizeof(*a));
        if (n == HC_JOIN) {
            if (may != HC_MAY) break; // he may have gained a level since
            join(cn, p);
        } else {
            if (!hardcore) return 1;
            if ((may = may_leave(cn)) != HC_MAY) break; // things may have changed since he was asked
            leave(cn, p);
        }
        reset_name(cn);
        tel("hardcore", "id=%d lvl=%d what=%s deaths=%d", ch[cn].ID, ch[cn].level, n == HC_JOIN ? "join" : "leave", ch[cn].deaths);
        dlog(cn, 0, "%s", n == HC_JOIN ? "became hardcore" : "gave up being hardcore");
        return 1;
    default:
        if (hardcore) {
            if (hardcore_on) log_char(cn, LOG_SYSTEM, 0, "Thou art a hardcore character. A death now costs %d experience points. To become a normal character, type /hardcore leave", player_death_loss(cn));
            else log_char(cn, LOG_SYSTEM, 0, "Thou art a hardcore character, but the rules for them are off on this server. To become a normal character, type /hardcore leave");
            return 1;
        }
        if (may != HC_MAY) break;
        rules(cn);
        log_char(cn, LOG_SYSTEM, 0, "To become a hardcore character, type /hardcore join");
        return 1;
    }

    bzero(a, sizeof(*a));
    log_char(cn, LOG_SYSTEM, 0, "%s", why_not(may));
    return 1;
}
