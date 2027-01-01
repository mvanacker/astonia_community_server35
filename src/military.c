/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#include "server.h"
#include "hardcore.h"
#include "log.h"
#include "notify.h"
#include "direction.h"
#include "do.h"
#include "drdata.h"
#include "see.h"
#include "talk.h"
#include "tool.h"
#include "date.h"
#include "libload.h"
#include "drvlib.h"
#include "database.h"
#include "military.h"
#include "chat.h"
#include "statistics.h"
#include "strbuf.h"
#include "telemetry.h"
#include "econ.h"

// library helper functions needed for init
int ch_driver(int nr, int cn, int ret, int lastact); // character driver (decides next action)
int it_driver(int nr, int in, int cn); // item driver (special cases for use)
int ch_died_driver(int nr, int cn, int co); // called when a character dies
int ch_respawn_driver(int nr, int cn); // called when an NPC is about to respawn

// EXPORTED - character/item driver
int driver(int type, int nr, int obj, int ret, int lastact) {
    switch (type) {
    case CDT_DRIVER:
        return ch_driver(nr, obj, ret, lastact);
    case CDT_ITEM:
        return it_driver(nr, obj, ret);
    case CDT_DEAD:
        return ch_died_driver(nr, obj, ret);
    case CDT_RESPAWN:
        return ch_respawn_driver(nr, obj);
    default:
        return 0;
    }
}

//-----------------------

struct qa {
    char *word[20];
    char *answer;
    int answer_code;
};

struct qa qa[] = {
    {{"how", "are", "you", NULL}, "I'm fine!", 0},
    {{"hello", NULL}, "Hello, %s!", 0},
    {{"hi", NULL}, "Hi, %s!", 0},
    {{"greetings", NULL}, "Greetings, %s!", 0},
    {{"hail", NULL}, "And hail to you, %s!", 0},
    {{"help", NULL}, "Sorry, I'm just a merchant, %s!", 0},
    {{"what's", "up", NULL}, "Everything that isn't nailed down.", 0},
    {{"what", "is", "up", NULL}, "Everything that isn't nailed down.", 0},
    {{"what's", "your", "name", NULL}, NULL, 1},
    {{"what", "is", "your", "name", NULL}, NULL, 1},
    {{"who", "are", "you", NULL}, NULL, 1},
    {{"repeat", NULL}, NULL, 2},
    {{"mission", NULL}, NULL, 10},
    {{"another", NULL}, NULL, 10},
    {{"very", "easy", NULL}, NULL, 11},
    {{"easy", NULL}, NULL, 12},
    {{"normal", NULL}, NULL, 13},
    {{"hard", NULL}, NULL, 14},
    {{"very", "hard", NULL}, NULL, 15},
    {{"impossible", NULL}, NULL, 16},
    {{"insane", NULL}, NULL, 17},
    {{"failed", NULL}, NULL, 18},
    {{"end", NULL}, NULL, 18},
    {{"end", "mission", NULL}, NULL, 18},
    {{"stop", NULL}, NULL, 18},
    {{"hear", NULL}, NULL, 19},
    {{"progress", NULL}, NULL, 19},
    {{"reset", NULL}, NULL, 20},
    {{"promote", NULL}, NULL, 21},
    {{"finish", NULL}, NULL, 22},
    {{"level", NULL}, NULL, 23},
    {{"levels", NULL}, NULL, 23},
    {{"how", "many", NULL}, NULL, 25},
    {{"how", "much", NULL}, NULL, 25}};

void lowerstrcpy(char *dst, char *src) {
    while (*src) *dst++ = tolower(*src++);
    *dst = 0;
}

