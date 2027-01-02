/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * A quiet place for tests, see quiet.h.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "log.h"
#include "talk.h"
#include "tool.h"
#include "create.h"
#include "map.h"
#include "drvlib.h"
#include "death.h"
#include "direction.h"
#include "missionlord.h"
#include "quiet.h"

extern int dlight_override; // command.c: 0 goes by the clock

int quiet_allowed = 0;
int quiet_on = 0;
int quiet_hits = 0;
static int quiet_hold = 0;

// Somebody players fight, no shopkeeper and nobody with a quest.
static int is_monster(int cn) {
    return ch[cn].flags && !(ch[cn].flags & (CF_PLAYER | CF_PLAYERLIKE | CF_IMMORTAL | CF_NOATTACK | CF_DEAD)) && ch[cn].x;
}

int quiet_holds(int cn) {
    return quiet_hold && is_monster(cn);
}

// All monsters leave, but for those in the square around a spot (dist -1: nobody is spared). Returns how many.
static int empty_area(int x, int y, int dist) {
    int cn, next, cnt = 0;

    for (cn = getfirst_char(); cn; cn = next) {
        next = getnext_char(cn);
        if (!is_monster(cn)) continue;
        if (abs(ch[cn].x - x) <= dist && abs(ch[cn].y - y) <= dist) continue;
        if (ch[cn].flags & CF_RESPAWN) respawn_later(cn, TICKS);
        remove_destroy_char(cn);
        cnt++;
    }
    return cnt;
}

static void empty_backpack(int cn) {
    int n, in, cnt = 0;

    for (n = 30; n < INVENTORYSIZE; n++) {
        if (!(in = ch[cn].item[n])) continue;
        remove_item_char(in);
        destroy_item(in);
        cnt++;
    }
    if ((in = ch[cn].citem)) {
        remove_item_char(in);
        destroy_item(in);
        cnt++;
    }
    ch[cn].flags |= CF_ITEMS;
    log_char(cn, LOG_SYSTEM, 0, "Quiet: your backpack is empty, %d things are gone.", cnt);
}

static void call_monster(int cn, char *name, int x, int y) {
    int co;

    if (!lookup_char(name) || !(co = create_char(name, 0))) {
        log_char(cn, LOG_SYSTEM, 0, "Quiet: there is no \"%s\" in this area.", name);
        return;
    }
    ch[co].flags &= ~CF_RESPAWN;
    if (x < 1 || x > MAXMAP - 2 || y < 1 || y > MAXMAP - 2 || !set_char(co, x, y, 1)) {
        destroy_char(co);
        log_char(cn, LOG_SYSTEM, 0, "Quiet: no room at %d %d.", x, y);
        return;
    }
    ch[co].tmpx = x;
    ch[co].tmpy = y;
    ch[co].dir = DX_RIGHTDOWN;
    update_char(co);
    ch[co].hp = ch[co].value[0][V_HP] * POWERSCALE;
    ch[co].endurance = ch[co].value[0][V_ENDURANCE] * POWERSCALE;
    ch[co].mana = ch[co].value[0][V_MANA] * POWERSCALE;
    log_char(cn, LOG_SYSTEM, 0, "Quiet: %s has come, number %d, at %d %d.", ch[co].name, co, x, y);
}

// He stands there from now on, with nothing begun.
static void put(int cn, int co, int x, int y) {
    int oldx, oldy;

    if (co < 1 || co >= MAXCHARS || !ch[co].flags || (ch[co].flags & CF_PLAYER) || x < 1 || x > MAXMAP - 2 || y < 1 || y > MAXMAP - 2) {
        log_char(cn, LOG_SYSTEM, 0, "Quiet: there is no %d, or no tile %d %d.", co, x, y);
        return;
    }
    oldx = ch[co].x;
    oldy = ch[co].y;
    remove_char(co);
    ch[co].action = ch[co].step = ch[co].duration = 0;
    if (!set_char(co, x, y, 1)) {
        drop_char(co, oldx, oldy, 1);
        log_char(cn, LOG_SYSTEM, 0, "Quiet: no room at %d %d.", x, y);
        return;
    }
    log_char(cn, LOG_SYSTEM, 0, "Quiet: number %d stands at %d %d.", co, x, y);
}

int quiet_command(int cn, const char *ptr) {
    char word[16] = "", name[40] = "";
    int a = 0, b = 0, c = -1;

    if (!quiet_allowed || !(ch[cn].flags & CF_GOD)) return 0;

    sscanf(ptr, " %15s", word);
    while (isspace(*ptr)) ptr++;
    ptr += strlen(word);

    if (!strcasecmp(word, "on")) {
        sscanf(ptr, "%d %d %d", &a, &b, &c);
        quiet_on = 1;
        dlight_override = 255; // at night nobody sees far
        a = empty_area(a, b, c);
        log_char(cn, LOG_SYSTEM, 0, "Quiet: on in area %d, %d monsters have left.", areaID, a);
    } else if (!strcasecmp(word, "off")) {
        quiet_on = quiet_hold = quiet_hits = dlight_override = 0;
        log_char(cn, LOG_SYSTEM, 0, "Quiet: off in area %d, the monsters come back.", areaID);
    } else if (!strcasecmp(word, "hold") || !strcasecmp(word, "go")) {
        quiet_hold = !strcasecmp(word, "hold");
        log_char(cn, LOG_SYSTEM, 0, "Quiet: monsters here %s.", quiet_hold ? "stand still" : "do as they like");
    } else if (!strcasecmp(word, "hits") || !strcasecmp(word, "dice")) {
        quiet_hits = !strcasecmp(word, "hits");
        log_char(cn, LOG_SYSTEM, 0, "Quiet: blows of players here %s.", quiet_hits ? "always hit" : "hit by the dice");
    } else if (!strcasecmp(word, "call") && sscanf(ptr, " %39s %d %d", name, &a, &b) == 3) {
        call_monster(cn, name, a, b);
    } else if (!strcasecmp(word, "put") && sscanf(ptr, "%d %d %d", &a, &b, &c) == 3) {
        put(cn, a, b, c);
    } else if (!strcasecmp(word, "empty")) {
        empty_backpack(cn);
    } else {
        log_char(cn, LOG_SYSTEM, 0, "Quiet: on [x y distance], off, hold, go, hits, dice, call <template> <x> <y>, put <number> <x> <y>, empty.");
    }
    return 1;
}
