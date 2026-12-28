/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Which mirror (copy) of an area a character goes to.
 */

#ifndef MIRROR_H
#define MIRROR_H

#define MIRROR_DEFAULT 1 // mirror for new characters and when none is known

int mirror_choose(int wanted, const int *running, const int *players, int maxmirror, int cap);

#endif
