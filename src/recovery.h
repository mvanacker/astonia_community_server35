/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Item recovery (Astonia 4): what a player destroyed in the last 30 days can
 * be taken back once every 30 days. See docs/recovery.md.
 */

#ifndef RECOVERY_H
#define RECOVERY_H

// client -> server, the first byte of EXT_CL_RECOVERY
#define RECOVERY_CL_LIST 0 // what can be taken back?
#define RECOVERY_CL_TAKE 1 // take these back
#define RECOVERY_CL_LOOK 2 // describe one

// server -> client, the first byte of EXT_SV_RECOVERY
#define RECOVERY_SV_LIST 0
#define RECOVERY_SV_RESULT 1

// Player cn is about to destroy item in, for which they got paid silver.
// Call before destroy_item(). Returns 1 if it is kept for recovery.
int recovery_store(int cn, int in, int paid);

// The chat command /recover, args is the text behind it
void recovery_command(int cn, const char *args);

// Handle an EXT_CL_RECOVERY payload from player nr
void recovery_receive(int nr, const unsigned char *data, int len);

#endif
