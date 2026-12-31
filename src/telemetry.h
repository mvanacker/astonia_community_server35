/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Telemetry: one machine-readable log line per game event, for balance,
 * retention and bot-detection analysis. Lines look like
 *   TEL t=<unix time> a=<area> m=<mirror> ev=<event> key=value ...
 * and go to the normal server log. Event list: docs/telemetry.md.
 */

#ifndef TELEMETRY_H
#define TELEMETRY_H

void tel(const char *event, const char *format, ...) __attribute__((format(printf, 2, 3)));

void tel_login(int cn);
void tel_leave(int cn);
void tel_levelup(int cn);
void tel_death(int cn, int co, const char *kind);
void tel_death_loss(int cn, int loss);
void tel_input(int nr);
void tel_work(int usec); // one tick took so long
void tel_tick(void);

#endif
