/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#include <stdlib.h>
#include "server.h"
#include "talk.h"
#include "escape.h"
#include "act.h"
#include "drvlib.h"
#include "log.h"
#include "mem.h"
#include "tool.h"
#include "intent.h"
#include "lordattack.h"

static struct {
    struct lord_mark m; // ticks: when it hits
    int cn, serial;
} *marks;
static int mark_cnt, mark_max;

static int pending(int n) { return ticker < marks[n].m.ticks && ch[marks[n].cn].flags && ch[marks[n].cn].serial == marks[n].serial && !(ch[marks[n].cn].flags & CF_DEAD); }

void escape_marks(int cn, const struct lord_mark *m, int cnt) {
    int n, k;

    for (n = k = 0; n < mark_cnt; n++)
        if (pending(n)) marks[k++] = marks[n];
    mark_cnt = k;
    if (mark_cnt + cnt > mark_max) {
        mark_max = mark_cnt + cnt + 64;
        if (!(marks = xrealloc(marks, mark_max * sizeof(*marks), IM_BASE))) {
            elog("escape_marks: out of memory");
            mark_cnt = mark_max = 0;
            return;
        }
    }
    for (n = 0; n < cnt; n++) {
        if (m[n].kind == INTENT_CALL) continue; // hurts nobody
        marks[mark_cnt].m = m[n];
        marks[mark_cnt].m.ticks += ticker;
        marks[mark_cnt].cn = cn;
        marks[mark_cnt++].serial = ch[cn].serial;
    }
}

int escape_marked(int x, int y) {
    int n;

    for (n = 0; n < mark_cnt; n++)
        if (pending(n) && lord_mark_hits(&marks[n].m, x, y)) return 1;
    return 0;
}

static int off_the_mark(int cn) { // asked only when he can't flee otherwise
    int n;

    if (!(ch[cn].flags & CF_PLAYER)) return 0;
    for (n = 0; n < 4; n++)
        if (ch[cn].enemy[n] && (ch[ch[cn].enemy[n]].flags & CF_PLAYER)) return 0;
    return escape_marked(ch[cn].x, ch[cn].y);
}

static void check_enemies(int cn) {
    int n, co;

    for (n = 0; n < 4; n++) {
        if (!(co = ch[cn].enemy[n])) continue;
        if (co < 1 || co >= MAXCHARS) {
            ch[cn].enemy[n] = 0;
            continue;
        }
        if (!ch[co].flags) {
            ch[cn].enemy[n] = 0;
            continue;
        }
        if (ch[co].action != AC_ATTACK1 && ch[co].action != AC_ATTACK2 && ch[co].action != AC_ATTACK3) {
            ch[cn].enemy[n] = 0;
            continue;
        }
        if (ch[co].act1 != cn) {
            ch[cn].enemy[n] = 0;
            continue;
        }
    }
}

int char_can_flee(int cn) {
    int per = 0, co, ste, m, chance;

    if (!ch[cn].enemy[0] &&
        !ch[cn].enemy[1] &&
        !ch[cn].enemy[2] &&
        !ch[cn].enemy[3]) return 1;

    check_enemies(cn);

    if (!ch[cn].enemy[0] &&
        !ch[cn].enemy[1] &&
        !ch[cn].enemy[2] &&
        !ch[cn].enemy[3]) return 1;

    if (ch[cn].escape_timer >= ticker) return off_the_mark(cn);

    for (m = 0; m < 4; m++)
        if ((co = ch[cn].enemy[m]) != 0) per += ch[co].value[0][V_PERCEPT];

    if (has_spell(cn, IDR_WARCRY) || has_spell(cn, IDR_FREEZE)) ste = (ch[cn].value[0][V_STEALTH]) / 2;
    else ste = ch[cn].value[0][V_STEALTH];
    ;

    chance = per > 0 ? ste * 10 / per : 18;
    if (chance < 0) chance = 0;
    if (chance > 18) chance = 18;

    if (RANDOM(20) <= chance) {
        if (ch[cn].flags & CF_PLAYER) log_char(cn, LOG_SYSTEM, 0, "#01You manage to escape!");
        for (m = 0; m < 4; m++) ch[cn].enemy[m] = 0;
        return 1;
    }

    if (off_the_mark(cn)) return 1;

    ch[cn].escape_timer = ticker + TICKS;
    if (ch[cn].flags & CF_PLAYER) log_char(cn, LOG_SYSTEM, 0, "#02You cannot escape!");

    return 0;
}

void add_enemy(int cn, int cc) {
    check_enemies(cn);

    if (ch[cn].enemy[0] != cc &&
        ch[cn].enemy[1] != cc &&
        ch[cn].enemy[2] != cc &&
        ch[cn].enemy[3] != cc) {
        if (!ch[cn].enemy[0]) ch[cn].enemy[0] = cc;
        else if (!ch[cn].enemy[1]) ch[cn].enemy[1] = cc;
        else if (!ch[cn].enemy[2]) ch[cn].enemy[2] = cc;
        else if (!ch[cn].enemy[3]) ch[cn].enemy[3] = cc;
    }
}
