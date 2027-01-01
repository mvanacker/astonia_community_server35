/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Clan armories (Astonia 4): members give gear to the clan, others borrow
 * it. See docs/armory.md.
 *
 * The clan's item is a row of the table clan_armory and never leaves it. The
 * borrower gets a copy that is only good as long as the row names him and the
 * number of this loan, which goes up with every loan and return. So a copy that
 * turns up twice (a crash, an old save) is worthless, and one that is lost
 * costs the clan nothing.
 */

#ifndef ARMORY_H
#define ARMORY_H

#include "armoryrule.h"

#define ARMORY_CHAT_CHANGED 1045 // message between areas: "<cID>", look at what this character borrowed

void armory_command(int cn, char *args); // /armory
void armory_receive(int cn, const unsigned char *data, int len); // EXT_CL_ARMORY
void armory_tick(void); // game thread, once a tick
void armory_db(char *opt1, char *opt2); // database thread
void armory_chat(char *text);
// database thread, called by run_batch() for a gift in a save
int armory_trx_gift(const char *gift);
int armory_trx_saved(int cID);
void armory_gift_done(const char *gift, int written);
void armory_saved(int cID);

#endif