// Returns an answer code: those of qa[], or 24 with *count, *level and *what
// (MISSION_DEMONS, MISSION_DIG or -1) set if he named a mission.
int analyse_text_driver(int cn, int type, char *text, int co, int *count, int *level, int *what) {
    char word[256];
    char wordlist[20][256];
    int n, w, q;

    // ignore game messages
    if (type == LOG_SYSTEM || type == LOG_INFO) return 0;

    // ignore our own talk
    if (cn == co) return 0;

    if (!(ch[co].flags & CF_PLAYER)) return 0;

    if (char_dist(cn, co) > 12) return 0;

    if (!char_see_char(cn, co)) return 0;

    while (isalpha(*text)) text++;
    while (isspace(*text)) text++;
    while (isalpha(*text)) text++;
    if (*text == ':') text++;
    while (isspace(*text)) text++;
    if (*text == '"') text++;

    n = w = 0;
    while (*text) {
        switch (*text) {
        case ' ':
        case ',':
        case ':':
        case '?':
        case '!':
        case '"':
        case '.':
            if (n) {
                word[n] = 0;
                lowerstrcpy(wordlist[w], word);
                if (strcasecmp(wordlist[w], ch[cn].name)) {
                    if (w < 20) w++;
                }
            }
            n = 0;
            text++;
            break;
        default:
            word[n++] = *text++;
            if (n > 250) return 0;
            break;
        }
    }

    if (w) {
        for (q = 0; q < sizeof(qa) / sizeof(struct qa); q++) {
            for (n = 0; n < w && qa[q].word[n]; n++) {
                if (strcmp(wordlist[n], qa[q].word[n])) break;
            }
            if (n == w && !qa[q].word[n]) {
                if (qa[q].answer) quiet_say(cn, qa[q].answer, ch[co].name, ch[cn].name);
                else switch (qa[q].answer_code) {
                    case 1:
                        quiet_say(cn, "I'm %s.", ch[cn].name);
                        FALLTHROUGH;
                    default:
                        return qa[q].answer_code;
                    }
                return 42;
            }
        }
        if (mission_words(wordlist, w, count, level, what)) return 24;
    }

    return 42;
}

static char *diff_name[7] = {
    "very easy",
    "easy",
    "normal",
    "hard",
    "very hard",
    "impossible",
    "insane"};

static int is_dig(const struct mission *m) {
    return m->type != MISSION_DEMONS;
}

static void list_lengths(char *buf, size_t size, int per, int marked) {
    char *between;
    int n, len = 0;

    for (n = 0; n < MISSION_LENGTH_CNT; n++) {
        if (!n) between = "";
        else if (n < MISSION_LENGTH_CNT - 1) between = ", ";
        else between = " or ";
        len = sapp(buf, size, len, marked ? "%s\260c4%d\260c0" : "%s%d", between, mission_length[n] * per);
    }
}

static int silver_per(const struct military_ppd *ppd) {
    return mission_silver[ppd->pick_depth / 10 - 1];
}

// Tell him what demons or silver of the level he chose pay, and how much of
// it he can take on. The dialogue window (dialogue.c) makes a choice of every
// word marked with colour 4 and has room for 4 with its farewell, so no answer
// of the governor marks more than that.
static void offer_mission(int cn, int co, struct military_ppd *ppd, int type) {
    char buf[256];
    int rank, per;

    // adjust military exp for rank if the player gained a rank elsewhere
    rank = get_army_rank_int(co);
    if (rank * rank * rank > ppd->military_pts) ppd->military_pts = rank * rank * rank;
    army_promotion(cn, co); // points from before there were ranks above Warlord

    ppd->offered = type + 1;

    if (type == MISSION_DIG) {
        ppd->pick_depth = mission_depth_clamp(ppd->pick_depth ? ppd->pick_depth : ch[co].level / 10 * 10, ch[co].level);
        per = silver_per(ppd);
        list_lengths(buf, ASIZE(buf), per, 0);
        say(cn, "I need silver, %s, dug by yourself in the level %d part of the Mine, and you may keep it. I pay the same for every unit: %d experience at your rank and %d military points for %d. Tell me \260c4how much\260c0 you will dig: %s. You may also ask for another \260c4level\260c0, or for \260c4demons\260c0.",
            ch[co].name, ppd->pick_depth, mission_exp_for(ppd->pick_depth, ppd->military_pts), mission_points_for(ppd->pick_depth), 100 * per, buf);
        return;
    }

    ppd->pick_level = mission_clamp(ppd->pick_level ? ppd->pick_level : ch[co].level, ch[co].level);
    list_lengths(buf, ASIZE(buf), 1, 0);
    say(cn, "I need demons slain in the Pentagram Quest, %s, and I pay the same for every one of them: %d experience for a level %d demon at your rank, and %d military points for a hundred. Tell me \260c4how many\260c0 you will take on: %s. You may also ask for demons of another \260c4level\260c0, or for \260c4silver\260c0 to dig.",
        ch[co].name, mission_exp_for(ppd->pick_level, ppd->military_pts) / 100, ppd->pick_level, mission_points_for(ppd->pick_level), buf);
}

