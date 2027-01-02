/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Random dungeons: the monsters and the boss, see dungeonlive.h. Their values
 * are in dungeonrule.c. Monsters fight like those of the pentagrams
 * (demonkind.h). The boss strikes, marks the ground like a demon lord
 * (lordattack.h), and calls help, how often and whom is in dun_type[]. The
 * robber chief has two guards, throws sand and runs.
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
#include "regen.h"
#include "dungeonlive.h"

#define BOSS_PAUSE (TICKS * 7) // between two marked attacks
#define BOSS_FIRST (TICKS * 3)
#define BOSS_HEAL (TICKS * 12) // so long without a fight: he is as good as new
#define BOSS_RISE (TICKS * 3 / 2) // from the marks where they will stand until they do
#define ARCHER_PAUSE (TICKS * 5) // between two bolts
#define ARCHER_POWER 50 // percent of what a mark of the boss does
#define ARCHER_NEAR 3 // steps, closer than this he backs off
#define ARCHER_FAR 7
#define SAND_RADIUS 2 // around the chief
#define SAND_SLOW 80 // taken off the Speed of who stands in it, freeze does up to some 200
#define SAND_TIME (TICKS * 3)
#define RUN_TIME (TICKS * 4) // he gives up running after so long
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

    if (RANDOM(MOB_POTION) || !(in = create_special_item(max(1, ch[cn].level / 4), LOOT_GEAR, 10000, ch[cn].level))) return;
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

static int shield(int cn, struct dungeon_mob_data *dat);
static int archer(int cn, struct dungeon_mob_data *dat);

