/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * What an open quest asks for right now: one line of text, a count if there is
 * one, and where. Worked out from the state of the quest's own NPCs and from what
 * the player carries (dialogue_table.c) whenever it is asked for; nothing is kept.
 * docs/questlog.md has the rules, src/questtrack.c sends it.
 */

#ifndef QUESTSTEP_H
#define QUESTSTEP_H

#define QPLACES 4

#define QP_ENTRY 1 // the way in, for the map only: the guide leads to what is behind it

struct qplace {
    int area, x, y;
    int radius; // 0: this very spot, else somewhere in this many tiles around it
    int bit; // 0: always, else only while this piece (1 << bit - 1, qstep_pieces()) is missing
    int flags; // QP_
    int person; // driver: stands for an NPC of people[]
    char *mark; // what has to be there in the zone files, for tools/quests/places.py
};

struct qstep {
    int qnr;
    // when: everything that isn't 0 has to be true
    int ready; // the giver has something to take or to hear
    int driver, from, to; // state of this NPC
    int item, noitem; // item IDs carried, or not
    int area; // the player is in it
    int holy; // carries a holy weapon of at least this strength
    int count; // show how many there are of how many
    char *text;
    struct qplace place[QPLACES];
};

struct qperson {
    int driver;
    char *name;
    int area, x, y;
    char *mark;
};

// What the player has to know now.
struct qobjective {
    int qnr;
    int ready; // can be handed in, or told to the giver
    int have, need; // need 0: no count, or no end to it if have isn't 0
    char *text;
    int places;
    struct qplace place[QPLACES]; // persons already looked up
};

// Fills o for an open quest. 0 if the quest isn't open or has no steps.
int qstep_now(int cn, int qnr, struct qobjective *o);

// The pieces of a quest that asks for several things: what has been handed in, or also what is carried.
int qstep_pieces(int cn, int qnr, int carried);

// For the tests: the tables. 0 after the last one.
const struct qstep *qstep_row(int nr);
const struct qperson *qstep_person(int nr);

#endif
