/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The class skills of Astonia 4 in the game, see classfight.h. Sight,
 * tiles, targets and time are here, the numbers in classskill.c.
 */

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "act.h"
#include "area.h"
#include "balance.h"
#include "clan.h"
#include "combat.h"
#include "command.h"
#include "create.h"
#include "death.h"
#include "direction.h"
#include "do.h"
#include "drvlib.h"
#include "effect.h"
#include "error.h"
#include "ext.h"
#include "log.h"
#include "los.h"
#include "map.h"
#include "notify.h"
#include "party.h"
#include "player_driver.h"
#include "regen.h"
#include "sector.h"
#include "see.h"
#include "skill.h"
#include "talk.h"
#include "timer.h"
#include "tool.h"
#include "classpick.h"
#include "classskill.h"
#include "classfight.h"
#include "lordbody.h"

_Static_assert(CLASS_TICKS == TICKS, "classskill.h counts in other ticks than the server");

int get_fight_skill(int cn); // balance.c

#define MAXBANNER 64 // standing in one area at once
#define BANNER_LOOK 6 // ticks between looking which standard is near
#define DUR_CLASS 12 // as every blow and spell (do.c)

struct class_mark { // what the class skills left on a character, by number
    int serial; // whose it is, numbers get reused
    int resist; // stuns and freezes fail before this tick
    int charge, plant; // tick from which he can charge and plant again
    int bonus; // of the standard he stands near
};

struct banner {
    int cn, serial;
    int owner, oserial;
    int end, bonus;
    int shown; // when to tell the clients again
};

static struct class_mark marks[TOTAL_MAXCHARS];
static struct banner banners[MAXBANNER];

static struct class_mark *mark_of(int cn) {
    struct class_mark *m = marks + cn;

    if (m->serial != ch[cn].serial) {
        memset(m, 0, sizeof(*m));
        m->serial = ch[cn].serial;
    }
    return m;
}

static int tile_dist(int cn, int co) {
    return max(abs(ch[cn].x - ch[co].x), abs(ch[cn].y - ch[co].y));
}

static int sees_tile(int x1, int y1, int x2, int y2, int dist) {
    return los_can_see(0, x1, y1, x2, y2, dist + 2); // it says yes to less than its distance minus one
}

// ----- starting an action -----

static int may_start(int cn, int v, int endurance, int mana) {
    if (cn < 1 || cn >= MAXCHARS) {
        error = ERR_ILLEGAL_CHARNO;
        return 0;
    }
    if (ch[cn].flags & CF_DEAD) {
        error = ERR_DEAD;
        return 0;
    }
    if (!classpick_on() || !ch[cn].value[1][v] || !ch[cn].value[0][v]) {
        error = ERR_UNKNOWN_SPELL;
        return 0;
    }
    if ((ch[cn].flags & CF_NOMAGIC) && !(ch[cn].flags & CF_NONOMAGIC)) {
        error = ERR_UNCONCIOUS;
        return 0;
    }
    if (ch[cn].endurance < endurance * POWERSCALE || ch[cn].mana < mana * POWERSCALE) {
        error = ERR_MANA_LOW;
        return 0;
    }
    return 1;
}

static void start(int cn, int action, int base) {
    ch[cn].action = action;
    ch[cn].duration = speed(ch[cn].value[0][V_SPEED], ch[cn].speed_mode, base);
    if (ch[cn].speed_mode == SM_FAST) ch[cn].endurance -= end_cost(cn);
}

static int not_yet(int cn, int v, int tick) {
    if (ticker >= tick) return 0;
    log_char(cn, LOG_SYSTEM, 0, "Thou canst not use %s for another %d seconds.", skill[v].name, (tick - ticker + TICKS - 1) / TICKS);
    error = ERR_NO_EFFECT;
    return 1;
}

static int is_target(int cn, int co, int serial) {
    if (co < 1 || co >= MAXCHARS || !ch[co].flags || (serial && ch[co].serial != serial)) {
        error = ERR_DEAD;
        return 0;
    }
    if (!char_see_char(cn, co)) {
        error = ERR_NOT_VISIBLE;
        return 0;
    }
    if (!can_attack(cn, co)) {
        error = ERR_ILLEGAL_ATTACK;
        return 0;
    }
    return 1;
}

static int ally(int cn, int co);

static void put16(unsigned char *p, int v) {
    p[0] = v & 255;
    p[1] = v >> 8;
}

static int warrior_power(int cn, int v) {
    return classskill_power(ch[cn].value[0][v], get_fight_skill(cn));
}

int classfight_action(int action) {
    switch (action) {
    case AC_WHIRLWIND:
        return AC_ATTACK3;
    case AC_CHARGE:
        return AC_ATTACK2;
    case AC_BANNER:
        return AC_USE;
    case AC_FROSTBOLT1:
        return AC_FIREBALL1;
    case AC_FROSTBOLT2:
        return AC_FIREBALL2;
    default:
        return action;
    }
}

// ----- what others see -----

