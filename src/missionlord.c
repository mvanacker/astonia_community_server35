/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The demon lord at the end of a governor's mission, see missionlord.h.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "nolimit.h"
#include "hardcore.h"
#include "log.h"
#include "notify.h"
#include "timer.h"
#include "direction.h"
#include "do.h"
#include "act.h"
#include "drdata.h"
#include "see.h"
#include "talk.h"
#include "map.h"
#include "los.h"
#include "path.h"
#include "create.h"
#include "database.h"
#include "death.h"
#include "drvlib.h"
#include "dungeon.h"
#include "effect.h"
#include "tool.h"
#include "skill.h"
#include "balance.h"
#include "statistics.h"
#include "military.h"
#include "killshare.h"
#include "intent.h"
#include "intent_hook.h"
#include "lordattack.h"
#include "missionlord.h"
#include "lordbody.h"
#include "demonkind.h"
#include "party.h"
#include "lootshare.h"
#include "sector.h"
#include "telemetry.h"
#include "econ.h"
#include "essence.h"
#include "rareluck.h"
#include "skillorb.h"

#define LORD_COMES (TICKS * 5) // after the last demon
#define LORD_FIRST (TICKS * 3) // his first marked attack, after he came
#define LORD_PAUSE (TICKS * 7) // between two of them
#define LORD_NEAR 4 // tiles he appears away from the player, at least
#define LORD_FAR 8 // and at most
#define LORD_LOST (TICKS * 8) // out of sight or reach this long: he appears beside the player again
#define LORD_BORED (TICKS * 180) // so long without a blow from anybody: he leaves
#define LORD_GROUP 11 // his own: the demons around neither help him nor mind him
#define PENTER_LEVEL 5 // template penter<n> is a demon of level n + 5, zones/4, 7, 9 and 27

// Saved with the player (DRD_LORD_PPD): changing it needs a migration, see save.h.
struct lord_ppd {
    int count, level, points; // of the mission he belongs to; count 0: none owed
};

struct lordout { // on the player
    int cn, serial; // his lord, if he is out
    int coming; // ticker he comes at
};

struct lord_data { // on the lord
    int cn, ID; // whom he hunts
    int count, points;
    int came, seen, struck; // ticker he came, last saw the hunted, was last hit
    int next; // ticker of his next marked attack
    int marked; // when he made the last one
    int hit; // and the last one the hunted was still standing on
    int hits, misses;
    int over; // he stands still until then
    int dense; // came in dense pents
    int slain; // by the hunted, who may loot him
    struct lord_once once; // whom the wave of this tick has hit
};

int lord_attacks = 1;

static struct lord_ppd *owed(int cn) {
    struct lord_ppd *ppd = get_data(cn, DRD_LORD_PPD, sizeof(struct lord_ppd));

    return ppd && ppd->count ? ppd : NULL;
}

static int element(void) {
    switch (areaID) {
    case 7:
        return LORD_FIRE;
    case 9:
        return LORD_ICE;
    case HELL_AREA:
        return LORD_HELL;
    default:
        return LORD_EARTH;
    }
}

// the lord of player cn, 0 if he is not out
static int out(int cn) {
    struct lordout *lo = get_data(cn, DRD_LORDOUT, sizeof(struct lordout));

    if (!lo || !lo->cn || !ch[lo->cn].flags || ch[lo->cn].serial != lo->serial || (ch[lo->cn].flags & CF_DEAD)) return 0;
    return lo->cn;
}

static int still_there(int cn, int ID) {
    return cn > 0 && cn < MAXCHARS && ch[cn].flags && charID(cn) == ID && !(ch[cn].flags & CF_DEAD) && ch[cn].x;
}

