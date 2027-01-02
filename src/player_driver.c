/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "notify.h"
#include "do.h"
#include "act.h"
#include "drvlib.h"
#include "error.h"
#include "tool.h"
#include "log.h"
#include "telemetry.h"
#include "drdata.h"
#include "player_driver.h"
#include "date.h"
#include "talk.h"
#include "item_id.h"
#include "area.h"
#include "create.h"
#include "skill.h"
#include "cameron.h"
#include "database.h"
#include "lostcon.h"
#include "path.h"
#include "questlog.h"
#include "classfight.h"
#include "starter.h"
#include "hints.h"
#include "macro.h"
#include "pulse.h"

static void wake(int nr);

static void insert_queue(int nr, int ac, int ac1, int ac2) {
    int n;

    wake(nr);

    for (n = 0; n < 15; n++) {
        if (!player[nr]->queue[n].action) break; // we're done
    }
    // new orders get inserted automatically into last slot

    player[nr]->queue[n].action = ac;
    player[nr]->queue[n].act1 = ac1;
    player[nr]->queue[n].act2 = ac2;
}

// A new order should not wait for the rest of an idle action (do_idle(cn, 4)
// below): end the idle on the next tick. act1 becomes the ticks actually
// idled, because idle regeneration pays act1 ticks' worth when it ends.
static void wake(int nr) {
    int cn = player[nr]->cn;

    if (cn && ch[cn].action == AC_IDLE && ch[cn].step + 1 < ch[cn].duration) {
        ch[cn].duration = ch[cn].step + 1;
        ch[cn].act1 = ch[cn].duration;
    }
}

void player_driver_stop(int nr, int nofight) {
    if (!player[nr]) return;
    bzero(player[nr]->queue, sizeof(player[nr]->queue));
    player[nr]->action = PAC_IDLE;
    player[nr]->next_fightback_cn = 0;
    player[nr]->next_fightback_ticker = 0;
    if (nofight) player[nr]->nofight_timer = ticker;
}

void player_driver_halt(int nr) {
    if (!player[nr]) return;
    player[nr]->action = PAC_IDLE;
    player[nr]->next_fightback_cn = 0;
    player[nr]->next_fightback_ticker = 0;
}

void player_driver_move(int nr, int x, int y) {
    wake(nr);
    player[nr]->tel_move_tick = ticker;
    player[nr]->action = PAC_MOVE;
    player[nr]->act1 = x;
    player[nr]->act2 = y;
}

void player_driver_take(int nr, int in) {
    wake(nr);
    player[nr]->action = PAC_TAKE;
    player[nr]->act1 = in;
    player[nr]->act2 = it[in].serial;
}
void player_driver_drop(int nr, int x, int y) {
    wake(nr);
    player[nr]->action = PAC_DROP;
    player[nr]->act1 = x;
    player[nr]->act2 = y;
}
void player_driver_use(int nr, int in) {
    wake(nr);
    player[nr]->action = PAC_USE;
    player[nr]->act1 = in;
    player[nr]->act2 = it[in].serial;
}
void player_driver_teleport(int nr, int tel) {
    wake(nr);
    player[nr]->action = PAC_TELEPORT;
    player[nr]->act1 = tel;
}
void player_driver_kill(int nr, int co) {
    wake(nr);
    player[nr]->action = PAC_KILL;
    player[nr]->act1 = co;
    player[nr]->act2 = ch[co].serial;
    player[nr]->isautoaction = 0;
}
void player_driver_give(int nr, int co) {
    wake(nr);
    player[nr]->action = PAC_GIVE;
    player[nr]->act1 = co;
    player[nr]->act2 = ch[co].serial;
}
void player_driver_charspell(int nr, int spell, int co) {
    insert_queue(nr, spell, co, ch[co].serial);
}
void player_driver_mapspell(int nr, int spell, int x, int y) {
    insert_queue(nr, spell, x, y);
}
void player_driver_selfspell(int nr, int spell) {
    insert_queue(nr, spell, 0, 0);
}