// EXT_SV_CLASS 3, to everybody who sees cn: what happens to or around him,
// for clients that draw it. nr 0: whether the viewer is on owner's side.
static void show(int cn, int what, int value, int ticks, int nr, int owner) {
    unsigned char buf[11] = {3, what};
    int n, co;

    for (n = 1; n < MAXPLAYER; n++) {
        if (!player[n] || (co = player[n]->cn) < 1 || co >= MAXCHARS || ch[co].player != n || !(ch[co].flags & CF_PLAYER)) continue;
        if (tile_dist(cn, co) > DISTMAX || (co != cn && !char_see_char(co, cn))) continue;
        put16(buf + 2, cn);
        buf[4] = min(255, value);
        put16(buf + 5, max(0, min(65535, ticks)));
        put16(buf + 7, owner ? ally(co, owner) : nr & 65535);
        put16(buf + 9, owner ? 0 : nr >> 16);
        ext_send(n, EXT_SV_CLASS, buf, sizeof(buf));
    }
}

// ----- stuns, freezes and what they leave behind -----

static int immunity_of(int co) {
    int immun = ch[co].value[0][V_IMMUNITY];

    if (ch[co].value[1][V_RAGE]) immun += ch[co].rage / POWERSCALE / RAGEMOD;
    return immun;
}

int classfight_stun(int co, int duration) {
    struct class_mark *m;

    if (!classpick_on() || co < 1 || co >= MAXCHARS) return 1;
    m = mark_of(co);
    if (classskill_resists(ticker, m->resist)) return 0;
    m->resist = classskill_resist_until(ticker, duration);
    show(co, CLASS_SEES_RESIST, 0, m->resist - ticker, 0, 0);

    return 1;
}

// the speed co has lost to spells: only the strongest slow counts (update_char())
static int slowed(int co) {
    int n, m, in, slow = 0;

    for (n = 12; n < 30; n++) {
        if (!(in = ch[co].item[n])) continue;
        if (it[in].driver != IDR_FREEZE && it[in].driver != IDR_WARCRY && it[in].driver != IDR_FROSTBOLT) continue;
        for (m = 0; m < MAXMOD; m++) {
            if (it[in].mod_index[m] == V_SPEED) slow = min(slow, it[in].mod_value[m]);
        }
    }
    return slow;
}

// as warcry_someone() in act.c, without its damage
static void stun(int cn, int co, int str, int duration) {
    int fre, in, n;

    if (str >= 0 || !classfight_stun(co, duration)) return;
    if (!(fre = add_same_spell(co, IDR_WARCRY))) return;
    if (!(in = ch[co].item[fre])) in = create_item("warcry_spell");
    if (!in) return;
    if (ch[co].item[fre] && it[in].mod_value[0] < str * 4 / 3) return; // a stronger warcry holds him

    it[in].mod_value[0] = (int)round(str * 1.3334);
    for (n = 1; n < 5; n++) it[in].mod_value[n] = (int)round(str / 10.0);
    it[in].driver = IDR_WARCRY;
    *(int *)(it[in].drdata) = ticker + duration;
    *(int *)(it[in].drdata + 4) = ticker;
    it[in].carried = co;
    ch[co].item[fre] = in;
    create_spell_timer(co, in, fre);
    update_char(co);

    log_char(co, LOG_SYSTEM, 0, "%s's charge stuns you.", ch[cn].name);
}

// ----- Whirlwind -----

int do_whirlwind(int cn) {
    if (!may_start(cn, V_WHIRLWIND, WHIRL_COST, 0)) return 0;

    ch[cn].endurance -= WHIRL_COST * POWERSCALE;
    ch[cn].act1 = whirl_spins(warrior_power(cn, V_WHIRLWIND));
    ch[cn].act2 = 0;
    start(cn, AC_WHIRLWIND, DUR_CLASS);
    show(cn, V_WHIRLWIND, ch[cn].act1, ch[cn].duration, 0, 0);

    return 1;
}

static int whirl_hits(int cn, int co) {
    return co && co != cn && can_attack(cn, co) && !party_spares(cn, co);
}

