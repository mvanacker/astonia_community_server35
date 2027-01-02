/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Random dungeons: the monsters and the boss, see dungeonlive.h. Their values
 * are in dungeonrule.c. Monsters fight like those of the pentagrams
 * (demonkind.h). The boss strikes, marks the ground like a demon lord
 * (lordattack.h), and calls help, how often and whom is in dun_type[].
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "log.h"
#include "notify.h"
#include "timer.h"
#include "direction.h"
#include "do.h"
#include "act.h"
#include "drdata.h"
#include "see.h"
#include "map.h"
#include "los.h"
#include "create.h"
#include "death.h"
#include "drvlib.h"
#include "effect.h"
#include "talk.h"
#include "tool.h"
#include "skill.h"
#include "libload.h"
#include "intent.h"
#include "intent_hook.h"
#include "lordattack.h"
#include "missionlord.h"
#include "mission.h"
#include "demonkind.h"
#include "lootshare.h"
#include "item_id.h"
#include "sector.h"
#include "dungeonlive.h"

#define BOSS_PAUSE (TICKS * 7) // between two marked attacks
#define BOSS_FIRST (TICKS * 3)
#define BOSS_HEAL (TICKS * 12) // so long without a fight: he is as good as new
#define BOSS_RISE (TICKS * 3 / 2) // from the marks where they will stand until they do
#define MOB_POTION 60 // a group in so many has something on it, as in the pentagrams (special_prob)

int balance_tab(int level); // create.c

static void carry(int cn, int in) {
    int n;

    if (!in) return;
    for (n = 12; n < 30 && ch[cn].item[n]; n++);
    if (n == 30) {
        destroy_item(in);
        return;
    }
    ch[cn].item[n] = in;
    it[in].carried = cn;
}

static int create(const char *template, int kind, int level, int size, int x, int y) {
    static char *balance[] = {"base_balance", "warrior_balance", "mage_balance", "misc_balance"};
    const struct dun_kind *k = dun_kind + kind;
    struct dungeon_mob_data *dat;
    int cn, in, n, m;

    if (!(cn = create_char((char *)template, 0))) return 0;
    if (!(dat = set_data(cn, DRD_DUNGEONMOB, sizeof(struct dungeon_mob_data)))) {
        destroy_char(cn);
        return 0;
    }
    dat->kind = kind;

    dun_monster_values(kind, level, size, ch[cn].value[1]);
    ch[cn].value[1][V_ARMOR] += k->armor;
    ch[cn].value[1][V_WEAPON] += k->weapon;
    ch[cn].value[1][V_SPEED] += k->speed;
    for (n = 0; n < ARRAYSIZE(balance); n++) { // what "balanced" gives monsters of the zone files
        if (!(in = create_item(balance[n]))) continue;
        for (m = 0; m < MAXMOD; m++)
            if (it[in].mod_index[m] > 0) it[in].mod_value[m] = balance_tab(level);
        carry(cn, in);
    }
    ch[cn].level = level;
    ch[cn].exp = ch[cn].exp_used = (unsigned int)(level * level) * (level * level);
    ch[cn].class = kind == DUNK_BOSS ? 0 : dun_class(level); // the first of each level, like 3.5's (death.c)
    ch[cn].flags &= ~CF_RESPAWN;
    ch[cn].flags |= CF_NONOTIFY;

    if (!drop_char(cn, x, y, 0)) {
        destroy_char(cn);
        return 0;
    }
    ch[cn].tmpx = ch[cn].x;
    ch[cn].tmpy = ch[cn].y;
    ch[cn].dir = DX_RIGHTDOWN;
    update_char(cn);
    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
    ch[cn].endurance = ch[cn].value[0][V_ENDURANCE] * POWERSCALE;
    ch[cn].mana = ch[cn].value[0][V_MANA] * POWERSCALE;
    fight_driver_set_dist(cn, 0, 0, kind == DUNK_BOSS ? 30 : 60); // he follows through half the dungeon
    fight_driver_set_home(cn, ch[cn].x, ch[cn].y);

    return cn;
}

int dungeon_mob_create(int type, int kind, int level, int size, int x, int y) { return create(dun_type[type].monster[kind], kind, level, size, x, y); }