// The same list with a choice for each.
static void offer_lengths(int cn, int co, struct military_ppd *ppd) {
    char buf[256];

    if (ppd->offered == MISSION_DIG + 1) {
        ppd->pick_depth = mission_depth_clamp(ppd->pick_depth, ch[co].level); // he may have levelled since
        list_lengths(buf, ASIZE(buf), silver_per(ppd), 1);
        say(cn, "How many units of silver from the level %d part of the Mine, %s: %s?", ppd->pick_depth, ch[co].name, buf);
        return;
    }
    ppd->pick_level = mission_clamp(ppd->pick_level, ch[co].level);
    list_lengths(buf, ASIZE(buf), 1, 1);
    say(cn, "How many level %d demons, %s: %s?", ppd->pick_level, ch[co].name, buf);
}

static void offer_levels(int cn, int co, int type) {
    char buf[512];
    int n, marked, len = 0;

    if (type == MISSION_DIG) {
        for (n = mission_depth_low(ch[co].level); n <= mission_depth_high(ch[co].level); n += 10) len = sapp(buf, ASIZE(buf), len, "%s\260c4level %d\260c0", len ? ", " : "", n);
        say(cn, "You can dig in these parts of the Mine for me, %s: %s.", ch[co].name, buf);
        return;
    }

    for (n = 0; n < 7; n++) {
        marked = n == 0 || n == 2 || n == 3 || n == 6;
        len = sapp(buf, ASIZE(buf), len, marked ? "%s\260c4%s\260c0 (%d)" : "%s%s (%d)", n ? ", " : "", diff_name[n], mission_difficulty(n, ch[co].level));
    }

    say(cn, "I can send you against demons from level %d to %d, %s: %s. Or name one yourself, like level %d.",
        mission_low(ch[co].level), mission_high(ch[co].level), ch[co].name, buf, mission_clamp(ch[co].level, ch[co].level));
}

static void display_mission(int cn, struct military_ppd *ppd) {
    char where[80];

    if (is_dig(&ppd->mis)) {
        if (ppd->mis.type == MISSION_DIG) snprintf(where, sizeof(where), "the level %d part of the Mine", ppd->mis.level);
        else snprintf(where, sizeof(where), "the Mine");
        say(cn, "Your mission is to dig %d units of silver in %s. You have dug %d, %d to go. You can \260c4end\260c0 it any time and get paid for what you have dug.",
            ppd->mis.count, where, ppd->mis.done, ppd->mis.count - ppd->mis.done);
        return;
    }
    say(cn, "Your mission is to slay %d level %d demons in the Pentagram Quest. You have slain %d, %d to go. You can \260c4end\260c0 it any time and get paid for those you have slain.",
        ppd->mis.count, ppd->mis.level, ppd->mis.done, ppd->mis.count - ppd->mis.done);
}

static void take_mission(int cn, int co, struct military_ppd *ppd, int type, int count) {
    bzero(&ppd->mis, sizeof(ppd->mis));
    ppd->mis.count = count;
    ppd->mis.type = type;
    ppd->mis.level = type == MISSION_DIG ? ppd->pick_depth : ppd->pick_level;
    ppd->mis.per = type == MISSION_DIG ? silver_per(ppd) : 1;
    ppd->mis.points = mission_points_for(ppd->mis.level);
    ppd->mis.started = realtime;
    ppd->offered = 0;

    dlog(co, 0, "took mission: %d level %d %s", count, ppd->mis.level, type == MISSION_DIG ? "silver" : "demons");
    display_mission(cn, ppd);
}