int act_whirlwind(int cn) {
    int x, y, n = 0, co, serial = ch[cn].serial, power = warrior_power(cn, V_WHIRLWIND), cx = ch[cn].x, cy = ch[cn].y;
    int offense = get_fight_skill(cn) + ch[cn].value[0][V_WHIRLWIND] * 2;

    if ((ch[cn].flags & CF_NOMAGIC) && !(ch[cn].flags & CF_NONOMAGIC)) return 0;

    hurt_equipment(cn, 1);
    sound_area(cx, cy, 7);

    for (y = max(1, cy - WHIRL_RANGE); y <= min(MAXMAP - 2, cy + WHIRL_RANGE); y++) {
        for (x = max(1, cx - WHIRL_RANGE); x <= min(MAXMAP - 2, cx + WHIRL_RANGE); x++) {
            co = map[x + y * MAXMAP].ch;
            if (!whirl_hits(cn, co) || lordbody_is(co) || !sees_tile(cx, cy, x, y, WHIRL_RANGE)) continue;
            class_blow(cn, co, offense, whirl_percent(power));
            if (!ch[cn].flags || ch[cn].serial != serial || ch[cn].x != cx || ch[cn].y != cy) return 0; // it killed him
        }
    }
    while ((co = lordbody_next(&n))) {
        if (!whirl_hits(cn, co) || !lordbody_reached(co, cx, cy, WHIRL_RANGE)) continue;
        class_blow(cn, co, offense, whirl_percent(power));
        if (!ch[cn].flags || ch[cn].serial != serial || ch[cn].x != cx || ch[cn].y != cy) return 0;
    }
    if (!(ch[cn].flags & CF_NONOTIFY)) notify_area(cx, cy, NT_CHAR, cn, 0, 0);

    if (--ch[cn].act1 > 0) { // the next spin
        ch[cn].dir = ch[cn].dir % 8 + 1;
        ch[cn].step = 0;
        ch[cn].duration = speed(ch[cn].value[0][V_SPEED], ch[cn].speed_mode, DUR_CLASS);
        show(cn, V_WHIRLWIND, ch[cn].act1, ch[cn].duration, 0, 0);
        set_sector(cx, cy);
    }
    return 1;
}

// ----- Charge -----

// rules that change from tile to tile: nobody charges across such a line
#define LINE_FLAGS (MF_PEACE | MF_ARENA | MF_CLAN | MF_UNDERWATER | MF_NOMAGIC)

static int walkable(int cn, int m) {
    if (map[m].flags & (MF_MOVEBLOCK | MF_TMOVEBLOCK | MF_DOOR)) return 0;
    if (map[m].ch && map[m].ch != cn) return 0;
    return !((map[m].flags ^ map[ch[cn].x + ch[cn].y * MAXMAP].flags) & LINE_FLAGS);
}

// a straight run from where cn stands to x,y
static int free_run(int cn, int x, int y) {
    int dx = x - ch[cn].x, dy = y - ch[cn].y, n, steps = max(abs(dx), abs(dy)) * 2, tx, ty, lx = ch[cn].x, ly = ch[cn].y;

    for (n = 1; n <= steps; n++) {
        tx = (ch[cn].x * 1024 + 512 + dx * 1024 * n / steps) / 1024;
        ty = (ch[cn].y * 1024 + 512 + dy * 1024 * n / steps) / 1024;
        if (tx == lx && ty == ly) continue;
        if (!walkable(cn, tx + ty * MAXMAP)) return 0;
        if (tx != lx && ty != ly && (!walkable(cn, tx + ly * MAXMAP) || !walkable(cn, lx + ty * MAXMAP))) return 0; // not through a corner, as walking
        lx = tx, ly = ty;
    }
    return 1;
}

// the tile beside co that cn reaches first, 0: none
static int charge_tile(int cn, int co, int *px, int *py) {
    static const int ox[4] = {1, -1, 0, 0}, oy[4] = {0, 0, 1, -1};
    int n, x, y, d, best = 0;

    if (abs(ch[cn].x - ch[co].x) + abs(ch[cn].y - ch[co].y) == 1) {
        *px = ch[cn].x, *py = ch[cn].y;
        return 1;
    }
    for (n = 0; n < 4; n++) {
        x = ch[co].x + ox[n], y = ch[co].y + oy[n];
        if (x < 1 || x > MAXMAP - 2 || y < 1 || y > MAXMAP - 2) continue;
        d = abs(x - ch[cn].x) + abs(y - ch[cn].y) + 1;
        if ((best && d >= best) || !walkable(cn, x + y * MAXMAP) || !free_run(cn, x, y)) continue;
        best = d, *px = x, *py = y;
    }
    return best;
}

int do_charge(int cn, int co, int serial) {
    int x, y;

    if (!may_start(cn, V_CHARGE, CHARGE_COST, 0) || !is_target(cn, co, serial)) return 0;
    if (not_yet(cn, V_CHARGE, mark_of(cn)->charge)) return 0;
    if (tile_dist(cn, co) > CHARGE_RANGE || !charge_tile(cn, co, &x, &y)) {
        error = ERR_ILLEGAL_COORDS;
        return 0;
    }

    ch[cn].endurance -= CHARGE_COST * POWERSCALE;
    mark_of(cn)->charge = ticker + CHARGE_WAIT;
    ch[cn].act1 = co;
    ch[cn].act2 = ch[co].serial;
    ch[cn].dir = offset2dx(ch[cn].x, ch[cn].y, ch[co].x, ch[co].y);
    start(cn, AC_CHARGE, DUR_CLASS);
    show(cn, V_CHARGE, 0, ch[cn].duration, co, 0);
    classfight_send(cn);

    return 1;
}

