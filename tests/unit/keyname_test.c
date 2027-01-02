/*
 * Unit test for src/keyname.h: a key from an old save gets today's name, and
 * nothing else changes.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "keyname.h"

static int failures;

static void expect(unsigned int ID, const char *was, const char *want) {
    struct item in;

    memset(&in, 0, sizeof(in));
    in.ID = ID;
    strcpy(in.name, was);
    keyname_convert(&in);
    keyname_convert(&in); // it runs at every login
    if (strcmp(in.name, want) || in.ID != ID) {
        printf("FAIL %s: got %s, want %s\n", was, in.name, want);
        failures++;
    }
}

int main(void) {
    expect(0x01000002, "Skel-Key-1", "Skeleton Crypt Key 1");
    expect(0x0100002D, "Zombie-Key-1", "Zombies' Chest Key"); // below Aston
    expect(0x01000076, "Zombie-Key-1", "Zombie's Lair Key"); // in Exkordon
    expect(0x010000CF, "Chest Key Part 2", "Caligar Palace Chest Key Part 2"); // the three share an ID
    expect(0, "Mine gateway key part", "Mine Gateway Key Part");
    expect(0, "Key", "Key"); // something else
    expect(0x01000002, "My own key", "My own key");
    expect(0x01000004, "Skel-Key-1", "Skel-Key-1");
    printf("names of keys: %d failed\n", failures);
    return failures > 0;
}
