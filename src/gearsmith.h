/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Force weld, unbinding and the shrines of welding (Astonia 4): what players
 * see and what happens to their items. The rules are in gearrule.h, the
 * explanation is in docs/forceweld.md.
 */

#ifndef GEARSMITH_H
#define GEARSMITH_H

#include <stddef.h>

#define GEARSMITH_KEEP 30 // backpack: the item that is worked on
#define GEARSMITH_DONOR 31 // the one that is used up
#define GEARSMITH_TIME 120 // seconds to confirm

// Something cn said to the smith, as in 'Name says: "weld"'. If it is meant
// for him, does it, puts the smith's answer in reply and returns 1.
int gearsmith_hears(int cn, const char *line, char *reply, size_t size);

// cn used a shrine of welding (which one: nr). The rest goes through the
// command /weld, as a shrine has no ears. A weld uses up number nr of his
// struct shrine_ppd, or with GEARSMITH_HERE this one shrine: who has used it
// is written down in the item, and every other one still works for him.
#define GEARSMITH_HERE 90 // free in 3.5
void gearsmith_shrine(int cn, int in, int nr);
int gearsmith_shrine_used(int in, int cID); // has character cID welded at this one?
void gearsmith_command(int cn, const char *args);
int gearsmith_unbind(int cn, const char *args); // 0: no such command, there are no crafts

// cn used a shrine of enhancement: 1 if it helped an orb
int gearsmith_orb_shrine(int cn, int depth);
int gearsmith_orb_add(int cn, int depth, int add); // the same with any strength: to the orb on the cursor or the first in the backpack, 0: he has none

#endif