int act_charge(int cn) {
    int co = ch[cn].act1, x, y, fx = ch[cn].x, fy = ch[cn].y, serial = ch[cn].serial, power = warrior_power(cn, V_CHARGE), dir;

    if ((ch[cn].flags & CF_NOMAGIC) && !(ch[cn].flags & CF_NONOMAGIC)) return 0;
    if (!is_target(cn, co, ch[cn].act2) || tile_dist(cn, co) > CHARGE_RANGE + 1) return 0; // he got away

    hurt_equipment(cn, 1);
    if (!charge_tile(cn, co, &x, &y)) return 0;

    if (x != fx || y != fy) {
        remove_char(cn);
        if (!set_char(cn, x, y, 0) && !set_char(cn, fx, fy, 1) && !drop_char(cn, fx, fy, 1)) {
            elog("act_charge(): %s has nowhere to stand at %d,%d", ch[cn].name, fx, fy);
            ch[cn].x = fx, ch[cn].y = fy;
            return 0;
        }
        if (!ch[cn].flags || ch[cn].serial != serial || ch[cn].x != x || ch[cn].y != y) return 0; // a trap or a door took him
        if (!ch[co].flags || !can_attack(cn, co)) return 0;
    }
    if ((dir = offset2dx(x, y, ch[co].x, ch[co].y))) ch[cn].dir = dir;
    set_sector(x, y);
    if (!(ch[cn].flags & CF_NONOTIFY)) notify_area(x, y, NT_CHAR, cn, 0, 0);

    stun(cn, co, charge_stun(power, immunity_of(co)), CHARGE_STUN);
    sound_area(x, y, 7);
    class_blow(cn, co, -1, charge_percent(power));

    return 1;
}

// ----- Battle Standard -----

static struct banner *banner_of(int cn) {
    int n;

    for (n = 0; n < MAXBANNER; n++) {
        if (banners[n].cn == cn && cn && ch[cn].flags && banners[n].serial == ch[cn].serial) return banners + n;
    }
    return NULL;
}

int classfight_banner_owner(int cn) {
    struct banner *b = banner_of(cn);

    if (!b || !ch[b->owner].flags || ch[b->owner].serial != b->oserial) return 0;
    return b->owner;
}

static void banner_gone(struct banner *b) {
    int cn = b->cn, serial = b->serial;

    b->cn = 0;
    if (cn && ch[cn].flags && ch[cn].serial == serial) remove_destroy_char(cn);
}

int do_banner(int cn) {
    if (!may_start(cn, V_BANNER, BANNER_COST, 0) || not_yet(cn, V_BANNER, mark_of(cn)->plant)) return 0;
    if (map[ch[cn].x + ch[cn].y * MAXMAP].flags & MF_PEACE) {
        error = ERR_ILLEGAL_COORDS;
        return 0;
    }
    start(cn, AC_BANNER, DUR_CLASS);

    return 1;
}

static int plant(int cn, int co) {
    int n, dir, dx, dy, x, y;

    for (n = 0; n < 8; n++) { // in front of him first
        dir = (ch[cn].dir - 1 + ((n & 1) ? (n + 1) / 2 : 8 - n / 2)) % 8 + 1;
        dx2offset(dir, &dx, &dy, NULL);
        x = ch[cn].x + dx, y = ch[cn].y + dy;
        if (x < 1 || x > MAXMAP - 2 || y < 1 || y > MAXMAP - 2) continue;
        if (!walkable(cn, x + y * MAXMAP) || map[x + y * MAXMAP].it || !sees_tile(ch[cn].x, ch[cn].y, x, y, 1)) continue;
        if (set_char(co, x, y, 1)) return 1;
    }
    return 0;
}

int act_banner(int cn) {
    struct banner *b, *mine = NULL;
    int n, co, power = warrior_power(cn, V_BANNER);

    if ((ch[cn].flags & CF_NOMAGIC) && !(ch[cn].flags & CF_NONOMAGIC)) return 0;
    if (ch[cn].endurance < BANNER_COST * POWERSCALE) return 0;

    for (n = 0; n < MAXBANNER; n++) {
        b = banners + n;
        if (b->cn && banner_of(b->cn) != b) b->cn = 0; // knocked down
        if (b->cn && b->owner == cn) banner_gone(b); // one each
        if (!b->cn && !mine) mine = b;
    }
    if (!mine || !(co = create_char("battle_standard", 0))) return 0;

    ch[co].value[1][V_HP] = banner_hp(power);
    ch[co].group = ch[cn].group;
    ch[co].dir = DX_RIGHTDOWN;
    snprintf(ch[co].description, sizeof(ch[co].description), "The battle standard of %s.", ch[cn].name);
    update_char(co);
    ch[co].hp = ch[co].value[0][V_HP] * POWERSCALE;

    if (!plant(cn, co)) {
        destroy_char(co);
        log_char(cn, LOG_SYSTEM, 0, "There is no room to plant a standard.");
        return 0;
    }
    ch[co].tmpx = ch[co].x;
    ch[co].tmpy = ch[co].y;

    mine->cn = co;
    mine->serial = ch[co].serial;
    mine->owner = cn;
    mine->oserial = ch[cn].serial;
    mine->end = ticker + BANNER_TIME;
    mine->shown = 0;
    mine->bonus = banner_bonus(power);

    ch[cn].endurance -= BANNER_COST * POWERSCALE;
    mark_of(cn)->plant = ticker + BANNER_WAIT;
    sound_area(ch[co].x, ch[co].y, 8);
    classfight_send(cn);

    return 1;
}