static int error_state(void) {
    switch (error) {
    case ERR_ALREADY_WORKING:
        return 0;
    case ERR_UNCONCIOUS:
        return 0;
    default:
        return 2;
    }
}

static int error_state_mana(void) {
    switch (error) {
    case ERR_ALREADY_WORKING:
        return 0;
    case ERR_UNCONCIOUS:
        return 0;
    case ERR_MANA_LOW:
        return 0;
    default:
        return 2;
    }
}

static int check_high_prio_task(int cn, int ac, int ac1, int ac2) {
    switch (ac) {
    case PAC_BLESS:
        if (do_bless(cn, ac1)) return 1;
        else return error_state_mana();
    case PAC_HEAL:
        if (do_heal(cn, ac1)) return 1;
        else return error_state();
    case PAC_MAGICSHIELD:
        if (do_magicshield(cn)) return 1;
        else return error_state();
    }
    return 0;
}

static int check_med_prio_task(int cn, int ac, int ac1, int ac2) {
    switch (ac) {
    case PAC_FREEZE:
        if (do_freeze(cn)) return 1;
        else return error_state();
    case PAC_FLASH:
        if (do_flash(cn)) return 1;
        else return error_state();
    case PAC_WARCRY:
        if (do_warcry(cn)) return 1;
        else return error_state();
    case PAC_WHIRLWIND:
        if (do_whirlwind(cn)) return 1;
        else return error_state();
    case PAC_CHARGE:
        if (do_charge(cn, ac1, ac2)) return 1;
        else return error_state();
    case PAC_BANNER:
        if (do_banner(cn)) return 1;
        else return error_state();
    case PAC_PULSE:
        if (do_pulse(cn)) return 1;
        else return error_state();
    }
    return 0;
}

static int check_low_prio_task(int cn, int ac, int ac1, int ac2) {
    switch (ac) {
    case PAC_FIREBALL:
        if (do_fireball(cn, ac1, ac2)) return 1;
        else return error_state();
    case PAC_FIREBALL2:
        if (fireball_driver(cn, ac1, ac2)) return 1;
        else return error_state();
    case PAC_BALL:
        if (do_ball(cn, ac1, ac2)) return 1;
        else return error_state();
    case PAC_BALL2:
        if (ball_driver(cn, ac1, ac2)) return 1;
        else return error_state();
    case PAC_FROSTBOLT:
        if (do_frostbolt(cn, ac1, ac2)) return 1;
        else return error_state();
    }
    return 0;
}

static int run_queue(int nr, int cn) {
    int n, ret, noflash = 0;

    for (n = 0; n < 16; n++) {
        if (!player[nr]->queue[n].action) break; // done
        if ((ret = check_high_prio_task(cn, player[nr]->queue[n].action, player[nr]->queue[n].act1, player[nr]->queue[n].act2))) {
            if (n < 15) memmove(player[nr]->queue + n, player[nr]->queue + n + 1, sizeof(player[nr]->queue[0]) * (16 - n - 1));
            player[nr]->queue[15].action = PAC_IDLE;
            if (ret == 1) return 1;
        }
    }
    for (n = 0; n < 16; n++) {
        if (!player[nr]->queue[n].action) break; // done

        if (player[nr]->queue[n].action == PAC_FIREBALL2 && player[nr]->queue[n].act1 == cn) noflash = 1;
        if (noflash == 1 && player[nr]->queue[n].action == PAC_FLASH) continue;

        if ((ret = check_med_prio_task(cn, player[nr]->queue[n].action, player[nr]->queue[n].act1, player[nr]->queue[n].act2))) {
            if (n < 15) memmove(player[nr]->queue + n, player[nr]->queue + n + 1, sizeof(player[nr]->queue[0]) * (16 - n - 1));
            player[nr]->queue[15].action = PAC_IDLE;
            if (ret == 1) return 1;
        }
    }
    for (n = 0; n < 16; n++) {
        if (!player[nr]->queue[n].action) break; // done
        if ((ret = check_low_prio_task(cn, player[nr]->queue[n].action, player[nr]->queue[n].act1, player[nr]->queue[n].act2))) {
            if (n < 15) memmove(player[nr]->queue + n, player[nr]->queue + n + 1, sizeof(player[nr]->queue[0]) * (16 - n - 1));
            player[nr]->queue[15].action = PAC_IDLE;
            if (ret == 1) return 1;
        }
    }
    return 0;
}