// The first of a group has now and then a potion, or a ring and the like.
static void luck(int cn) {
    int in, n;

    if (RANDOM(MOB_POTION) || !(in = create_special_item(max(1, ch[cn].level / 4), LOOT_GEAR, 10000))) return;
    for (n = 30; n < INVENTORYSIZE && ch[cn].item[n]; n++);
    if (n == INVENTORYSIZE) {
        destroy_item(in);
        return;
    }
    ch[cn].item[n] = in;
    it[in].carried = cn;
    loot_mark(in, cn, it[in].ID == IID_GENERIC_SPECIAL ? LOOT_NONE : LOOT_SPECIAL, 0);
}

static void messages(int cn) {
    struct msg *msg, *next;

    for (msg = ch[cn].msg; msg; msg = next) {
        next = msg->next;
        standard_message_driver(cn, msg, 1, 1); // strikes whom he sees, and helps his friends
        remove_message(cn, msg);
    }
}

void dungeon_mob(int cn, int ret, int lastact) {
    struct dungeon_mob_data *dat = get_data(cn, DRD_DUNGEONMOB, sizeof(struct dungeon_mob_data));

    if (!dat) {
        remove_destroy_char(cn);
        return;
    }
    messages(cn);

    if ((dat->kind == DUNK_BRUTE || dat->kind == DUNK_CASTER || dat->kind == DUNK_FIRE) && demonkind_fight(cn, dat->kind == DUNK_BRUTE, &dat->smashed, &dat->backoff)) return;
    fight_driver_update(cn);
    if (fight_driver_attack_visible(cn, 0)) return;
    if (fight_driver_follow_invisible(cn)) return;
    if (regenerate_driver(cn)) return;
    if (secure_move_driver(cn, ch[cn].tmpx, ch[cn].tmpy, DX_RIGHTDOWN, ret, lastact)) return;
    do_idle(cn, TICKS);
}

// ---- the boss's marked attacks, as in missionlord.c, but for everybody in his room ----

static int wall(int x, int y) {
    int m = x + y * MAXMAP;

    if (x < 1 || x > MAXMAP - 2 || y < 1 || y > MAXMAP - 2) return 1;
    return (map[m].flags & MF_MOVEBLOCK) || ((map[m].flags & MF_TMOVEBLOCK) && !map[m].ch);
}

static int coords(int x1, int y1, int x2, int y2) { return (int)((unsigned int)x1 | (unsigned int)y1 << 8 | (unsigned int)x2 << 16 | (unsigned int)y2 << 24); }

static struct dungeon_mob_data *alive(int cn, int serial) {
    if (!ch[cn].flags || ch[cn].serial != serial || (ch[cn].flags & CF_DEAD)) return NULL;
    return get_data(cn, DRD_DUNGEONMOB, sizeof(struct dungeon_mob_data));
}

static void strike(int cn, int serial, int where, int how, int marked) {
    static struct lord_once once; // whom the wave of this tick has hit, of any boss: they are never near each other
    struct lord_mark m = {.x1 = where & 255, .y1 = where >> 8 & 255, .x2 = where >> 16 & 255, .y2 = where >> 24 & 255, .radius = how & 15, .kind = how >> 4 & 15};
    struct dungeon_mob_data *dat;
    int n, len = lord_line_length(&m), x, y, tx, ty, str, co;

    if (!(dat = alive(cn, serial))) return;
    if (m.kind == INTENT_EARTHRAIN || m.kind == INTENT_EARTHMUD) {
        str = mission_lord_rain(ch[cn].level);
        if (m.kind == INTENT_EARTHRAIN) create_earthrain_for(cn, m.x1, m.y1, str, LORD_RAIN);
        else create_earthmud_for(cn, m.x1, m.y1, str, LORD_RAIN);
        return;
    }
    if (m.kind == INTENT_FIREBALL) {
        str = ch[cn].value[0][V_FIRE] * LORD_POWER / 100;
        create_show_missile(EF_FIREBALL, cn, m.x1, m.y1, m.x2, m.y2, len);
        sound_area(m.x1, m.y1, 5);
    } else if (m.kind == INTENT_STRIKE) { // the ground bursts
        str = ch[cn].value[0][V_FLASH] * LORD_POWER / 100;
        for (n = 0; n < 9; n++)
            if (!(n & 1) && !wall(m.x1 + n % 3 - 1, m.y1 + n / 3 - 1)) create_mist(m.x1 + n % 3 - 1, m.y1 + n / 3 - 1);
        sound_area(m.x1, m.y1, 5);
    } else {
        str = ch[cn].value[0][V_FLASH] * LORD_POWER / 100;
        for (n = 0; n < len; n += 3) {
            lord_line_tile(&m, n, &x, &y);
            create_show_missile(EF_BALL, cn, x, y, m.x2, m.y2, min(TICKS / 2, (len - n) * 8));
        }
        sound_area((m.x1 + m.x2) / 2, (m.y1 + m.y2) / 2, 30);
    }

    for (n = 0; n <= len; n++) {
        lord_line_tile(&m, n, &x, &y);
        for (ty = y - m.radius; ty <= y + m.radius; ty++) {
            for (tx = x - m.radius; tx <= x + m.radius; tx++) {
                if (wall(tx, ty) || !(co = map[tx + ty * MAXMAP].ch) || co == cn) continue;
                if (!(ch[co].flags & (CF_PLAYER | CF_PLAYERLIKE)) || !can_attack(cn, co)) continue;
                if ((tx != x || ty != y) && !los_can_see(0, x, y, tx, ty, 5)) continue; // round a corner
                if (!lord_first_hit(&once, ticker, co)) continue;
                dat->hit = marked;
                create_show_effect(EF_BURN, co, ticker, ticker + 8, 20, 0);
                hurt(co, fireball_damage(cn, co, str), cn, 10, 60, 85);
                if (!(dat = alive(cn, serial))) return;
            }
        }
    }
}