// Put him on a free tile near the player from which he can walk to him.
static int appear(int cn, int co) {
    int n, x, y, dx, dy, m;

    if (ch[cn].x) remove_char(cn);
    ch[cn].action = ch[cn].step = ch[cn].duration = 0;

    for (n = 0; n < 60; n++) {
        dx = RANDOM(LORD_FAR * 2 + 1) - LORD_FAR;
        dy = RANDOM(LORD_FAR * 2 + 1) - LORD_FAR;
        if (abs(dx) < LORD_NEAR && abs(dy) < LORD_NEAR) continue;
        x = ch[co].x + dx;
        y = ch[co].y + dy;
        if (x < 2 || x > MAXMAP - 3 || y < 2 || y > MAXMAP - 3) continue;
        m = x + y * MAXMAP;
        if ((map[m].flags & (MF_MOVEBLOCK | MF_TMOVEBLOCK)) || map[m].ch) continue;
        if (pathfinder(x, y, ch[co].x, ch[co].y, 1, NULL, 200) == -1) continue;
        if (drop_char(cn, x, y, 1)) break;
    }
    if (!ch[cn].x && !drop_char_extended_nostep(cn, ch[co].x, ch[co].y, LORD_FAR)) return 0;

    create_mist(ch[cn].x, ch[cn].y);
    sound_area(ch[cn].x, ch[cn].y, 1);
    fight_driver_set_home(cn, ch[cn].x, ch[cn].y);

    return 1;
}

static void come(int cn, int ID, int unused1, int unused2, int unused3) {
    static const char *names[] = {"Earth Demon Lord", "Fire Demon Lord", "Ice Demon Lord", "Hell Demon Lord"};
    struct lord_ppd *ppd;
    struct lordout *lo;
    struct lord_data *dat;
    char name[40];
    int co;

    if (!still_there(cn, ID) || !(ppd = owed(cn)) || out(cn)) return;
    if (!(lo = set_data(cn, DRD_LORDOUT, sizeof(struct lordout)))) return;

    snprintf(name, sizeof(name), "penter%d", ppd->level - PENTER_LEVEL);
    if (!lookup_char(name)) return; // no demons of that level here
    if (!(co = create_char(name, 0))) return;

    ch[co].driver = CDR_MISSIONLORD;
    ch[co].arg = NULL;
    ch[co].group = LORD_GROUP;
    ch[co].class = 0; // he is no demon of a mission, and no first kill
    ch[co].flags &= ~CF_RESPAWN;
    ch[co].flags |= CF_NONOTIFY;
    snprintf(ch[co].name, sizeof(ch[co].name), "%s", names[element()]);
    snprintf(ch[co].description, sizeof(ch[co].description), "A lord of the demons. He has come for %s.", ch[cn].name);

    if (!(dat = set_data(co, DRD_LORDDRIVER, sizeof(struct lord_data))) || !appear(co, cn)) {
        destroy_char(co);
        return;
    }
    lordbody_add(co);
    ch[co].tmpx = ch[co].x;
    ch[co].tmpy = ch[co].y;
    ch[co].dir = DX_RIGHTDOWN;

    dat->dense = pents_dense_here();
    if (dat->dense) demonkind_make(co, DEMONKIND_LORD); // no armor, and weapons count in full
    else update_char(co);
    ch[co].value[1][V_HP] += mission_lord_health(ch[co].value[0][V_HP], ppd->count, dat->dense) - ch[co].value[0][V_HP];
    update_char(co);
    ch[co].hp = ch[co].value[0][V_HP] * POWERSCALE;
    ch[co].mana = ch[co].endurance = 0; // see missionlord_driver()

    dat->cn = cn;
    dat->ID = ID;
    dat->count = ppd->count;
    dat->points = ppd->points;
    dat->came = dat->seen = dat->struck = ticker;
    dat->next = ticker + LORD_FIRST;
    fight_driver_set_dist(co, 0, 0, 0);

    lo->cn = co;
    lo->serial = ch[co].serial;

    log_char(cn, LOG_SYSTEM, 0, "\260c3A lord of the demons has come for you!%s", lord_attacks ? " Leave the ground he marks before he strikes." : "");
    tel("lord", "what=came dense=%d id=%d lvl=%d demon=%d count=%d hp=%d", dat->dense, ch[cn].ID, ch[cn].level, ch[co].level, dat->count, ch[co].value[0][V_HP]);
}