void classfight_banner_driver(int cn) {
    struct banner *b = banner_of(cn);
    struct msg *msg, *next;

    for (msg = ch[cn].msg; msg; msg = next) {
        next = msg->next;
        remove_message(cn, msg);
    }
    if (!b || !classpick_on() || ticker >= b->end || !classfight_banner_owner(cn)) {
        if (b) banner_gone(b);
        else remove_destroy_char(cn);
        return;
    }
    if (ticker >= b->shown) { // again and again, for those who come later
        b->shown = ticker + TICKS;
        show(cn, V_BANNER, BANNER_RANGE, b->end - ticker, 0, b->owner);
    }
    do_idle(cn, TICKS / 4);
}

static int ally(int cn, int co) { // co's standard helps cn
    int c1, c2;

    if (cn == co || (party_id(cn) && party_id(cn) == party_id(co))) return 1;
    if (!(map[ch[cn].x + ch[cn].y * MAXMAP].flags & map[ch[co].x + ch[co].y * MAXMAP].flags & MF_CLAN)) return 0;

    return (c1 = get_char_clan(cn)) && (c2 = get_char_clan(co)) && c1 == c2;
}

int classfight_bonus(int cn) {
    if (cn < 1 || cn >= MAXCHARS || !classpick_on() || marks[cn].serial != ch[cn].serial) return 0;
    return marks[cn].bonus;
}

void classfight_tick(int cn) {
    struct class_mark *m;
    int n, co, owner, best = 0;

    if ((ticker + cn) % BANNER_LOOK) return;
    if (!classpick_on() && marks[cn].serial != ch[cn].serial) return;

    if (classpick_on()) {
        for (n = 0; n < MAXBANNER; n++) { // the strongest counts, two don't add up
            if (!(co = banners[n].cn) || banners[n].bonus <= best || !(owner = classfight_banner_owner(co))) continue;
            if (tile_dist(cn, co) > BANNER_RANGE || !ally(cn, owner)) continue;
            if (!sees_tile(ch[co].x, ch[co].y, ch[cn].x, ch[cn].y, BANNER_RANGE)) continue;
            best = banners[n].bonus;
        }
    }
    m = mark_of(cn);
    if (m->bonus == best) return;
    m->bonus = best;
    update_char(cn);
    classfight_send(cn);
}

// ----- Frostbolt -----

int do_frostbolt(int cn, int co, int serial) {
    int x, y;

    if (!may_start(cn, V_FREEZE, 0, FROST_COST) || !is_target(cn, co, serial)) return 0;
    if (tile_dist(cn, co) > FROST_RANGE) {
        error = ERR_ILLEGAL_COORDS;
        return 0;
    }
    if (!may_add_spell(cn, IDR_FIRE)) { // shares its second with the fireball
        error = ERR_ALREADY_WORKING;
        return 0;
    }
    // at the tile he is walking to
    x = ch[co].tox ? ch[co].tox : ch[co].x;
    y = ch[co].toy ? ch[co].toy : ch[co].y;
    if (x == ch[cn].x && y == ch[cn].y) x = ch[co].x, y = ch[co].y;

    ch[cn].mana -= FROST_COST * POWERSCALE;
    ch[cn].act1 = x;
    ch[cn].act2 = y;
    ch[cn].dir = offset2dx(ch[cn].x, ch[cn].y, x, y);
    start(cn, AC_FROSTBOLT1, DUR_CLASS / 2);
    show(cn, V_FREEZE, 0, ch[cn].duration, 0, 0);

    return 1;
}

int act_frostbolt(int cn) {
    int fn;

    if ((ch[cn].flags & CF_NOMAGIC) && !(ch[cn].flags & CF_NONOMAGIC)) return 0;
    if (!add_spell(cn, IDR_FIRE, TICKS, "spellblock_spell")) return 0;

    hurt_equipment(cn, 1);

    if ((fn = create_fireball(cn, ch[cn].x, ch[cn].y, ch[cn].act1, ch[cn].act2, spellpower(cn, V_FREEZE)))) {
        ef[fn].type = EF_FROSTBOLT;
        ef[fn].light = 40;
        ef[fn].stop = ticker + FROST_RANGE + 1; // one tile a tick
        show(cn, V_FREEZE, 0, FROST_RANGE + 1, fn, 0);
        if (!(ch[cn].flags & CF_NONOTIFY)) notify_area(ch[cn].x, ch[cn].y, NT_CHAR, cn, 0, 0);
        notify_area(ch[cn].x, ch[cn].y, NT_SPELL, cn, V_FREEZE, fn);
        sound_area(ch[cn].x, ch[cn].y, 5);
    }
    ch[cn].action = AC_FROSTBOLT2;
    ch[cn].step = 0;

    return 1;
}