static int player_did_use(int nr, int cn, int last_action) {
    int x, y, m;

    if (last_action != AC_USE) return 0;
    if (player[nr]->act2 == -1) return 0;

    dx2offset(ch[cn].dir, &x, &y, NULL);

    x += ch[cn].x;
    y += ch[cn].y;
    if (x < 1 || x >= MAXMAP - 1 || y < 1 || y >= MAXMAP - 1) return 1; // ugh

    m = x + y * MAXMAP;
    if (map[m].it == player[nr]->act1) return 1;

    return 0;
}

void player_driver_dig_on(int cn) {
    int nr;

    if ((nr = ch[cn].player) && player[nr]) player[nr]->act2 = -1;
}

void player_driver_dig_off(int cn) {
    int nr;

    if ((nr = ch[cn].player) && player[nr]) player[nr]->act2 = 0;
}

struct plr_attack_driver_data {
    int co, serial, x, y;
};

int plr_attack_driver(int cn, int co, int isautoaction) {
    struct plr_attack_driver_data *dat;
    int ret;

    if ((ch[cn].flags & CF_NOMOVE) && isautoaction) {
        return attack_driver_nomove(cn, co);
    }

    dat = set_data(cn, DRD_PLRATTACK, sizeof(struct plr_attack_driver_data));
    if (!dat) { return 0; } // oops...

    ret = attack_driver(cn, co);
    if (ret) {
        dat->co = co;
        dat->serial = ch[co].serial;
        dat->x = ch[co].x;
        dat->y = ch[co].y;
    } else {
        if (error == ERR_NOT_VISIBLE) {
            if (co == dat->co && (ch[co].flags) && ch[co].serial == dat->serial) {
                if (move_driver(cn, dat->x, dat->y, 0)) return 1;
            }
        }
    }
    return ret;
}

static int ignorechar_check_target(int m) {
    if (map[m].flags & MF_MOVEBLOCK) return 0;
    if (map[m].flags & MF_DOOR) return 1;
    if ((map[m].flags & MF_TMOVEBLOCK) && map[m].it) return 0;

    return 1;
}

int move_driver_ignorechar(int cn, int tx, int ty, int mindist) {
    int dir;

    dir = pathfinder(ch[cn].x, ch[cn].y, tx, ty, mindist, ignorechar_check_target, 0);

    if (dir == -1) return 0;

    return walk_or_use_driver(cn, dir);
}

static int player_move_driver(int cn, int x, int y) {
    if (ch[cn].x == x && ch[cn].y == y) return 0; // we're there. done.
    if (move_driver(cn, x, y, 0)) return 1; // we can go to the exact tile, go there.
    if (abs(ch[cn].x - x) + abs(ch[cn].y - y) < 2) return 0; // exact tile is blocked, but we're just one step away. done.
    if (move_driver(cn, x, y, 1)) return 1; // try to go close to target

    return move_driver_ignorechar(cn, x, y, 1);
}

static int player_use_driver(int cn, int in) {
    if (!(it[in].flags & IF_USE)) {
        error = ERR_NOT_USEABLE;
        return 0;
    }
    if (use_driver(cn, in, 0)) return 1;

    if (it[in].flags & IF_FRONTWALL) {
        if (!(map[it[in].x + it[in].y * MAXMAP + 1].flags & (MF_MOVEBLOCK)) && move_driver(cn, it[in].x + 1, it[in].y, 1)) return 1;
        if (!(map[it[in].x + it[in].y * MAXMAP + MAXMAP].flags & (MF_MOVEBLOCK)) && move_driver(cn, it[in].x, it[in].y + 1, 1)) return 1;
    } else if (move_driver(cn, it[in].x, it[in].y, 2)) return 1;

    return 0;
}