static void call(int cn) {
    struct lordout *lo;

    if (out(cn) || !(lo = set_data(cn, DRD_LORDOUT, sizeof(struct lordout)))) return;
    if (lo->coming > ticker) return;

    lo->coming = ticker + LORD_COMES;
    log_char(cn, LOG_SYSTEM, 0, "\260c3The ground trembles. A lord of the demons has noticed the slaughter.");
    set_timer(ticker + LORD_COMES, come, cn, charID(cn), 0, 0, 0);
}

void missionlord_owe(int cn, const struct mission *m) {
    struct lord_ppd *ppd;

    if (m->type != MISSION_DEMONS || !(ppd = set_data(cn, DRD_LORD_PPD, sizeof(struct lord_ppd)))) return;

    if (out(cn)) return; // he has one to deal with
    if (ppd->count * ppd->level < m->count * m->level) { // one at a time, the greater one
        ppd->count = m->count;
        ppd->level = m->level;
        ppd->points = m->points;
    }
    if (ppd->level == m->level) call(cn);
}

void missionlord_again(int cn, int level) {
    struct lord_ppd *ppd = owed(cn);

    if (ppd && ppd->level == level) call(cn);
}

void missionlord_won(int cn) {
    struct lord_ppd *ppd = owed(cn);
    int co;

    if (!ppd || !(co = out(cn))) return;

    log_char(cn, LOG_SYSTEM, 0, "The demon lord has what he came for.");
    tel("lord", "what=won id=%d lvl=%d demon=%d count=%d hp=%d", ch[cn].ID, ch[cn].level, ch[co].level, ppd->count, ch[co].hp / POWERSCALE);
    ppd->count = 0;
}

int missionlord_looter(int cn, int co) {
    struct lord_data *dat = get_data(cn, DRD_LORDDRIVER, sizeof(struct lord_data));

    return dat && dat->slain && still_there(dat->cn, dat->ID) ? dat->cn : co;
}

// ---- his marked attacks ----

static int wall(int x, int y) {
    if (x < 1 || x > MAXMAP - 2 || y < 1 || y > MAXMAP - 2) return 1;
    if ((map[x + y * MAXMAP].flags & (MF_FIRETHRU | MF_TMOVEBLOCK)) == MF_FIRETHRU) return 0; // lava: spells fly over it (effect.c fire_map_block)
    return (map[x + y * MAXMAP].flags & MF_MOVEBLOCK) || ((map[x + y * MAXMAP].flags & MF_TMOVEBLOCK) && !map[x + y * MAXMAP].ch);
}

static int coords(int x1, int y1, int x2, int y2) {
    return (int)((unsigned int)x1 | (unsigned int)y1 << 8 | (unsigned int)x2 << 16 | (unsigned int)y2 << 24);
}

static struct lord_data *lord(int cn, int serial) {
    if (!ch[cn].flags || ch[cn].serial != serial || (ch[cn].flags & CF_DEAD)) return NULL;
    return get_data(cn, DRD_LORDDRIVER, sizeof(struct lord_data));
}

static void burn_tile(int cn, struct lord_data *dat, int x, int y, int str) {
    int co = map[x + y * MAXMAP].ch;

    if (!co || co == cn || !(ch[co].flags & (CF_PLAYER | CF_PLAYERLIKE)) || !can_attack(cn, co)) return;
    if (!lord_first_hit(&dat->once, ticker, co)) return; // another mark of this wave

    create_show_effect(EF_BURN, co, ticker, ticker + 8, 20, 0);
    hurt(co, fireball_damage(cn, co, str), cn, 10, 60, 85);
}