// slows co by one more fifth of a Freeze, whoever's bolts the others were
static void frost(int co, int str) {
    int fre, in, stacks = 1, slow;

    if (!(fre = add_same_spell(co, IDR_FROSTBOLT))) return;
    if ((in = ch[co].item[fre])) stacks = min(FROST_STACKS, *(int *)(it[in].drdata + 8) + 1);

    if ((slow = frost_slow(str, immunity_of(co), stacks)) >= 0) return;
    if (!in) in = create_item("freeze_spell");
    if (!in) return;

    it[in].driver = IDR_FROSTBOLT;
    it[in].mod_value[0] = stacks > 1 ? min(slow, it[in].mod_value[0]) : slow; // a weak caster doesn't thaw him
    *(int *)(it[in].drdata) = ticker + FROST_TIME;
    *(int *)(it[in].drdata + 4) = ticker;
    *(int *)(it[in].drdata + 8) = stacks;
    it[in].carried = co;
    ch[co].item[fre] = in;
    create_spell_timer(co, in, fre);
    update_char(co);
    show(co, CLASS_SEES_CHILL, stacks, FROST_TIME, 0, 0);
}

static int frost_may(int cn, int co) {
    return co && cn && co != cn && can_attack(cn, co) && !party_spares(cn, co);
}

static void frost_hit(int fn, int co, int percent) {
    int cn = ef[fn].cn, str = ef[fn].strength;

    if (!frost_may(cn, co)) return;

    regen_fight(cn, co);
    str = staff_damage(cn, co, frost_damage(str, immunity_of(co), slowed(co)) * percent / 100); // the slow of the hits before
    frost(co, ef[fn].strength);
    hurt(co, str, cn, 10, 60, 85);
}

// A bolt also chills whoever it passes. They get it when it has left them, or
// at its end: until then it may still hit them itself, and nobody gets both.
// Its list also knows whom it has hit, for it goes through monsters.
#define MAXAURA 128 // bolts in the air, those above it have none and end at the first they hit
#define MAXCHILLED 96 // near one bolt or hit by it, there are 70 tiles

static struct aura {
    int fn, serial, until, cnt;
    struct {
        int cn, serial, done;
    } who[MAXCHILLED];
} auras[MAXAURA];

static struct aura *aura_of(int fn) {
    struct aura *a, *empty = NULL;

    for (a = auras; a < auras + MAXAURA; a++) {
        if (a->until >= ticker && a->fn == fn && a->serial == ef[fn].serial) return a;
        if (a->until < ticker) empty = a;
    }
    if (!empty) return NULL;
    empty->fn = fn;
    empty->serial = ef[fn].serial;
    empty->until = ef[fn].stop;
    empty->cnt = 0;

    return empty;
}

static void aura_near(struct aura *a, int cn, int co) {
    int n;

    if (!frost_may(cn, co) || !is_visible(cn, co)) return;
    for (n = 0; n < a->cnt; n++) {
        if (a->who[n].cn == co) return;
    }
    if (n == MAXCHILLED) return;
    a->who[n].cn = co;
    a->who[n].serial = ch[co].serial;
    a->who[n].done = 0;
    a->cnt++;
}

// the bolt is at x,y: remember who is near
static void aura_passes(struct aura *a, int cn, int x, int y) {
    int tx, ty, co, n = 0;

    for (ty = max(1, y - FROST_AURA_RANGE); ty <= min(MAXMAP - 2, y + FROST_AURA_RANGE); ty++) {
        for (tx = max(1, x - FROST_AURA_RANGE); tx <= min(MAXMAP - 2, x + FROST_AURA_RANGE); tx++) {
            if (!(co = map[tx + ty * MAXMAP].ch) || lordbody_is(co) || !sees_tile(x, y, tx, ty, FROST_AURA_RANGE)) continue;
            aura_near(a, cn, co);
        }
    }
    while ((co = lordbody_next(&n))) {
        if (lordbody_reached(co, x, y, FROST_AURA_RANGE)) aura_near(a, cn, co);
    }
}

static int aura_left(int co, int x, int y) {
    if (lordbody_is(co)) return !lordbody_reached(co, x, y, FROST_AURA_RANGE);
    return max(abs(ch[co].x - x), abs(ch[co].y - y)) > FROST_AURA_RANGE;
}

// chills those whom the bolt at x,y has left, at its end all of them
static void aura_chills(struct aura *a, int fn, int x, int y, int end) {
    int n, co, cn = ef[fn].cn;

    for (n = 0; n < a->cnt; n++) {
        co = a->who[n].cn;
        if (a->who[n].done || (!end && !aura_left(co, x, y))) continue;
        a->who[n].done = 1;
        if (ch[co].flags && ch[co].serial == a->who[n].serial && ch[cn].serial == ef[fn].sercn) frost_hit(fn, co, FROST_AURA);
    }
    if (end) a->until = 0;
}

