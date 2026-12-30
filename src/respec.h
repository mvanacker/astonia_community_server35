/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Cheap respec: an NPC lowers a skill or attribute by one and gives back all
 * the experience it cost, for a small gold fee (a gold sink).
 */

#ifndef RESPEC_H
#define RESPEC_H

#include <stddef.h>

#define RESPEC_FEE_PER_LEVEL 20 // silver per character level

int respec_fee(int level);
int respec_find_value(const char *name);
int respec_suggest(int cn, int *v, int count);
int respec_unlearn(int cn, const char *line, char *reply, size_t size);

#endif