// All marks of an attack are over and hit nobody: whoever fights him gets his breath back.
static void breath(int cn, int serial, int marked, int unused1, int unused2) {
    struct dungeon_mob_data *dat;
    int co;

    if (!(dat = alive(cn, serial)) || dat->hit == marked) return;
    for (co = getfirst_char(); co; co = getnext_char(co)) {
        if (!(ch[co].flags & CF_PLAYER) || (ch[co].flags & CF_DEAD) || abs(ch[co].x - ch[cn].x) > LORD_REACH || abs(ch[co].y - ch[cn].y) > LORD_REACH || !char_see_char(cn, co)) continue;
        ch[co].hp = max(ch[co].hp, min(ch[co].value[0][V_HP] * POWERSCALE, ch[co].hp + ch[co].value[0][V_HP] * (POWERSCALE / 100) * LORD_BREATH_HP));
        ch[co].mana = max(ch[co].mana, min(ch[co].value[0][V_MANA] * POWERSCALE, ch[co].mana + ch[co].value[0][V_MANA] * (POWERSCALE / 100) * LORD_BREATH_MANA));
        set_sector(ch[co].x, ch[co].y);
    }
}

static int mark_ground(int cn, int co, struct dungeon_mob_data *dat) {
    struct lord_mark m[LORD_MARKS];
    int cnt, n, last = 0, known = ch[cn].level < 30 ? 2 : ch[cn].level < 60 ? 3
                                                                            : LORD_PATTERNS;

    cnt = lord_pattern(dun_type[dungeon_type(dat)].boss_element, RANDOM(known), ch[cn].x, ch[cn].y, ch[co].x, ch[co].y, wall, m);
    if (!cnt) return 0;

    dat->marked = ticker;
    for (n = 0; n < cnt; n++) {
        set_timer(ticker + m[n].ticks, strike, cn, ch[cn].serial, coords(m[n].x1, m[n].y1, m[n].x2, m[n].y2), m[n].radius | m[n].kind << 4, dat->marked);
        last = max(last, m[n].ticks);
    }
    set_timer(ticker + last + 2, breath, cn, ch[cn].serial, dat->marked, 0, 0);
    intent_send_marks(cn, co, ch[co].x, ch[co].y, m, cnt);

    dat->over = ticker + last;
    dat->next = dat->over + BOSS_PAUSE;
    turn(cn, offset2dx(ch[cn].x, ch[cn].y, ch[co].x, ch[co].y));
    do_idle(cn, last);
    return 1;
}

static void rise(int cn, int serial, int where, int co, int coserial) { // one servant, where the mark was or beside it
    struct dungeon_mob_data *dat, *new;
    int in, x = where & 255, y = where >> 8 & 255, n;

    if (!(dat = alive(cn, serial))) return;
    for (n = in = 0; n < 9 && !in; n++) { // the first of these is the tile itself
        int tx = x + (n + 4) % 9 % 3 - 1, ty = y + (n + 4) % 9 / 3 - 1;

        if (wall(tx, ty) || map[tx + ty * MAXMAP].ch) continue;
        if ((in = create(dun_type[dungeon_type(dat)].helper, DUNK_SWARM, ch[cn].level, 1, tx, ty))) create_mist(tx, ty);
    }
    if (!in) return;
    new = get_data(in, DRD_DUNGEONMOB, sizeof(struct dungeon_mob_data));
    new->number = dat->number;
    new->slot = dat->slot;
    new->pack = DUNGEON_NOT_COUNTED;
    ch[in].class = 0;
    if (ch[co].flags && ch[co].serial == coserial && !(ch[co].flags & CF_DEAD)) fight_driver_add_enemy(in, co, 1, 1);
}

