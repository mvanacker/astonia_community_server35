/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

int char_can_flee(int cn);
void add_enemy(int cn, int cc);

// Monster cn will hit the ground at these marks (lordattack.h). Until then a player who stands on one of them
// can always walk, however many monsters strike him: every marked attack can be avoided. If a player strikes him as well, nothing changes.
struct lord_mark;
void escape_marks(int cn, const struct lord_mark *m, int cnt);
int escape_marked(int x, int y); // will such a mark hit this tile?