// The time of one mark is up.
static void strike(int cn, int serial, int where, int how, int marked) {
    struct lord_mark m = {.x1 = where & 255, .y1 = where >> 8 & 255, .x2 = where >> 16 & 255, .y2 = where >> 24 & 255, .radius = how & 15, .kind = how >> 4 & 15};
    struct lord_data *dat;
    unsigned char done[MAXMAP * MAXMAP / 8];
    int n, len = lord_line_length(&m), x, y, tx, ty, t, str, co;

    if (!(dat = lord(cn, serial))) return;
    if (still_there(dat->cn, dat->ID) && lord_mark_hits(&m, ch[dat->cn].x, ch[dat->cn].y) && dat->hit != marked) {
        dat->hit = marked;
        dat->hits++;
    }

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
    } else {
        str = ch[cn].value[0][V_FLASH] * LORD_POWER / 100;
        for (n = 0; n < len; n += 3) {
            lord_line_tile(&m, n, &x, &y);
            create_show_missile(EF_BALL, cn, x, y, m.x2, m.y2, min(TICKS / 2, (len - n) * 8));
        }
        sound_area((m.x1 + m.x2) / 2, (m.y1 + m.y2) / 2, 30);
    }

    bzero(done, sizeof(done));
    for (n = 0; n <= len; n++) {
        lord_line_tile(&m, n, &x, &y);
        for (ty = y - m.radius; ty <= y + m.radius; ty++) {
            for (tx = x - m.radius; tx <= x + m.radius; tx++) {
                t = tx + ty * MAXMAP;
                if (wall(tx, ty) || (done[t / 8] & (1 << (t & 7)))) continue;
                done[t / 8] |= 1 << (t & 7);
                if (!(co = map[t].ch) || co == cn) continue;
                if ((tx != x || ty != y) && !los_can_see(0, x, y, tx, ty, 5)) continue; // round a corner
                burn_tile(cn, dat, tx, ty, str);
                if (!lord(cn, serial)) return;
            }
        }
    }
}

// The hunted gets hp and mana back: nothing regenerates in a fight.
static void pay_breath(int co) {
    ch[co].hp = max(ch[co].hp, min(ch[co].value[0][V_HP] * POWERSCALE, ch[co].hp + ch[co].value[0][V_HP] * (POWERSCALE / 100) * LORD_BREATH_HP));
    ch[co].mana = max(ch[co].mana, min(ch[co].value[0][V_MANA] * POWERSCALE, ch[co].mana + ch[co].value[0][V_MANA] * (POWERSCALE / 100) * LORD_BREATH_MANA));
    set_sector(ch[co].x, ch[co].y);
}

// All marks of an attack are over. If the hunted got away from every one of
// them he gets his breath back.
static void breath(int cn, int serial, int marked, int unused1, int unused2) {
    struct lord_data *dat;
    int co;

    if (!(dat = lord(cn, serial)) || dat->hit == marked || !still_there(co = dat->cn, dat->ID)) return;

    pay_breath(co);
    if (!dat->misses++) log_char(co, LOG_SYSTEM, 0, "He strikes at empty ground, and you catch your breath.");
}

static int mark_ground(int cn, int co, struct lord_data *dat) {
    struct lord_mark m[LORD_MARKS];
    int cnt, n, last = 0;

    cnt = lord_pattern(element(), RANDOM(mission_lord_attacks(dat->count)), ch[cn].x, ch[cn].y, ch[co].x, ch[co].y, wall, m);
    if (!cnt) return 0;

    dat->marked = ticker;
    for (n = 0; n < cnt; n++) {
        set_timer(ticker + m[n].ticks, strike, cn, ch[cn].serial, coords(m[n].x1, m[n].y1, m[n].x2, m[n].y2), m[n].radius | m[n].kind << 4, dat->marked);
        last = max(last, m[n].ticks);
    }
    set_timer(ticker + last + 2, breath, cn, ch[cn].serial, dat->marked, 0, 0);
    intent_send_marks(cn, co, ch[co].x, ch[co].y, m, cnt);

    dat->over = ticker + last;
    dat->next = dat->over + LORD_PAUSE;
    turn(cn, offset2dx(ch[cn].x, ch[cn].y, ch[co].x, ch[co].y));
    do_idle(cn, last);

    return 1;
}

