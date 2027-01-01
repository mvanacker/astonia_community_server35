/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Telemetry events, see telemetry.h.
 */

#include <stdarg.h>
#include <stdio.h>
#include <math.h>
#include <time.h>

#include <zlib.h>

#include "server.h"
#include "log.h"
#include "client.h"
#include "see.h"
#include "hardcore.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#include "date.h"
#include "create.h"
#include "telemetry.h"
#include "combat.h"
#include "econ.h"

void tel(const char *event, const char *format, ...) {
    va_list args;
    char buf[512];

    va_start(args, format);
    vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);

    xlog("TEL t=%d a=%d m=%d ev=%s %s", time_now, areaID, areaM, event, buf);
}

static unsigned long long now_us(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000000ull + ts.tv_nsec / 1000;
}

void tel_login(int cn) {
    int nr = ch[cn].player;

    if (nr && player[nr]) {
        player[nr]->tel_login_gold = ch[cn].gold;
        player[nr]->tel_login_exp = ch[cn].exp;
    }
    tel("login", "id=%d lvl=%d exp=%u gold=%u x=%d y=%d", ch[cn].ID, ch[cn].level, ch[cn].exp, ch[cn].gold, ch[cn].x, ch[cn].y);
}

// The character leaves this area server: logout, area change or lag-out.
// Includes how the player's commands were spaced, for bot detection:
// regular, machine-like timing shows up as a very small spread.
void tel_leave(int cn) {
    int nr = ch[cn].player;
    double mean = 0, sd = 0;
    unsigned int cmds = 0;
    long long dgold = 0, dexp = 0;

    if (nr && player[nr]) {
        struct player *p = player[nr];

        cmds = p->tel_cmds;
        if (cmds > 1) {
            mean = p->tel_isum / (cmds - 1);
            sd = sqrt(max(0.0, p->tel_isq / (cmds - 1) - mean * mean));
        }
        dgold = (long long)ch[cn].gold - p->tel_login_gold;
        dexp = (long long)ch[cn].exp - p->tel_login_exp;
    }

    tel("leave", "id=%d lvl=%d secs=%d dexp=%lld dgold=%lld cmds=%u imean_ms=%.1f isd_ms=%.1f",
        ch[cn].ID, ch[cn].level, realtime - ch[cn].login_time, dexp, dgold, cmds, mean / 1000.0, sd / 1000.0);
}

void tel_levelup(int cn) {
    tel("levelup", "id=%d lvl=%d exp=%u hardcore=%d", ch[cn].ID, ch[cn].level, ch[cn].exp, is_hardcore(cn));
}

// kind: "death" (no save left), "saved" (a save was used) or "arena"
void tel_death(int cn, int co, const char *kind) {
    const char *killer = "-";
    int klvl = 0, kplayer = 0;

    if (co > 0 && co < MAXCHARS && ch[co].flags) {
        killer = ch[co].name;
        klvl = ch[co].level;
        kplayer = (ch[co].flags & CF_PLAYER) ? 1 : 0;
    }
    tel(kind, "id=%d lvl=%d x=%d y=%d saves=%d killer=\"%s\" klvl=%d kplayer=%d",
        ch[cn].ID, ch[cn].level, ch[cn].x, ch[cn].y, ch[cn].saves, killer, klvl, kplayer);
}

// What a death cost, before it is taken. debt: how far he was behind already
void tel_death_loss(int cn, int loss) {
    tel("deathloss", "id=%d lvl=%d loss=%d mins=%.1f debt=%d hardcore=%d", ch[cn].ID, ch[cn].level, loss, death_minutes(ch[cn].level, loss), max(0, (int)(ch[cn].exp_used - ch[cn].exp)), is_hardcore(cn));
}

// One command received from a player's client (not the keep-alive ticker).
void tel_input(int nr) {
    struct player *p = player[nr];
    unsigned long long t = now_us();

    if (p->tel_cmds) {
        double d = (double)(t - p->tel_last_us);
        p->tel_isum += d;
        p->tel_isq += d * d;
    }
    p->tel_last_us = t;
    p->tel_cmds++;
}

// How long the ticks of this area server took since the last "online" line.
static long long work_sum;
static int work_cnt, work_max, work_slow;

void tel_work(int usec) {
    work_sum += usec;
    work_cnt++;
    work_max = max(work_max, usec);
    if (usec > 1000000 / TICKS) work_slow++;
}

// Called once per tick: players, characters and tick times once a minute.
void tel_tick(void) {
    if (ticker % ECON_FLUSH == 0) econ_flush();
    if (ticker % (TICKS * 60)) return;
    tel("online", "players=%d chars=%d tick_us=%d tick_max_us=%d slow=%d", online, used_chars, work_cnt ? (int)(work_sum / work_cnt) : 0, work_max, work_slow);
    work_sum = work_cnt = work_max = work_slow = 0;
}