// the bolt itself hits co. False if it or its aura had him before
static int aura_hits(struct aura *a, int co) {
    int n;

    for (n = 0; n < a->cnt; n++) {
        if (a->who[n].cn != co) continue;
        if (a->who[n].done) return 0;
        a->who[n].done = 1;
        return 1;
    }
    if (n == MAXCHILLED) return 0;
    a->who[n].cn = co;
    a->who[n].serial = ch[co].serial;
    a->who[n].done = 1;
    a->cnt++;

    return 1;
}

// the bolt of a player is at x,y, and what is there or 0: hits him and every lord whose body it is in. They don't stop it
static void bolt_pierces(struct aura *a, int fn, int what, int x, int y) {
    int co, n = 0, cn = ef[fn].cn;

    if (what && aura_hits(a, what)) frost_hit(fn, what, 100);
    while ((co = lordbody_next(&n))) {
        if (lordbody_crossed(cn, co, ef[fn].frx, ef[fn].fry, x, y) && aura_hits(a, co)) frost_hit(fn, co, 100);
    }
}

// whom the bolt of a monster ends at, 0: a wall. Somebody on his way to this tile is hit too
static int bolt_target(int fn, int lord, int m) {
    int d, co;
    static const int o[8] = {1, -1, MAXMAP, -MAXMAP, MAXMAP + 1, MAXMAP - 1, -MAXMAP + 1, -MAXMAP - 1};

    if (map[m].ch && map[m].ch != ef[fn].cn) return map[m].ch; // also if he stands in front of a lord
    if (lord || map[m].ch) return lord ? lord : map[m].ch;

    for (d = 0; d < 8; d++) {
        co = map[m + o[d]].ch;
        if (co && ch[co].tox + ch[co].toy * MAXMAP == m) return co;
    }
    return 0;
}

// Half a tile at a time, to jump over nothing. It chills those it passes and ends at walls and after its range. A player's
// bolt hits every monster in its way once and ends at a player he could fight (shot_ends()), a monster's at the first character.
void ef_frostbolt(int fn) {
    int cn = ef[fn].cn, dx, dy, n, m, most, lord, x, y, oldx, oldy, co, pierces, ends;
    struct aura *a;

    while (ef[fn].field_cnt) {
        ef[fn].field_cnt--;
        remove_effect_map(fn, ef[fn].m[ef[fn].field_cnt]);
    }
    dx = ef[fn].tox - ef[fn].frx;
    dy = ef[fn].toy - ef[fn].fry;
    most = max(abs(dx), abs(dy));

    if (!cn || !ch[cn].flags || ch[cn].serial != ef[fn].sercn || ticker >= ef[fn].stop || !most) {
        if (cn && ch[cn].flags && ticker == ef[fn].stop && (a = aura_of(fn))) aura_chills(a, fn, 0, 0, 1);
        remove_effect(fn);
        free_effect(fn);
        return;
    }

    a = aura_of(fn);
    pierces = a && shot_by_player(cn); // without its list it wouldn't know whom it has hit

    for (n = 0; n < 2; n++) {
        oldx = shot_tile(cn, ef[fn].frx, ef[fn].x);
        oldy = shot_tile(cn, ef[fn].fry, ef[fn].y);
        ef[fn].x += dx * 512 / most;
        ef[fn].y += dy * 512 / most;
        if (ef[fn].x < 1024 || ef[fn].x >= (MAXMAP - 1) * 1024 || ef[fn].y < 1024 || ef[fn].y >= (MAXMAP - 1) * 1024) {
            if (a) aura_chills(a, fn, 0, 0, 1);
            remove_effect(fn);
            free_effect(fn);
            return;
        }
        x = shot_tile(cn, ef[fn].frx, ef[fn].x);
        y = shot_tile(cn, ef[fn].fry, ef[fn].y);
        m = x + y * MAXMAP;

        if (pierces) {
            ends = shot_ends(cn, oldx, oldy, x, y, &co);
            if (!ends) bolt_pierces(a, fn, co, x, y);
        } else {
            lord = lordbody_stops(cn, ef[fn].frx, ef[fn].fry, x, y);
            ends = lord || (fire_map_block(m) && map[m].ch != cn && ch[cn].tox + ch[cn].toy * MAXMAP != m);
            co = ends ? bolt_target(fn, lord, m) : 0;
        }
        if (!ends) {
            if (a && (x != oldx || y != oldy)) {
                aura_passes(a, cn, x, y);
                aura_chills(a, fn, x, y, 0);
            }
            continue;
        }
        remove_effect(fn);
        if (!a || aura_hits(a, co)) frost_hit(fn, co, 100);
        if (a) aura_chills(a, fn, x, y, 1);
        free_effect(fn);
        return;
    }
    set_effect_map(fn, shot_tile(cn, ef[fn].frx, ef[fn].x), shot_tile(cn, ef[fn].fry, ef[fn].y));
}

// ----- Heal -----

int classfight_heals(int cn) {
    return classpick_on() && (ch[cn].flags & CF_PLAYER); // monsters heal as ever
}

// what cn's Heal gives co now. He pays for it here
int classfight_heal_cast(int cn, int co) {
    int points = classheal_points(spellpower(cn, V_HEAL), ch[cn].mana, cn == co);

    ch[cn].mana -= classheal_mana(points, cn == co);

    return points;
}