int player_driver_optimize_surround(int cn, int co) {
    int back, left, right, front;
    int x, y, diag;

    dx2offset(ch[cn].dir, &x, &y, &diag);
    if (diag) return 0; // facing diagonally

    front = map[(ch[cn].x + x) + (ch[cn].y + y) * MAXMAP].ch;
    back = map[(ch[cn].x - x) + (ch[cn].y - y) * MAXMAP].ch;
    if (!back) return 0; // no one in back

    left = map[(ch[cn].x + y) + (ch[cn].y + x) * MAXMAP].ch;
    right = map[(ch[cn].x - y) + (ch[cn].y - x) * MAXMAP].ch;

    if (front && !can_attack(cn, front)) front = 0;
    if (back && !can_attack(cn, back)) back = 0;
    if (left && !can_attack(cn, left)) left = 0;
    if (right && !can_attack(cn, right)) right = 0;
    if (!back) return 0; // no one in back

    // choose weakest when surrounded
    if (front && back && left && right) { // completely surrounded
        if (ch[co].hp <= ch[front].hp &&
            ch[co].hp <= ch[back].hp &&
            ch[co].hp <= ch[left].hp &&
            ch[co].hp <= ch[right].hp) return 1; // choose weakest one
        return 0;
    }

    // choose weaker one if one in front, one behind
    if (front && back && !left && !right) { // one in front, one behind
        if (ch[co].hp <= ch[front].hp &&
            ch[co].hp <= ch[back].hp) return 1; // choose weakest one
        return 0;
    }

    // choose middle one if three enemies
    if (left != co && right != co) return 0; // not the attacker on a side
    if (front && ch[front].hp < ch[co].value[0][V_HP] * POWERSCALE / 4) // finish off current enemy if he's about to die
        return 0;

    return 1;
}

