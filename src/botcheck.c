/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Bot detection for staff review, see botcheck.h.
 */

#include <math.h>
#include <stdlib.h>
#include <zlib.h>

#include "server.h"
#include "log.h"
#include "client.h"
#include "see.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#include "date.h"
#include "telemetry.h"
#include "talk.h"
#include "botcheck.h"

// ----- pure statistics (unit tested) -----

// Mean and spread (standard deviation as permille of the mean) of n gaps.
void botcheck_gap_stats(const unsigned short *gap, int n, int *mean, int *cv_permille) {
    double sum = 0, sq = 0, m, var;
    int i;

    *mean = *cv_permille = 0;
    if (n < 2) return;

    for (i = 0; i < n; i++) {
        sum += gap[i];
        sq += (double)gap[i] * gap[i];
    }
    m = sum / n;
    var = sq / n - m * m;
    if (var < 0) var = 0;

    *mean = (int)(m + 0.5);
    *cv_permille = m > 0 ? (int)(sqrt(var) * 1000 / m + 0.5) : 0;
}

static int cmp_uint(const void *a, const void *b) {
    unsigned int x = *(const unsigned int *)a, y = *(const unsigned int *)b;
    return x < y ? -1 : x > y;
}

// How many of n move targets are different tiles, in permille.
int botcheck_distinct_permille(const unsigned int *target, int n) {
    unsigned int tmp[BC_MOVES];
    int i, distinct = 1;

    if (n < 1) return 1000;
    if (n > BC_MOVES) n = BC_MOVES;

    for (i = 0; i < n; i++) tmp[i] = target[i];
    qsort(tmp, n, sizeof(tmp[0]), cmp_uint);
    for (i = 1; i < n; i++)
        if (tmp[i] != tmp[i - 1]) distinct++;

    return distinct * 1000 / n;
}

// Which signs of a bot the numbers show (BC_ flags).
int botcheck_flags(int mean, int cv_permille, int ngaps, int distinct_permille, int nmoves, int active_secs) {
    int flags = 0;

    if (ngaps >= BC_INTERVALS && mean <= BC_TIMING_MAX_MEAN && cv_permille < BC_TIMING_CV) flags |= BC_TIMING;
    if (nmoves >= BC_MOVES && distinct_permille < BC_PATH_DISTINCT) flags |= BC_PATH;
    if (active_secs >= BC_MARATHON_SECS) flags |= BC_MARATHON;

    return flags;
}

// ----- per player bookkeeping -----

static void evaluate(int nr) {
    struct player *p = player[nr];
    int mean, cv, distinct, ngaps, nmoves, active;

    ngaps = p->bc_ngaps < BC_INTERVALS ? p->bc_ngaps : BC_INTERVALS;
    nmoves = p->bc_nmoves < BC_MOVES ? p->bc_nmoves : BC_MOVES;
    botcheck_gap_stats(p->bc_gap, ngaps, &mean, &cv);
    distinct = botcheck_distinct_permille(p->bc_move, nmoves);
    active = p->bc_active_since ? realtime - p->bc_active_since : 0;

    p->bc_cv = cv;
    p->bc_distinct = distinct;
    p->bc_flags = botcheck_flags(mean, cv, p->bc_ngaps, distinct, p->bc_nmoves, active);

    // log suspects every BC_REPORT_SECS, and at once when a new sign shows up
    if (p->bc_flags && (realtime - p->bc_last_report >= BC_REPORT_SECS || (p->bc_flags & ~p->bc_reported))) {
        p->bc_last_report = realtime;
        p->bc_reported = p->bc_flags;
        tel("bot_suspect", "id=%d timing=%d path=%d marathon=%d gap_mean=%d gap_cv=%d distinct=%d active_min=%d", ch[p->cn].ID, (p->bc_flags & BC_TIMING) != 0, (p->bc_flags & BC_PATH) != 0, (p->bc_flags & BC_MARATHON) != 0, mean, cv, distinct, active / 60);
    }
}

// A command (not a keep-alive) came in from player nr.
void botcheck_input(int nr) {
    struct player *p = player[nr];

    if (!p->bc_last_tick || realtime - p->bc_last_input >= BC_BREAK_SECS) p->bc_active_since = realtime;
    if (p->bc_last_tick) {
        p->bc_gap[p->bc_ngaps % BC_INTERVALS] = (unsigned short)min(ticker - p->bc_last_tick, 65535);
        p->bc_ngaps++;
    }
    p->bc_last_tick = ticker;
    p->bc_last_input = realtime;

    if (p->bc_ngaps && p->bc_ngaps % 32 == 0) evaluate(nr);
}

// Player nr clicked to walk to x,y.
void botcheck_move(int nr, int x, int y) {
    struct player *p = player[nr];

    p->bc_move[p->bc_nmoves % BC_MOVES] = (unsigned int)x | ((unsigned int)y << 16);
    p->bc_nmoves++;
}

// Staff command /suspects: players in this area showing signs of a bot.
void botcheck_list(int cn) {
    int n, cnt = 0;
    struct player *p;

    for (n = 1; n < MAXPLAYER; n++) {
        if (!(p = player[n]) || !p->cn || !p->bc_flags) continue;
        log_char(cn, LOG_SYSTEM, 0, "%s (lvl %d):%s%s%s gap spread %d.%d%%, %d.%d%% new tiles, active %d min", ch[p->cn].name, ch[p->cn].level, (p->bc_flags & BC_TIMING) ? " regular timing," : "", (p->bc_flags & BC_PATH) ? " repeated path," : "", (p->bc_flags & BC_MARATHON) ? " no break," : "", p->bc_cv / 10, p->bc_cv % 10, p->bc_distinct / 10, p->bc_distinct % 10, p->bc_active_since ? (realtime - p->bc_active_since) / 60 : 0);
        cnt++;
    }
    if (!cnt) log_char(cn, LOG_SYSTEM, 0, "No suspects in this area.");
}