// ---- driver ----

static void leave(int cn, struct lord_data *dat, const char *why) {
    if (still_there(dat->cn, dat->ID)) {
        struct lord_ppd *ppd = owed(dat->cn);

        if (ppd) log_char(dat->cn, LOG_SYSTEM, 0, "The demon lord turns away. He will come again when you slay another demon of level %d.", ppd->level);
    }
    tel("lord", "what=left why=%s demon=%d count=%d hp=%d secs=%d", why, ch[cn].level, dat->count, ch[cn].hp / POWERSCALE, (ticker - dat->came) / TICKS);
    create_mist(ch[cn].x, ch[cn].y);
    remove_destroy_char(cn);
}

void missionlord_driver(int cn, int ret, int lastact) {
    struct lord_data *dat = get_data(cn, DRD_LORDDRIVER, sizeof(struct lord_data));
    struct msg *msg, *next;
    int co, sees, dist;

    for (msg = ch[cn].msg; msg; msg = next) {
        next = msg->next;
        if (msg->type == NT_GOTHIT && msg->dat1 && dat) dat->struck = ticker;
        standard_message_driver(cn, msg, 0, 0); // he turns on whoever hits him
        remove_message(cn, msg);
    }
    if (!dat) {
        remove_destroy_char(cn);
        return;
    }

    co = dat->cn;
    if (!still_there(co, dat->ID)) {
        leave(cn, dat, "gone");
        return;
    }
    if (!owed(co)) {
        leave(cn, dat, "won");
        return;
    }
    if (ticker - dat->struck > LORD_BORED) {
        leave(cn, dat, "bored");
        return;
    }

    // he has a demon's skills, but casts nothing except what he marks
    ch[cn].mana = ch[cn].endurance = 0;

    if (ticker < dat->over) { // still busy with the later waves
        do_idle(cn, dat->over - ticker);
        return;
    }

    sees = char_see_char(cn, co);
    dist = max(abs(ch[cn].x - ch[co].x), abs(ch[cn].y - ch[co].y));
    if (sees && dist <= LORD_REACH) dat->seen = ticker;
    else if (ticker - dat->seen > LORD_LOST) {
        dat->seen = ticker;
        if (!appear(cn, co)) {
            destroy_char(cn); // no room; he stays owed
            return;
        }
        do_idle(cn, TICKS / 4);
        return;
    }

    if (can_attack(cn, co)) fight_driver_add_enemy(cn, co, 1, sees);
    fight_driver_update(cn);

    if (sees && dist <= LORD_REACH && ticker >= dat->next && can_attack(cn, co)) {
        if (lord_attacks) {
            if (mark_ground(cn, co, dat)) return;
        } else { // as if he had stepped out of every attack, or a mage runs dry in a long fight
            pay_breath(co);
            dat->next = ticker + LORD_WINDUP + LORD_PAUSE;
        }
    }
    if (fight_driver_attack_visible(cn, 0)) return;
    if (fight_driver_follow_invisible(cn)) return;

    do_idle(cn, TICKS / 4);
}

// ---- his death ----

static int hunted(int cn, int victim) {
    struct lord_data *dat = get_data(victim, DRD_LORDDRIVER, sizeof(struct lord_data));

    return dat && dat->cn == cn && still_there(cn, dat->ID);
}