void player_driver(int cn, int ret, int last_action) {
    int nr, co;
    struct msg *msg, *next;
    struct macro_ppd *macro;
    struct lostcon_ppd *lppd;

    if (!(ch[cn].flags & CF_PLAYER)) {
        charlog(cn, "not player");
        return;
    }

    nr = ch[cn].player;

    if (!player[nr]) {
        do_idle(cn, TICKS / 4);
        return;
    }

    if ((macro = set_data(cn, DRD_MACRO_PPD, sizeof(struct macro_ppd)))) macro_played(macro, realtime);
    hints_check(cn);
    area_sound(cn);
    starter_check(cn);

    lppd = set_data(cn, DRD_LOSTCON_PPD, sizeof(struct lostcon_ppd));

    // loop through our messages
    for (msg = ch[cn].msg; msg; msg = next) {
        next = msg->next;

        // did we get hit? - auto fightback
        if (msg->type == NT_GOTHIT) {

            co = msg->dat1;

            if (co && char_dist(cn, co) < 3) {
                if (player[nr]->action == PAC_KILL && ticker - player[nr]->nofight_timer > TICKS * 3) {
                    if (lppd && lppd->autoturn && player_driver_optimize_surround(cn, co)) {
                        player[nr]->action = PAC_KILL;
                        player[nr]->act1 = co;
                        player[nr]->act2 = ch[co].serial;
                        player[nr]->isautoaction = 1;
                    }
                } else if (player[nr]->action == PAC_IDLE && ticker - player[nr]->nofight_timer > TICKS * 3) {
                    player[nr]->action = PAC_KILL;
                    player[nr]->act1 = co;
                    player[nr]->act2 = ch[co].serial;
                    player[nr]->isautoaction = 1;
                } else if ((player[nr]->action != PAC_KILL || player[nr]->act1 != co || player[nr]->act2 != ch[co].serial) && ticker - player[nr]->nofight_timer > TICKS * 3) {
                    player[nr]->next_fightback_cn = co;
                    player[nr]->next_fightback_serial = ch[co].serial;
                    player[nr]->next_fightback_ticker = ticker;
                }
            }
        }

        if (msg->type == NT_NPC && msg->dat1 == NTID_TUTORIAL && msg->dat3 == cn && has_item(cn, msg->dat2 ? IID_AREA1_SKELSKULL : IID_AREA1_WOODPOTION)) hints_moment(cn, HN_GIVE);
        if (msg->type == NT_DEAD && msg->dat2 == cn) hints_moment(cn, HN_KILL);

        remove_message(cn, msg);
    }

    if (player[nr]->action == PAC_IDLE && ticker - player[nr]->next_fightback_ticker < TICKS && ticker - player[nr]->nofight_timer > TICKS * 3) {
        player[nr]->action = PAC_KILL;
        player[nr]->act1 = player[nr]->next_fightback_cn;
        player[nr]->act2 = player[nr]->next_fightback_serial;
        player[nr]->isautoaction = 1;
    }

    switch (player[nr]->action) {
    case PAC_USE:
        if (player_did_use(nr, cn, last_action)) player[nr]->action = PAC_IDLE;
        if (last_action == AC_USE && ret == 2) player[nr]->action = PAC_IDLE;
        break;
    case PAC_KILL:
        if (ch[player[nr]->act1].serial != player[nr]->act2) player[nr]->action = PAC_IDLE;
        break;
    case PAC_MOVE:
        if (last_action == AC_USE && ret == 2) player[nr]->action = PAC_IDLE;
        break;
    }

    if (ch[cn].value[0][V_BLESS] && lppd && lppd->autobless && may_add_spell(cn, IDR_BLESS) && do_bless(cn, cn)) return;
    if (ch[cn].value[0][V_PULSE] && lppd && lppd->autopulse && pulse_now(cn) && do_pulse(cn)) return;

    if (run_queue(nr, cn)) return;

    switch (player[nr]->action) {
    case PAC_IDLE:
        do_idle(cn, 4);
        return;
    case PAC_MOVE:
        if (!player_move_driver(cn, player[nr]->act1, player[nr]->act2)) {
            player[nr]->action = 0;
            do_idle(cn, 4);
        } else if (player[nr]->tel_move_tick && ch[cn].action == AC_WALK) {
            // how long the click waited for the character's previous action to end
            tel("move_wait", "id=%d ticks=%d", ch[cn].ID, ticker - player[nr]->tel_move_tick);
            player[nr]->tel_move_tick = 0;
        }
        return;
    case PAC_TAKE:
        if (!take_driver(cn, player[nr]->act1)) {
            player[nr]->action = 0;
            do_idle(cn, 4);
        }
        return;
    case PAC_DROP:
        if (!drop_driver(cn, player[nr]->act1, player[nr]->act2)) {
            player[nr]->action = 0;
            do_idle(cn, 4);
        }
        return;
    case PAC_KILL:
        if (!plr_attack_driver(cn, player[nr]->act1, player[nr]->isautoaction)) {
            player[nr]->action = 0;
            do_idle(cn, 4);
        }
        return;
    case PAC_USE:
        if (!player_use_driver(cn, player[nr]->act1)) {
            player[nr]->action = 0;
            do_idle(cn, 4);
        }
        return;

    case PAC_LOOK_MAP:
        look_map(cn, player[nr]->act1, player[nr]->act2);
        player[nr]->action = 0;
        do_idle(cn, 4);
        return;
    case PAC_GIVE:
        if (!give_driver(cn, player[nr]->act1)) {
            player[nr]->action = 0;
            do_idle(cn, 4);
        }
        return;

    case PAC_TELEPORT:
        if (!do_use(cn, ch[cn].dir, player[nr]->act1 + 1)) do_idle(cn, 4);
        player[nr]->action = 0;
        return;

    default:
        do_idle(cn, 4);
        return;
    }
}

int player_driver_get_move(int cn, int *px, int *py) {
    int nr;

    if (!(nr = ch[cn].player)) return 0;
    if (!player[nr]) return 0;
    if (player[nr]->action != PAC_MOVE) return 0;

    if (px) *px = player[nr]->act1;
    if (py) *py = player[nr]->act2;

    return 1;
}

int player_driver_fake_move(int cn, int x, int y) {
    int nr;

    if (!(nr = ch[cn].player)) return 0;
    if (!player[nr]) return 0;

    player[nr]->action = PAC_MOVE;
    player[nr]->act1 = x;
    player[nr]->act2 = y;

    return 1;
}