// Pay for what he has slain or dug, all of them or not, and clear the mission.
static void pay_mission(int cn, int co, struct military_ppd *ppd) {
    struct mission mis = ppd->mis;
    struct mission_reward r;
    char money[80] = "";

    bzero(&ppd->mis, sizeof(ppd->mis));
    if (!mis.done) {
        say(cn, "You haven't %s, %s. I'll remove that mission from your record. Would you like to get another \260c4mission\260c0?", is_dig(&mis) ? "dug any of it" : "slain a single one of them", ch[co].name);
        return;
    }

    mission_pay(&mis, ppd->military_pts, ch[co].prof[P_MERCENARY], &ppd->rest, &r);

    tel("mission", "id=%d lvl=%d type=%s demon=%d done=%d count=%d secs=%d exp=%d pts=%d pay=%d",
        ch[co].ID, ch[co].level, is_dig(&mis) ? "silver" : "demons", mis.level, mis.done, mis.count, mis.started ? realtime - mis.started : -1, r.exp, r.points, r.pay);

    if (r.pay) {
        ch[co].gold += r.pay;
        econ_gold(co, ECON_MISSION, r.pay);
        stats_update(co, 0, r.pay);
        ch[co].flags |= CF_ITEMS;
        snprintf(money, sizeof(money), ", and %.2fG for a mercenary", r.pay / 100.0);
    }
    say(cn, "%s, %s. %d of %d %s: that is %d experience and %d military points%s. Would you like \260c4another\260c0 mission?",
        mission_solved(&mis) ? "Well done" : "Fair enough", ch[co].name, mis.done, mis.count, is_dig(&mis) ? "units of silver dug" : "demons slain", player_exp(co, r.exp), r.points, money);

    dlog(co, 0, "mission paid: %d of %d level %d %s, %d exp, %d military pts, %d silver", mis.done, mis.count, mis.level, is_dig(&mis) ? "silver" : "demons", r.exp, r.points, r.pay);
    give_exp_bonus(co, r.exp);
    ppd->normal_exp += r.exp;
    ppd->military_pts += r.points;
    ppd->offered = is_dig(&mis) ? MISSION_DIG + 1 : MISSION_DEMONS + 1; // "another" is one of the same kind
    army_promotion(cn, co);
}

// Whether he can be offered a mission now; tells him why not.
static int may_offer(int cn, int co, struct military_ppd *ppd) {
    if (ppd->mis.count) {
        say(cn, "You already have a mission, %s. Would you like to \260c4hear\260c0 it again, or to \260c4end\260c0 it?", ch[co].name);
        return 0;
    }
    if (!get_army_rank_int(co)) {
        say(cn, "But you don't even belong to the army, %s. Talk to Seymour about enrollment.", ch[co].name);
        return 0;
    }
    return 1;
}

static int pick_level(int cn, int co, struct military_ppd *ppd, int type, int level) {
    if (type == MISSION_DIG) {
        if (level != mission_depth_clamp(level, ch[co].level)) {
            offer_levels(cn, co, type);
            return 0;
        }
        ppd->pick_depth = level;
        return 1;
    }
    if (level != mission_clamp(level, ch[co].level)) {
        say(cn, "I can only send you against demons from level %d to %d, %s.", mission_low(ch[co].level), mission_high(ch[co].level), ch[co].name);
        return 0;
    }
    ppd->pick_level = level;
    return 1;
}