static void add_stones(int cn, int cnt) {
    static char *stone[] = {"alc_stone1", "alc_stone2", "alc_stone3", "alc_stone4"};
    int in, n;

    for (n = 30; n < INVENTORYSIZE && cnt; n++) {
        if (ch[cn].item[n]) continue;
        if (!(in = create_item(stone[element()]))) return;
        stone_from(in, ch[cn].level);
        ch[cn].item[n] = in;
        it[in].carried = cn;
        loot_mark(in, cn, LOOT_FIXED, 0); // promised, so in a party as many for each
        cnt--;
    }
}

// Only the one he hunted is paid, and only if the kill is his the way a
// mission's demon would be: he did most of the damage, or somebody in his
// party did whom the 10 levels allow it (killshare_mission(); it costs him a
// turn). The others get their share of the exp for the kill.
void missionlord_died(int cn, int co) {
    struct lord_data *dat = get_data(cn, DRD_LORDDRIVER, sizeof(struct lord_data));
    struct military_ppd *ppd;
    struct mission_reward r;
    char money[80] = "";
    int owner, essence, orb = 0;

    if (!dat || !co || !still_there(dat->cn, dat->ID)) return;
    owner = dat->cn;
    if (!owed(owner)) return;
    owed(owner)->count = 0;

    if (killshare_mission(cn, co, hunted) != owner || !(ppd = set_data(owner, DRD_MILITARY_PPD, sizeof(struct military_ppd)))) {
        log_char(owner, LOG_SYSTEM, 0, "The demon lord is dead, but it was not you who brought him down.");
        tel("lord", "what=lost id=%d lvl=%d demon=%d count=%d", ch[owner].ID, ch[owner].level, ch[cn].level, dat->count);
        return;
    }

    dat->slain = 1;

    mission_lord_pay(dat->count, ch[cn].level, dat->points, ppd->military_pts, ch[owner].level, ch[owner].prof[P_MERCENARY], dat->dense, &ppd->rest, &r);
    if (r.pay) {
        ch[owner].gold += r.pay;
        econ_gold(owner, ECON_MISSION, r.pay);
        stats_update(owner, 0, r.pay);
        ch[owner].flags |= CF_ITEMS;
        snprintf(money, sizeof(money), " and %.2fG", r.pay / 100.0);
    }
    log_char(owner, LOG_SYSTEM, 0, "\260c3You have slain the demon lord! That is %d experience, %d military points%s.", player_exp(owner, r.exp), r.points, money);

    add_stones(cn, mission_lord_stones(dat->count));
    essence = RANDOM(1000) < player_chance(owner, mission_lord_essence(dat->count)) && essence_drop(cn, owner, lord_essences());
    // orbs of one skill are the dungeon bosses' now, his only if 3.5's dungeons are on. One roll for the lord, with the luck of the one he hunted
    if (!new_dungeons && rare_roll(owner, RARE_SKILLORB, mission_lord_orb(dat->count, ch[cn].level, ch[owner].level), LORD_ORB_PARTS) && (orb = skillorb_drop(cn, owner)))
        log_char(owner, LOG_SYSTEM, 0, "\260c3Something glows in his remains: an %s!", it[orb].name);

    tel("lord", "what=slain id=%d lvl=%d demon=%d count=%d secs=%d exp=%d pts=%d pay=%d stones=%d essence=%d orb=%d hits=%d misses=%d party=%d",
        ch[owner].ID, ch[owner].level, ch[cn].level, dat->count, (ticker - dat->came) / TICKS, r.exp, r.points, r.pay,
        mission_lord_stones(dat->count), essence, orb ? 1 : 0, dat->hits, dat->misses, party_id(owner) ? 1 : 0);
    dlog(owner, 0, "slew the lord of a mission for %d level %d demons, %d exp, %d military pts, %d silver", dat->count, ch[cn].level, r.exp, r.points, r.pay);

    give_exp_bonus(owner, r.exp);
    ppd->normal_exp += r.exp;
    ppd->military_pts += r.points;
    army_promotion(0, owner);
}
