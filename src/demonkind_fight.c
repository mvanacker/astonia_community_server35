/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * What a demon's kind does in a fight besides the ordinary drivers, see
 * docs/pentagram_quest.md: for the demons of the pentagrams (pents.c) and the
 * monsters of the random dungeons (dungeonmob.c).
 */

#include "server.h"
#include "direction.h"
#include "do.h"
#include "drvlib.h"
#include "fight.h"
#include "map.h"
#include "path.h"
#include "skill.h"
#include "spell.h"
#include "tool.h"
#include "demonkind.h"

// too strong for us: the common driver runs away (drvlib.c)
static int outclassed(int cn, int co) {
    int diff = (int)ch[co].level - (int)ch[cn].level;

    return diff > 13 && diff > (int)ch[cn].level / 4;
}

int demonkind_step_away(int cn, int co) {
    static const int turn[3] = {0, 1, 7};
    int dir, n;

    if (!(dir = offset2dx(ch[co].x, ch[co].y, ch[cn].x, ch[cn].y))) return 0;
    for (n = 0; n < 3; n++)
        if (do_walk(cn, (dir - 1 + turn[n]) % 8 + 1)) return 1;
    return 0; // in a corner
}

// Casters keep their distance: they back off for a while, then stand, so one
// can always catch them. Casting, stepping aside for a clear line, resting
// and fighting hand to hand without mana is the common driver's work.
static int caster(int cn, int co, int *backoff) {
    int dist = tile_char_dist(cn, co);

    if (dist <= CASTER_NEAR && demonkind_may_backoff(backoff, ticker) && demonkind_step_away(cn, co)) return 1;
    if (ch[cn].mana < FIREBALLCOST || dist < 2) return 0;
    if (dist > CASTER_FAR) return distance_driver(cn, co, CASTER_FAR);
    if (!may_add_spell(cn, IDR_FIRE)) return do_idle(cn, TICKS / 4); // between two fireballs

    return 0;
}

static int big(int cn, int co, int *smashed) {
    if (tile_char_dist(cn, co) > 1) return 0;
    if (*smashed && ticker - *smashed < SMASH_PAUSE) return 0;
    if (!do_smash(cn, co)) return 0;

    *smashed = ticker;
    return 1;
}

int demonkind_fight(int cn, int is_big, int *smashed, int *backoff) {
    int co;

    if (!fight_driver_nearest(cn)) return 0; // the usual case, hundreds of them stand around
    fight_driver_update(cn);
    if (!(co = fight_driver_nearest(cn)) || outclassed(cn, co)) return 0;

    if (!(is_big ? big(cn, co, smashed) : caster(cn, co, backoff))) return 0;

    // backing off and waiting for the next fireball are part of the fight, too: no regeneration for him (regen.h)
    fight_driver_chase(cn, co);
    return 1;
}