void dungeon_mob(int cn, int ret, int lastact) {
    struct dungeon_mob_data *dat = get_data(cn, DRD_DUNGEONMOB, sizeof(struct dungeon_mob_data));

    if (!dat) {
        remove_destroy_char(cn);
        return;
    }
    messages(cn);

    if (dat->kind == DUNK_SHIELD && shield(cn, dat)) return;
    if (dat->kind == DUNK_ARCHER && archer(cn, dat)) return;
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
    } else if (m.kind == INTENT_MISSILE) { // the client draws it, older ones only the mark
        str = ch[cn].value[0][V_FLASH] * LORD_POWER / 100;
        if (dat->kind == DUNK_ARCHER) str = str * ARCHER_POWER / 100;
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
                if (m.kind != INTENT_MISSILE) create_show_effect(EF_BURN, co, ticker, ticker + 8, 20, 0);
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

// Can he leave his tile? With a wall or somebody on each of his four sides he can't (do_walk(), a diagonal step needs
// both sides free), and no mark could be avoided. Demon lords in the pentagrams don't ask (missionlord.c).
static int can_leave(int co) {
    static const int side[4] = {1, -1, MAXMAP, -MAXMAP};
    int n, m = ch[co].x + ch[co].y * MAXMAP;

    for (n = 0; n < 4; n++)
        if (!(map[m + side[n]].flags & (MF_MOVEBLOCK | MF_TMOVEBLOCK))) return 1;
    return 0;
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

// Somebody of the boss's own, on this tile or beside it. Without pays not even exp: nobody calls him again and again to slay him. 0: no room
static int servant(int cn, const struct dungeon_mob_data *dat, const char *template, int kind, int size, int pays, int x, int y) {
    struct dungeon_mob_data *new;
    int in, n;

    if (used_chars > maxchars - CHARS_LEFT) return 0;

    for (n = in = 0; n < 9 && !in; n++) { // the first of these is the tile itself
        int tx = x + (n + 4) % 9 % 3 - 1, ty = y + (n + 4) % 9 / 3 - 1;

        if (wall(tx, ty) || map[tx + ty * MAXMAP].ch) continue;
        in = create(template, kind, ch[cn].level, size, tx, ty);
    }
    if (!in) return 0;
    new = get_data(in, DRD_DUNGEONMOB, sizeof(struct dungeon_mob_data));
    new->number = dat->number;
    new->slot = dat->slot;
    new->pack = DUNGEON_NOT_COUNTED;
    new->lord = cn;
    new->lord_serial = ch[cn].serial;
    ch[in].class = 0;
    if (!pays) ch[in].flags |= CF_NOEXP;
    return in;
}

static void rise(int cn, int serial, int where, int co, int coserial) { // where the mark was, bit 16: he pays
    struct dungeon_mob_data *dat;
    int in;

    if (!(dat = alive(cn, serial)) || !(in = servant(cn, dat, dun_type[dungeon_type(dat)].helper, DUNK_SWARM, 1, where >> 16 & 1, where & 255, where >> 8 & 255))) return;
    create_mist(ch[in].x, ch[in].y);
    if (ch[co].flags && ch[co].serial == coserial && !(ch[co].flags & CF_DEAD)) fight_driver_add_enemy(in, co, 1, 1);
}

// He stands still and shows where his servants will rise: time to step out of their middle.
static void call_help(int cn, int co, struct dungeon_mob_data *dat) {
    struct lord_mark m[LORD_MARKS];
    const struct dun_type *t = dun_type + dungeon_type(dat);
    int want = t->helpers * dun_size_count[dungeon_players(dat)] / 100, tries, x, y, n, cnt = 0, pays = dat->called > dat->paid;

    for (tries = 0; cnt < want && cnt < LORD_MARKS && tries < 60; tries++) {
        x = ch[cn].x + RANDOM(7) - 3;
        y = ch[cn].y + RANDOM(7) - 3;
        if (wall(x, y) || map[x + y * MAXMAP].ch || !los_can_see(cn, ch[cn].x, ch[cn].y, x, y, 6)) continue;
        for (n = 0; n < cnt && (m[n].x1 != x || m[n].y1 != y); n++);
        if (n < cnt) continue;
        m[cnt++] = (struct lord_mark){.x1 = x, .y1 = y, .x2 = x, .y2 = y, .ticks = BOSS_RISE, .kind = INTENT_CALL};
        set_timer(ticker + BOSS_RISE, rise, cn, ch[cn].serial, coords(x, y, pays, 0), co, ch[co].serial);
    }
    dat->paid = max(dat->paid, dat->called);
    say(cn, "%s", t->call);
    intent_send_marks(cn, co, ch[co].x, ch[co].y, m, cnt);
    dat->over = ticker + BOSS_RISE;
    dat->next = max(dat->next, dat->over + BOSS_FIRST); // not both at once
    do_idle(cn, BOSS_RISE);
}

// ---- the robber chief's guards, his sand and his run ----

static int guard_lives(const struct dungeon_mob_data *dat, int n) { return dat->guard[n] && ch[dat->guard[n]].flags && ch[dat->guard[n]].serial == dat->guard_serial[n] && !(ch[dat->guard[n]].flags & CF_DEAD); }

static void call_guards(int cn, struct dungeon_mob_data *dat) { // those who are missing
    const struct dun_type *t = dun_type + dungeon_type(dat);
    int n, in;

    for (n = 0; n < 2; n++) {
        if (!t->guard[n] || guard_lives(dat, n)) continue;
        if (!(in = servant(cn, dat, t->guard[n], n ? DUNK_ARCHER : DUNK_SHIELD, dungeon_players(dat), !dat->guard[n], ch[cn].x + (n ? -2 : 2), ch[cn].y))) continue;
        dat->guard[n] = in;
        dat->guard_serial[n] = ch[in].serial;
    }
}

static int sign(int n) { return (n > 0) - (n < 0); }

// He stands between his chief and whoever comes for him.
static int shield(int cn, struct dungeon_mob_data *dat) {
    int co, x, y, lord = dat->lord;

    if (!fight_driver_nearest(cn)) return 0;
    fight_driver_update(cn);
    if (!(co = fight_driver_nearest(cn)) || !alive(lord, dat->lord_serial) || tile_char_dist(cn, co) < 2) return 0;
    x = ch[lord].x + sign(ch[co].x - ch[lord].x);
    y = ch[lord].y + sign(ch[co].y - ch[lord].y);
    if (ch[cn].x == x && ch[cn].y == y) return do_idle(cn, TICKS / 4);
    if (wall(x, y) || map[x + y * MAXMAP].ch) return 0; // he is there already: strike him
    return move_driver(cn, x, y, 0);
}

// He keeps away and shows where his bolt will fly. In a corner he can be caught.
static int archer(int cn, struct dungeon_mob_data *dat) {
    struct lord_mark m;
    int co, dist;

    if (ticker < dat->over) return do_idle(cn, dat->over - ticker);
    if (!fight_driver_nearest(cn)) return 0;
    fight_driver_update(cn);
    if (!(co = fight_driver_nearest(cn))) return 0;
    dist = max(abs(ch[cn].x - ch[co].x), abs(ch[cn].y - ch[co].y));
    if (lord_attacks && ticker >= dat->next && dist <= LORD_REACH && can_attack(cn, co) && char_see_char(cn, co) && can_leave(co) && lord_shot(ch[cn].x, ch[cn].y, ch[co].x, ch[co].y, wall, &m) && lord_mark_hits(&m, ch[co].x, ch[co].y)) {
        dat->marked = ticker;
        dat->over = ticker + m.ticks;
        dat->next = dat->over + ARCHER_PAUSE;
        set_timer(dat->over, strike, cn, ch[cn].serial, coords(m.x1, m.y1, m.x2, m.y2), m.radius | m.kind << 4, dat->marked);
        intent_send_marks(cn, co, ch[co].x, ch[co].y, &m, 1);
        turn(cn, offset2dx(ch[cn].x, ch[cn].y, ch[co].x, ch[co].y));
        return do_idle(cn, m.ticks);
    }
    if (dist <= ARCHER_NEAR && demonkind_may_backoff(&dat->backoff, ticker) && demonkind_step_away(cn, co)) return 1;
    if (dist < 2) return 0;
    if (ticker >= dat->next && distance_driver(cn, co, 2)) return 1; // a crate or a wall between them: he comes round it
    if (dist > ARCHER_FAR || !char_see_char(cn, co)) return distance_driver(cn, co, ARCHER_FAR);
    return do_idle(cn, TICKS / 4);
}

static void in_the_eyes(int cn, int co) {
    int in, slot;

    regen_fight(cn, co);
    if (!(slot = add_same_spell(co, IDR_FREEZE))) return;
    if ((in = ch[co].item[slot]) && *(int *)(it[in].drdata) >= ticker + SAND_TIME) return; // frozen for longer already
    if (!in && !(in = create_item("freeze_spell"))) return;
    it[in].mod_value[0] = min(it[in].mod_value[0], -SAND_SLOW);
    it[in].driver = IDR_FREEZE;
    *(int *)(it[in].drdata) = ticker + SAND_TIME;
    *(int *)(it[in].drdata + 4) = ticker;
    it[in].carried = co;
    ch[co].item[slot] = in;
    create_spell_timer(co, in, slot);
    update_char(co);
}

static void sand(int cn, int serial, int where, int unused1, int unused2) {
    struct dungeon_mob_data *dat;
    int n, co, x = where & 255, y = where >> 8 & 255, far = 0, px = x, py = y;

    if (!(dat = alive(cn, serial))) return;
    for (n = 0; n < (SAND_RADIUS * 2 + 1) * (SAND_RADIUS * 2 + 1); n++) {
        int tx = x + n % (SAND_RADIUS * 2 + 1) - SAND_RADIUS, ty = y + n / (SAND_RADIUS * 2 + 1) - SAND_RADIUS;

        if (wall(tx, ty) || ((tx != x || ty != y) && !los_can_see(0, x, y, tx, ty, SAND_RADIUS + 1))) continue;
        if (!(n & 1)) create_mist(tx, ty);
        if (!(co = map[tx + ty * MAXMAP].ch) || !(ch[co].flags & (CF_PLAYER | CF_PLAYERLIKE)) || !can_attack(cn, co)) continue;
        in_the_eyes(cn, co);
    }
    if ((co = fight_driver_nearest(cn))) px = ch[co].x, py = ch[co].y;
    far = dungeon_far_corner(dat, px, py, &dat->run_x, &dat->run_y);
    if (far) dat->run_until = ticker + RUN_TIME;
}

static void throw_sand(int cn, int co, struct dungeon_mob_data *dat) {
    struct lord_mark m = {.x1 = ch[cn].x, .y1 = ch[cn].y, .x2 = ch[cn].x, .y2 = ch[cn].y, .radius = SAND_RADIUS, .ticks = LORD_QUICK, .kind = INTENT_SAND};

    dat->sand = 1;
    dat->over = ticker + LORD_QUICK;
    dat->next = max(dat->next, dat->over + RUN_TIME);
    say(cn, "How about some sand in thy eyes?");
    intent_send_marks(cn, co, ch[co].x, ch[co].y, &m, 1);
    set_timer(dat->over, sand, cn, ch[cn].serial, coords(m.x1, m.y1, 0, 0), 0, 0);
    do_idle(cn, LORD_QUICK);
}

static int runs(int cn, struct dungeon_mob_data *dat) {
    if (!dat->run_until) return 0;
    if (ticker < dat->run_until && (ch[cn].x != dat->run_x || ch[cn].y != dat->run_y)) {
        bzero(ch[cn].enemy, sizeof(ch[cn].enemy)); // nobody's blows hold him now (escape.c). He doesn't hurry: a fighter who does keeps up with him
        if (move_driver(cn, dat->run_x, dat->run_y, 0) || move_driver(cn, dat->run_x, dat->run_y, 1)) return 1;
        return 0; // they stand around him: he fights on and tries again
    }
    dat->run_until = 0;
    dat->next = ticker + TICKS;
    return 0;
}

// Nobody has fought him for BOSS_HEAL: as good as new, and he calls help again. His life alone says nothing, it may have grown back by itself.
static void as_new(int cn, struct dungeon_mob_data *dat) {
    if (ticker - dat->rest <= BOSS_HEAL) return;
    dat->called = dat->sand = 0;
    call_guards(cn, dat);
    if (ch[cn].hp >= ch[cn].value[0][V_HP] * POWERSCALE) return;
    ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
    set_sector(ch[cn].x, ch[cn].y);
}

void dungeon_boss(int cn, int ret, int lastact) {
    struct dungeon_mob_data *dat = get_data(cn, DRD_DUNGEONMOB, sizeof(struct dungeon_mob_data));
    const struct dun_type *t;
    int co, dist, n;

    if (!dat) {
        remove_destroy_char(cn);
        return;
    }
    t = dun_type + dungeon_type(dat);
    messages(cn);
    ch[cn].mana = ch[cn].endurance = 0; // he casts only what he marks
    if (!dat->guarded) {
        dat->guarded = 1;
        dat->rest = ticker;
        call_guards(cn, dat);
    }

    if (ticker < dat->over) {
        do_idle(cn, dat->over - ticker);
        return;
    }
    if (runs(cn, dat)) return;
    fight_driver_update(cn);
    if ((co = fight_driver_nearest(cn))) {
        for (n = 0; n < 2; n++)
            if (guard_lives(dat, n) && !fight_driver_nearest(dat->guard[n])) fight_driver_add_enemy(dat->guard[n], co, 1, 1);
        if (ticker - dat->fought > BOSS_HEAL) {
            dat->next = ticker + BOSS_FIRST;
            if (dat->fought) as_new(cn, dat);
        }
        dat->fought = dat->rest = ticker;
        if (dat->called < t->calls && ch[cn].hp < ch[cn].value[0][V_HP] * POWERSCALE / (t->calls + 1) * (t->calls - dat->called)) {
            dat->called++;
            call_help(cn, co, dat);
            return;
        }
        if (t->sand && !dat->sand && ch[cn].hp < ch[cn].value[0][V_HP] * POWERSCALE / 2 && can_leave(co)) {
            throw_sand(cn, co, dat);
            return;
        }
        dist = max(abs(ch[cn].x - ch[co].x), abs(ch[cn].y - ch[co].y));
        if (lord_attacks && dist <= LORD_REACH && ticker >= dat->next && can_attack(cn, co) && can_leave(co) && mark_ground(cn, co, dat)) return;
    }
    if (fight_driver_attack_visible(cn, 0)) return;
    if (fight_driver_follow_invisible(cn)) return;
    if (secure_move_driver(cn, ch[cn].tmpx, ch[cn].tmpy, DX_RIGHTDOWN, ret, lastact)) return;
    as_new(cn, dat); // they ran or died
    do_idle(cn, TICKS / 2);
}

void dungeon_died(int cn, int co) {
    struct dungeon_mob_data *dat = get_data(cn, DRD_DUNGEONMOB, sizeof(struct dungeon_mob_data));

    struct dungeon_mob_data *boss;

    if (dat && dat->lord && (boss = alive(dat->lord, dat->lord_serial))) boss->rest = ticker; // the next one comes after BOSS_HEAL, not at once
    if (!dat || dat->pack == DUNGEON_NOT_COUNTED) return;
    if (dat->kind != DUNK_BOSS && !dat->nr && co && (ch[co].flags & CF_PLAYER)) luck(cn);
    dungeon_slain(cn, co, dat);
}
