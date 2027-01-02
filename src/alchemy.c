/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

#include "server.h"
#include "log.h"
#include "notify.h"
#include "direction.h"
#include "do.h"
#include "path.h"
#include "error.h"
#include "drdata.h"
#include "see.h"
#include "death.h"
#include "talk.h"
#include "effect.h"
#include "database.h"
#include "map.h"
#include "create.h"
#include "container.h"
#include "drvlib.h"
#include "tool.h"
#include "spell.h"
#include "effect.h"
#include "light.h"
#include "date.h"
#include "los.h"
#include "skill.h"
#include "item_id.h"
#include "libload.h"
#include "task.h"
#include "consistency.h"
#include "flower_ppd.h"
#include "prof.h"
#include "potionrule.h"
#include "craft.h"

// library helper functions needed for init
int ch_driver(int nr, int cn, int ret, int lastact); // character driver (decides next action)
int it_driver(int nr, int in, int cn); // item driver (special cases for use)
int ch_died_driver(int nr, int cn, int co); // called when a character dies
int ch_respawn_driver(int nr, int cn); // called when an NPC is about to respawn

// EXPORTED - character/item driver
int driver(int type, int nr, int obj, int ret, int lastact) {
    switch (type) {
    case CDT_DRIVER:
        return ch_driver(nr, obj, ret, lastact);
    case CDT_ITEM:
        return it_driver(nr, obj, ret);
    case CDT_DEAD:
        return ch_died_driver(nr, obj, ret);
    case CDT_RESPAWN:
        return ch_respawn_driver(nr, obj);
    default:
        return 0;
    }
}

// The rules of mixing are in potionrule.c, what comes out of an old flask
// must stay what it was (tests/unit/craftrule_test.c).
static int mixer(int cn, int in) {
    unsigned char n[POTION_TYPES];
    struct potion_sky sky;
    struct potion p;
    int type;

    memcpy(n, it[in].drdata + 10, sizeof(n));
    for (type = 1; type < POTION_TYPES; type++) {
        if (n[type]) log_char(cn, LOG_SYSTEM, 0, "Contains %d parts %s.", n[type], potion_ingredient[type]);
    }

    craft_sky(cn, &sky);
    if (!potion_mix(n, &sky, &p)) return 0;
    log_char(cn, LOG_SYSTEM, 0, "Final Power: %d, Duration: %d minutes.", p.power, p.duration);

    potion_fill(it + in, &p);
    craft_tried(cn, potion_find(n));

    return 1;
}

int mixer_use(int cn, int in) {
    int fre, in2, endtime, duration;

    if (!check_requirements(cn, in)) {
        log_char(cn, LOG_SYSTEM, 0, "You do not meet the requirements needed to use this potion.");
        return 0;
    }

    if (!(fre = may_add_spell(cn, IDR_POTION_SP))) {
        log_char(cn, LOG_SYSTEM, 0, "Another potion is still active.");
        return 0;
    }

    in2 = create_item("potion_spell");
    if (!in2) return 0;

    it[in2].mod_index[0] = it[in].mod_index[0];
    it[in2].mod_value[0] = it[in].mod_value[0];
    it[in2].mod_index[1] = it[in].mod_index[1];
    it[in2].mod_value[1] = it[in].mod_value[1];
    it[in2].mod_index[2] = it[in].mod_index[2];
    it[in2].mod_value[2] = it[in].mod_value[2];
    it[in2].driver = IDR_POTION_SP;

    duration = it[in].drdata[3] * 60 * TICKS;

    endtime = ticker + duration;

    *(int *)(it[in2].drdata) = endtime;
    *(int *)(it[in2].drdata + 4) = ticker;

    it[in2].carried = cn;

    ch[cn].item[fre] = in2;

    create_spell_timer(cn, in2, fre);

    update_char(cn);

    return 1;
}

void flask_driver(int in, int cn) {
    int in2;
    int size;
    int used;
    int type;
    int shaken;

    if (!cn) return; // always make sure its not an automatic call if you don't handle it
    if (!it[in].carried) return;

    size = it[in].drdata[0];
    used = it[in].drdata[1];
    shaken = it[in].drdata[2];
    // duration = drdata 3

    if (shaken && ch[cn].citem) {
        log_char(cn, LOG_SYSTEM, 0, "This potion is finished. You cannot add more ingredients.");
        return;
    }

    if (!(in2 = ch[cn].citem)) {
        if (shaken) { // potion is ready
            if (!mixer_use(cn, in)) return;
            potion_empty(it + in);
            ch[cn].flags |= CF_ITEMS;
            return;
        }
        if (it[in].drdata[1] == 0) { // shaking empty potion
            log_char(cn, LOG_SYSTEM, 0, "You shake the empty bottle, but nothing happens.");
            return;
        }

        if (mixer(cn, in)) {
            log_char(cn, LOG_SYSTEM, 0, "You shake the bottle and create a magical potion.");
        } else {
            log_char(cn, LOG_SYSTEM, 0, "You shake the bottle and create a stinking liquid which you throw away.");
            potion_empty(it + in);
        }

        ch[cn].flags |= CF_ITEMS;

        return;
    }

    type = it[in2].drdata[0];

    if (it[in2].ID != IID_ALCHEMY_INGREDIENT) {
        log_char(cn, LOG_SYSTEM, 0, "That's not an ingredient you can use in a flask.");
        return;
    }

    if (used >= (size * 3)) {
        log_char(cn, LOG_SYSTEM, 0, "The Flask is full.");
        return;
    }

    strcpy(it[in].name, "Unfinished Potion");
    switch (size) {
    case 1:
        it[in].sprite = 50204 + used;
        strcpy(it[in].description, "A small flask containing some strange liquid.");
        break;
    case 2:
        it[in].sprite = 50207 + used;
        strcpy(it[in].description, "A flask containing some strange liquid.");
        break;
    case 3:
        it[in].sprite = 50243 + used;
        strcpy(it[in].description, "A big flask containing some strange liquid.");
        break;
    default:
        elog("uhga ugha (%s)", it[in].name);
        break;
    }

    it[in].drdata[1]++;

    if (type < 1 || type > 29) {
        elog("duda duda (%s)", it[in2].name);
        log_char(cn, LOG_SYSTEM, 0, "BUG # 231...");
        return;
    }
    it[in].drdata[type + 10]++;

    log_char(cn, LOG_SYSTEM, 0, "You put %s into the flask.", it[in2].name);

    if (ch[cn].flags & CF_PLAYER) dlog(cn, in2, "alchemy: put into flask");

    ch[cn].citem = 0;
    ch[cn].flags |= CF_ITEMS;

    destroy_item(in2);
}