// He stands still and shows where his servants will rise: time to step out of their middle.
static void call_help(int cn, int co, struct dungeon_mob_data *dat) {
    struct lord_mark m[LORD_MARKS];
    const struct dun_type *t = dun_type + dungeon_type(dat);
    int want = t->helpers * dun_size_count[dungeon_players(dat)] / 100, tries, x, y, n, cnt = 0;

    for (tries = 0; cnt < want && cnt < LORD_MARKS && tries < 60; tries++) {
        x = ch[cn].x + RANDOM(7) - 3;
        y = ch[cn].y + RANDOM(7) - 3;
        if (wall(x, y) || map[x + y * MAXMAP].ch || !los_can_see(cn, ch[cn].x, ch[cn].y, x, y, 6)) continue;
        for (n = 0; n < cnt && (m[n].x1 != x || m[n].y1 != y); n++);
        if (n < cnt) continue;
        m[cnt++] = (struct lord_mark){.x1 = x, .y1 = y, .x2 = x, .y2 = y, .ticks = BOSS_RISE, .kind = INTENT_CALL};
        set_timer(ticker + BOSS_RISE, rise, cn, ch[cn].serial, coords(x, y, x, y), co, ch[co].serial);
    }
    say(cn, "%s", t->call);
    intent_send_marks(cn, co, ch[co].x, ch[co].y, m, cnt);
    dat->over = ticker + BOSS_RISE;
    dat->next = max(dat->next, dat->over + BOSS_FIRST); // not both at once
    do_idle(cn, BOSS_RISE);
}

// Nobody has fought him for BOSS_HEAL: as good as new, and he calls help again. His life alone says nothing, it may have grown back by itself.
static void as_new(int cn, struct dungeon_mob_data *dat) {
    if (ticker - dat->fought <= BOSS_HEAL) return;
    dat->called = 0;
    if (ch[cn].hp >= ch[cn].value[0][V_HP] * POWERSCALE) return;
    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
    set_sector(ch[cn].x, ch[cn].y);
}

void dungeon_boss(int cn, int ret, int lastact) {
    struct dungeon_mob_data *dat = get_data(cn, DRD_DUNGEONMOB, sizeof(struct dungeon_mob_data));
    const struct dun_type *t;
    int co, dist;

    if (!dat) {
        remove_destroy_char(cn);
        return;
    }
    t = dun_type + dungeon_type(dat);
    messages(cn);
    ch[cn].mana = ch[cn].endurance = 0; // he casts only what he marks

    if (ticker < dat->over) {
        do_idle(cn, dat->over - ticker);
        return;
    }
    fight_driver_update(cn);
    if ((co = fight_driver_nearest(cn))) {
        if (ticker - dat->fought > BOSS_HEAL) {
            dat->next = ticker + BOSS_FIRST;
            if (dat->fought) as_new(cn, dat);
        }
        dat->fought = ticker;
        if (dat->called < t->calls && ch[cn].hp < ch[cn].value[0][V_HP] * POWERSCALE / (t->calls + 1) * (t->calls - dat->called)) {
            dat->called++;
            call_help(cn, co, dat);
            return;
        }
        dist = max(abs(ch[cn].x - ch[co].x), abs(ch[cn].y - ch[co].y));
        if (lord_attacks && dist <= LORD_REACH && ticker >= dat->next && can_attack(cn, co) && mark_ground(cn, co, dat)) return;
    }
    if (fight_driver_attack_visible(cn, 0)) return;
    if (fight_driver_follow_invisible(cn)) return;
    if (secure_move_driver(cn, ch[cn].tmpx, ch[cn].tmpy, DX_RIGHTDOWN, ret, lastact)) return;
    as_new(cn, dat); // they ran or died
    do_idle(cn, TICKS / 2);
}

void dungeon_died(int cn, int co) {
    struct dungeon_mob_data *dat = get_data(cn, DRD_DUNGEONMOB, sizeof(struct dungeon_mob_data));

    if (!dat || dat->pack == DUNGEON_NOT_COUNTED) return;
    if (dat->kind != DUNK_BOSS && !dat->nr && co && (ch[co].flags & CF_PLAYER)) luck(cn);
    dungeon_slain(cn, co, dat);
}