void classfight_heal(int co, int points) {
    int fre, in;

    if (!(fre = add_same_spell(co, IDR_CLASSHEAL))) return;
    if ((in = ch[co].item[fre])) {
        if (points < *(int *)(it[in].drdata + 8)) return; // the stronger one stays, two don't add up
        destroy_item(in);
    }
    if (!(in = create_item("heal_spell"))) return;

    it[in].driver = IDR_CLASSHEAL;
    *(int *)(it[in].drdata) = ticker + CLASSHEAL_TICKS;
    *(int *)(it[in].drdata + 4) = ticker;
    *(int *)(it[in].drdata + 8) = points;
    it[in].carried = co;
    ch[co].item[fre] = in;
    create_spell_timer(co, in, fre);
}

void classfight_heal_tick(int cn, int in, int pos, int cserial, int iserial) {
    int hp, shield, step = TICKS / 4;

    if (!ch[cn].flags || ch[cn].serial != cserial || !it[in].flags || it[in].serial != iserial || ch[cn].item[pos] != in) return;

    hp = ch[cn].hp, shield = ch[cn].lifeshield;
    if (!(ch[cn].flags & CF_DEAD)) {
        classheal_give(*(int *)(it[in].drdata + 8) / CLASSHEAL_STEPS, &hp, ch[cn].value[0][V_HP] * POWERSCALE, &shield, ch[cn].value[0][V_MAGICSHIELD] * POWERSCALE / 2);
        ch[cn].hp = hp;
        ch[cn].lifeshield = shield;
        ch[cn].flags |= CF_SMALLUPDATE;
    }
    if (ticker + step < *(int *)(it[in].drdata)) set_timer(ticker + step, classfight_heal_tick, cn, in, pos, cserial, iserial);
    set_sector(ch[cn].x, ch[cn].y);
}

// ----- orders -----

// whom he means without saying: the one he fights, else the nearest he sees
static int pick_target(int cn, int range) {
    int nr = ch[cn].player, co, best = 0, x, y;

    if (nr && player[nr] && player[nr]->action == PAC_KILL) {
        co = player[nr]->act1;
        if (co > 0 && co < MAXCHARS && ch[co].flags && ch[co].serial == player[nr]->act2 && can_attack(cn, co)) return co;
    }
    for (y = max(1, ch[cn].y - range); y <= min(MAXMAP - 2, ch[cn].y + range); y++) {
        for (x = max(1, ch[cn].x - range); x <= min(MAXMAP - 2, ch[cn].x + range); x++) {
            if (!(co = map[x + y * MAXMAP].ch) || co == cn || !can_attack(cn, co) || !char_see_char(cn, co)) continue;
            if (!best || tile_dist(cn, co) < tile_dist(cn, best)) best = co;
        }
    }
    return best;
}

void classfight_cast(int cn, int v, int co) {
    int nr = ch[cn].player;

    if (!classpick_on() || !nr || !player[nr]) return;
    if (v < 0 || v >= V_MAX || !ch[cn].value[1][v]) {
        log_char(cn, LOG_SYSTEM, 0, "Thou dost not know that skill.");
        return;
    }

    if (v == V_WHIRLWIND) player_driver_selfspell(nr, PAC_WHIRLWIND);
    else if (v == V_BANNER) player_driver_selfspell(nr, PAC_BANNER);
    else if (v == V_CHARGE || v == V_FREEZE) {
        if (co < 1 || co >= MAXCHARS || !ch[co].flags) co = pick_target(cn, v == V_CHARGE ? CHARGE_RANGE : FROST_RANGE);
        if (!co || !char_see_char(cn, co)) {
            log_char(cn, LOG_SYSTEM, 0, "There is nobody to aim at.");
            return;
        }
        player_driver_charspell(nr, v == V_CHARGE ? PAC_CHARGE : PAC_FROSTBOLT, co);
    }
}

int classfight_command(int cn, char *ptr) {
    if (!classpick_on()) return -1;

    if (cmdcmp(ptr, "whirlwind", 5)) classfight_cast(cn, V_WHIRLWIND, 0);
    else if (cmdcmp(ptr, "charge", 6)) classfight_cast(cn, V_CHARGE, 0);
    else if (cmdcmp(ptr, "standard", 5)) classfight_cast(cn, V_BANNER, 0);
    else if (cmdcmp(ptr, "frostbolt", 5)) classfight_cast(cn, V_FREEZE, 0);
    else return -1;

    return 1;
}

void classfight_send(int cn) {
    struct class_mark *m = mark_of(cn);
    unsigned char buf[6];
    int nr = ch[cn].player;

    if (!nr || !player[nr]) return;
    buf[0] = 2;
    buf[1] = min(255, m->bonus);
    put16(buf + 2, max(0, m->charge - ticker));
    put16(buf + 4, max(0, m->plant - ticker));
    ext_send(nr, EXT_SV_CLASS, buf, sizeof(buf));
}
