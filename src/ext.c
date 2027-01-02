/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Astonia 4 protocol extension, see ext.h.
 */

#include <string.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "io.h"
#include "log.h"
#include "ext.h"
#include "hitchance.h"
#include "itemimpact.h"
#include "looting.h"
#include "dialogue.h"
#include "recovery.h"
#include "armory.h"
#include "market.h"
#include "classpick.h"
#include "demonkind.h"
#include "questtrack.h"
#include "craft.h"
#include "options.h"
#include "stash.h"
#include "trade.h"

int ext_send(int nr, int sub, const void *data, int len) {
    static char buf[4 + 65535];

    if (nr < 1 || nr >= MAXPLAYER || !player[nr]) return 0;
    if (player[nr]->client_version < EXT_PROTOCOL) return 0;
    if (len < 0 || len > 65535) {
        elog("ext_send(): sub-code %d with bad length %d", sub, len);
        return 0;
    }

    buf[0] = SV_EXT;
    buf[1] = (char)sub;
    buf[2] = (char)(len & 255);
    buf[3] = (char)(len >> 8);
    if (len) memcpy(buf + 4, data, len);
    psend(nr, buf, len + 4);

    return 1;
}

void ext_receive(int nr, int sub, const unsigned char *data, int len) {
    switch (sub) {
    case EXT_CL_HITCHANCE:
        hitchance_receive(nr, data, len);
        break;
    case EXT_CL_ITEMIMPACT:
        itemimpact_request(nr, data, len);
        break;
    case EXT_CL_LOOT:
        loot_receive(nr, data, len);
        break;
    case EXT_CL_DIALOG:
        dialogue_receive(nr, data, len);
        break;
    case EXT_CL_RECOVERY:
        recovery_receive(nr, data, len);
        break;
    case EXT_CL_ARMORY:
        if (nr > 0 && nr < MAXPLAYER && player[nr] && player[nr]->cn > 0 && player[nr]->cn < MAXCHARS) armory_receive(player[nr]->cn, data, len);
        break;
    case EXT_CL_MARKET:
        if (nr > 0 && nr < MAXPLAYER && player[nr] && player[nr]->cn > 0 && player[nr]->cn < MAXCHARS) market_receive(player[nr]->cn, data, len);
        break;
    case EXT_CL_CLASS:
        classchoice_receive(nr, data, len);
        break;
    case EXT_CL_QUESTS:
        questtrack_receive(nr, data, len);
        break;
    case EXT_CL_CRAFT:
        craft_receive(nr, data, len);
        break;
    case EXT_CL_TRADE:
        trade_receive(nr, data, len);
        break;
    case EXT_CL_KINDS:
        demonkind_knows(nr, data, len);
        break;
    case EXT_CL_OPTIONS:
        options_receive(nr, data, len);
        break;
    case EXT_CL_STASH:
        if (nr > 0 && nr < MAXPLAYER && player[nr] && player[nr]->cn > 0 && player[nr]->cn < MAXCHARS) stash_receive(player[nr]->cn, data, len);
        break;
    default:
        break; // unknown sub-code: ignore, a newer client may know more than we do
    }
}
