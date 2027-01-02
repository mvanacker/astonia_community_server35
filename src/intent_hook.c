/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Enemy intent, game glue (see intent.h): called from tick_char() on the
 * first tick of every new action, sends EXT_SV_INTENT when a monster starts
 * an attack or offensive spell aimed at a player.
 */

#include "server.h"
#include "tool.h"
#include "see.h"
#include "sector.h"
#include "combat.h"
#include "balance.h"
#include "act.h"
#include "create.h"
#include "ext.h"
#include "intent.h"
#include "intent_hook.h"
#include "lordattack.h"
#include "escape.h"

#define MELEE_AVG_ROLL 10 // average of 3d6, rounded down

static int is_player_target(int cn, int co) {
    if (co < 1 || co >= MAXCHARS) return 0;
    if (!(ch[co].flags & CF_PLAYER)) return 0;
    return can_attack(cn, co);
}

// first player the attack can hurt in the square of this radius around x,y
static int find_player_near(int cn, int xc, int yc, int radius) {
    int x, y, co;

    for (y = max(1, yc - radius); y <= min(MAXMAP - 2, yc + radius); y++) {
        for (x = max(1, xc - radius); x <= min(MAXMAP - 2, xc + radius); x++) {
            co = map[x + y * MAXMAP].ch;
            if (co && co != cn && is_player_target(cn, co)) return co;
        }
    }
    return 0;
}

// expected damage of the attack on co if it lands, -1 if we don't estimate it
static int estimate_damage(int cn, int co, int kind) {
    int dam;

    switch (kind) {
    case INTENT_MELEE:
        dam = combat_hit_damage(weapon_against(cn, co), MELEE_AVG_ROLL) / ATTACK_DIV;
        dam = combat_after_armor(dam, ch[co].value[0][V_ARMOR], ATTACK_DIV, 75);
        break;
    case INTENT_SMASH:
        dam = combat_after_armor(smash_damage(cn, MELEE_AVG_ROLL), ch[co].value[0][V_ARMOR], ATTACK_DIV, 75);
        break;
    case INTENT_FIREBALL:
    case INTENT_FIRERING:
        dam = fireball_damage(cn, co, spellpower(cn, V_FIRE));
        dam = combat_after_armor(dam, ch[co].value[0][V_ARMOR], 10, 50);
        break;
    default:
        return -1;
    }
    if (ch[co].flags & CF_IMMORTAL) dam = 0;
    return dam;
}

// send to every player who can see the attacker (same sector walk as notify_area)
static void send_to_viewers(int cn, const unsigned char *buf, int len) {
    int x, y, xs, xe, ys, ye, co;

    xs = max(0, ch[cn].x - DISTMAX);
    xe = min(MAXMAP - 1, ch[cn].x + DISTMAX);
    ys = max(0, ch[cn].y - DISTMAX);
    ye = min(MAXMAP - 1, ch[cn].y + DISTMAX);

    for (y = ys; y <= ye; y += 8) {
        for (x = xs; x <= xe; x += 8) {
            for (co = getfirst_char_sector(x, y); co; co = ch[co].sec_next) {
                if (!ch[co].player || !(ch[co].flags & CF_PLAYER)) continue;
                if (ch[co].x < xs || ch[co].x > xe || ch[co].y < ys || ch[co].y > ye) continue;
                if (!char_see_char(co, cn)) continue;
                ext_send(ch[co].player, EXT_SV_INTENT, buf, len);
            }
        }
    }
}

void intent_check(int cn) {
    struct intent_msg m;
    unsigned char buf[INTENT_PAYLOAD_LEN];
    int kind, co = 0, hit = 0, len;

    kind = intent_kind(ch[cn].action);
    if (!intent_telegraphed(kind, INTENT_DANGER_DEADLY)) return; // not an attack we telegraph
    if (kind == INTENT_SMASH && !(ch[cn].flags & CF_PLAYER)) {
        struct lord_mark blow = {.x1 = ch[cn].act1 % MAXMAP, .y1 = ch[cn].act1 / MAXMAP, .x2 = ch[cn].act1 % MAXMAP, .y2 = ch[cn].act1 / MAXMAP, .radius = intent_radius(kind), .ticks = intent_ticks_left(ch[cn].duration, ch[cn].step), .kind = kind};

        escape_marks(cn, &blow, 1);
    }
    if ((ch[cn].flags & CF_PLAYER) && !INTENT_TELEGRAPH_PLAYERS) return;

    m.attacker = cn;
    m.kind = kind;
    m.ticks = intent_ticks_left(ch[cn].duration, ch[cn].step);
    if (!intent_worth_showing(m.ticks)) return;
    m.radius = intent_radius(kind);
    m.target = 0;

    switch (kind) {
    case INTENT_MELEE:
        co = ch[cn].act1;
        if (!is_player_target(cn, co)) return;
        m.target = co;
        m.x = ch[co].x;
        m.y = ch[co].y;
        hit = co;
        break;
    case INTENT_FIREBALL:
    case INTENT_LBALL:
        m.x = ch[cn].act1;
        m.y = ch[cn].act2;
        break;
    case INTENT_EARTHRAIN:
    case INTENT_EARTHMUD:
    case INTENT_SMASH:
        m.x = ch[cn].act1 % MAXMAP;
        m.y = ch[cn].act1 / MAXMAP;
        break;
    default: // around the caster
        m.x = ch[cn].x;
        m.y = ch[cn].y;
        break;
    }
    if (m.x < 1 || m.x > MAXMAP - 2 || m.y < 1 || m.y > MAXMAP - 2) return;

    if (!hit) {
        // a spell or heavy blow at a tile or an area: only if a player is in it
        co = map[m.x + m.y * MAXMAP].ch;
        if (is_player_target(cn, co) && !intent_centred_on_caster(kind)) m.target = co;
        if (!(hit = find_player_near(cn, m.x, m.y, m.radius))) return;
        if (m.target) hit = m.target;
    }

    m.danger = intent_danger(kind, estimate_damage(cn, hit, kind), ch[hit].hp + ch[hit].lifeshield);

    if (!intent_telegraphed(kind, m.danger)) return;

    len = intent_pack(buf, &m);
    send_to_viewers(cn, buf, len);
}

// The first 12 bytes tell an older client to leave the tile the hunted stands
// on, the marks behind them say the rest.
void intent_send_marks(int cn, int co, int x, int y, const struct lord_mark *m, int cnt) {
    struct intent_msg im = {.attacker = cn, .danger = INTENT_DANGER_HIGH, .radius = 1, .x = x, .y = y};
    unsigned char buf[INTENT_PAYLOAD_LEN + 1 + LORD_MARKS * LORD_MARK_LEN];
    int len;

    if (cnt < 1) return;
    escape_marks(cn, m, cnt);
    im.kind = m[0].kind;
    im.ticks = m[0].ticks;
    len = intent_pack(buf, &im);
    len += lord_pack(buf + len, m, cnt, x, y);

    send_to_viewers(cn, buf, len);
    if (ch[co].player && !char_see_char(co, cn)) ext_send(ch[co].player, EXT_SV_INTENT, buf, len);
}
