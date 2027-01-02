/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * A quiet place for tests. The smoke test plays in areas full of monsters that
 * walk about, stand in the way and run at whoever they see, so what it checks
 * went wrong now and then for reasons of their own. On a test server (config
 * test_server, env AS35_TEST_SERVER) a god can empty the area he is in, call
 * whom a check needs onto a certain tile, and let them stand still. All of it
 * is for this area until the server restarts. On any other server the command
 * /quiet doesn't exist. docs/quiet.md has the words.
 */

#ifndef QUIET_H
#define QUIET_H

extern int quiet_allowed; // this is a test server; server.c sets it from the config
extern int quiet_on; // no monster comes back or is called by itself
extern int quiet_hits; // every blow of a player hits

int quiet_command(int cn, const char *ptr); // what stands behind /quiet; 0: there is no such command here
int quiet_holds(int cn); // does this monster stand still?

#endif