void flower_driver(int in, int cn) {
    int ID, n, old_n = 0, old_val = 0, in2, ripetime, minlevel;
    struct flower_ppd *ppd;

    switch (it[in].drdata[0]) {
    case 8:
        minlevel = 1;
        break;
    case 9:
        minlevel = 1;
        break;
    case 10:
        minlevel = 3;
        break;
    case 11:
        minlevel = 9;
        break;
    case 12:
        minlevel = 11;
        break;
    case 13:
        minlevel = 14;
        break;
    case 14:
        minlevel = 17;
        break;
    case 15:
        minlevel = 21;
        break;
    case 16:
        minlevel = 24;
        break;

    default:
        minlevel = 0;
        break;
    }

    if (!cn) {
        it[in].min_level = minlevel;
        return;
    }

    if (ch[cn].level < minlevel) {
        log_char(cn, LOG_SYSTEM, 0, "This mushroom has a minimum level of %d. Sorry.", minlevel);
        return;
    }

    if (ch[cn].citem) {
        log_char(cn, LOG_SYSTEM, 0, "Please empty your hand (mouse cursor) first.");
        return;
    }

    ppd = set_data(cn, DRD_FLOWER_PPD, sizeof(struct flower_ppd));
    if (!ppd) return; // oops...

    ID = (int)it[in].x + ((int)(it[in].y) << 8) + (areaID << 16);

    for (n = 0; n < MAXFLOWER; n++) {
        if (ppd->ID[n] == ID) break;
        if (realtime - ppd->last_used[n] > old_val) {
            old_val = realtime - ppd->last_used[n];
            old_n = n;
        }
    }

    ripetime = 60 * 60 * 24;

    if (n == MAXFLOWER) n = old_n;
    else if (realtime - ppd->last_used[n] < ripetime) {
        log_char(cn, LOG_SYSTEM, 0, "It's not ripe yet.");
        return;
    }

    ppd->ID[n] = ID;
    ppd->last_used[n] = realtime;

    switch (it[in].drdata[0]) {
    case 1:
        in2 = create_item("alc_flower1");
        break;
    case 2:
        in2 = create_item("alc_flower2");
        break;
    case 3:
        in2 = create_item("alc_flower3");
        break;
    case 4:
        in2 = create_item("alc_flower4");
        break;
    case 5:
        in2 = create_item("alc_flower5");
        break;
    case 6:
        in2 = create_item("alc_flower6");
        break;
    case 7:
        in2 = create_item("alc_flower7");
        break;
    case 8:
        in2 = create_item("alc_mushroom1");
        break;
    case 9:
        in2 = create_item("alc_mushroom2");
        break;
    case 10:
        in2 = create_item("alc_mushroom3");
        break;
    case 11:
        in2 = create_item("alc_mushroom4");
        break;
    case 12:
        in2 = create_item("alc_mushroom5");
        break;
    case 13:
        in2 = create_item("alc_mushroom6");
        break;
    case 14:
        in2 = create_item("alc_mushroom7");
        break;
    case 15:
        in2 = create_item("alc_mushroom8");
        break;
    case 16:
        in2 = create_item("alc_mushroom9");
        break;
    case 17:
        in2 = create_item("alc_berry1");
        break;
    case 18:
        in2 = create_item("alc_berry2");
        break;
    case 19:
        in2 = create_item("alc_berry3");
        break;
    case 20:
        in2 = create_item("alc_berry4");
        break;

    default:
        log_char(cn, LOG_SYSTEM, 0, "Bug # 4111");
        return;
    }

    if (ch[cn].flags & CF_PLAYER) dlog(cn, in2, "alchemy: picked");

    ch[cn].citem = in2;
    ch[cn].flags |= CF_ITEMS;
    it[in2].carried = cn;
}

int ch_driver(int nr, int cn, int ret, int lastact) {
    switch (nr) {
    default:
        return 0;
    }
}

int it_driver(int nr, int in, int cn) {
    switch (nr) {
    case IDR_FLASK:
        flask_driver(in, cn);
        return 1;
    case IDR_FLOWER:
        flower_driver(in, cn);
        return 1;

    default:
        return 0;
    }
}

int ch_died_driver(int nr, int cn, int co) {
    switch (nr) {
    default:
        return 0;
    }
}
int ch_respawn_driver(int nr, int cn) {
    switch (nr) {
    default:
        return 0;
    }
}
