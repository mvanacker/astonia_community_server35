/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

int command(int cn, char *ptr);
void demonspeak(int cn, int nr, char *buf, size_t size);
int cmdcmp(char *ptr, char *cmd, int minlen);