void military_master_driver(int cn, int ret, int lastact) {
    struct military_ppd *ppd;
    int co, res, count = 0, level = 0, type = 0;
    struct msg *msg, *next;

    // loop through our messages
    for (msg = ch[cn].msg; msg; msg = next) {
        next = msg->next;

        if (msg->type == NT_CREATE) {
            if (ch[cn].arg) {
                ch[cn].arg = NULL;
            }
        }

        // did we see someone?
        if (msg->type == NT_CHAR) {
            co = msg->dat1;
            if (char_dist(cn, co) > 10 || !(ch[co].flags & CF_PLAYER) || !char_see_char(cn, co)) {
                remove_message(cn, msg);
                continue;
            }
            if (!(ppd = set_data(co, DRD_MILITARY_PPD, sizeof(struct military_ppd)))) {
                remove_message(cn, msg);
                continue;
            }
            if (mission_solved(&ppd->mis)) {
                pay_mission(cn, co, ppd);
                ppd->master_state = 2;
            }
            if (ppd->master_state == 0) {
                if (ppd->mis.count) {
                    say(cn, "Ah, hello %s. Any luck with your mission? Would you like to \260c4hear\260c0 it again, or to \260c4end\260c0 it?", ch[co].name);
                    ppd->master_state = 2;
                } else if (get_army_rank_int(co)) {
                    say(cn, "Hello, %s. I might have a \260c4mission\260c0 for you.", ch[co].name);
                    ppd->master_state = 2;
                } else {
                    say(cn, "Greetings, %s.", ch[co].name);
                    ppd->master_state = 1;
                }
            } else if (ppd->master_state == 1 && get_army_rank_int(co)) {
                say(cn, "Hello again, %s. I might have a \260c4mission\260c0 for you.", ch[co].name);
                ppd->master_state = 2;
            }
        }

        // talk back
        if (msg->type == NT_TEXT) {
            co = msg->dat3;
            if (!(ch[co].flags & CF_PLAYER) || !(ppd = set_data(co, DRD_MILITARY_PPD, sizeof(struct military_ppd)))) {
                remove_message(cn, msg);
                continue;
            }
            res = analyse_text_driver(cn, msg->dat1, (char *)msg->dat2, msg->dat3, &count, &level, &type);

            switch (res) {
            case 2:
                ppd->master_state = 0;
                break;
            case 10:
                if (may_offer(cn, co, ppd)) offer_mission(cn, co, ppd, ppd->offered == MISSION_DIG + 1 ? MISSION_DIG : MISSION_DEMONS);
                break;
            case 11:
            case 12:
            case 13:
            case 14:
            case 15:
            case 16:
            case 17:
                if (!may_offer(cn, co, ppd)) break;
                ppd->pick_level = mission_difficulty(res - 11, ch[co].level);
                offer_mission(cn, co, ppd, MISSION_DEMONS);
                break;
            case 18:
                if (!ppd->mis.count) say(cn, "But you did not take any \260c4mission\260c0, %s.", ch[co].name);
                else pay_mission(cn, co, ppd);
                break;
            case 19:
                if (!ppd->mis.count) say(cn, "But you do not have a \260c4mission\260c0 yet, %s.", ch[co].name);
                else display_mission(cn, ppd);
                break;
            case 20:
                if (!(ch[co].flags & CF_GOD)) break;
                bzero(&ppd->mis, sizeof(ppd->mis));
                ppd->pick_level = ppd->pick_depth = ppd->offered = 0;
                break;
            case 21:
                if (!(ch[co].flags & CF_GOD)) break;
                give_military_pts(cn, co, 100, 1);
                break;
            case 22:
                if (!(ch[co].flags & CF_GOD)) break;
                ppd->mis.done = ppd->mis.count;
                break;
            case 23:
                if (may_offer(cn, co, ppd)) offer_levels(cn, co, ppd->offered == MISSION_DIG + 1 ? MISSION_DIG : MISSION_DEMONS);
                break;
            case 25:
                if (!may_offer(cn, co, ppd)) break;
                if (ppd->offered) offer_lengths(cn, co, ppd);
                else offer_mission(cn, co, ppd, MISSION_DEMONS);
                break;
            case 24:
                if (!level && type < 0 && !ppd->offered) break; // just a number, he may be talking to somebody else
                if (!may_offer(cn, co, ppd)) break;
                if (type < 0) type = ppd->offered == MISSION_DIG + 1 ? MISSION_DIG : MISSION_DEMONS;
                if (level && !pick_level(cn, co, ppd, type, level)) break;
                if (type + 1 != ppd->offered && !level) count = 0; // he hasn't heard yet what that pays
                if (count && type == MISSION_DIG) ppd->pick_depth = mission_depth_clamp(ppd->pick_depth, ch[co].level); // he may have levelled since
                else if (count) ppd->pick_level = mission_clamp(ppd->pick_level, ch[co].level);
                if (count && !mission_valid_length(count, type == MISSION_DIG ? silver_per(ppd) : 1)) {
                    say(cn, "I don't have a mission for %d %s, %s.", count, type == MISSION_DIG ? "units of silver" : "demons", ch[co].name);
                    count = 0;
                }
                if (!count) offer_mission(cn, co, ppd, type);
                else take_mission(cn, co, ppd, type, count);
                break;
            }
        }

        // got an item?
        if (msg->type == NT_GIVE) {
            // didnt work, let it vanish, then
            destroy_item(ch[cn].citem);
            ch[cn].citem = 0;
            say(cn, "That's junk.");
        }

        standard_message_driver(cn, msg, 1, 1);
        remove_message(cn, msg);
    }

    // ------------------

    if (secure_move_driver(cn, ch[cn].tmpx, ch[cn].tmpy, DX_DOWN, ret, lastact)) return;

    do_idle(cn, TICKS / 2);
}

void immortal_dead(int cn, int co) {
    charlog(cn, "I DIED! IMMORTAL!");
}

int ch_driver(int nr, int cn, int ret, int lastact) {
    switch (nr) {
    case CDR_MILITARY_MASTER:
        military_master_driver(cn, ret, lastact);
        return 1;

    default:
        return 0;
    }
}

int it_driver(int nr, int in, int cn) {
    switch (nr) {
    default:
        return 0;
    }
}

int ch_died_driver(int nr, int cn, int co) {
    switch (nr) {
    case CDR_MILITARY_MASTER:
        immortal_dead(cn, co);
        return 1;

    default:
        return 0;
    }
}

int ch_respawn_driver(int nr, int cn) {
    switch (nr) {
    case CDR_MILITARY_MASTER:
        return 1;

    default:
        return 0;
    }
}
