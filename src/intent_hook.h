/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#ifndef INTENT_HOOK_H
#define INTENT_HOOK_H

// Call on the first tick of a character's new action: telegraphs it to the
// players who can see the character if it is an attack on a player.
void intent_check(int cn);

#endif
