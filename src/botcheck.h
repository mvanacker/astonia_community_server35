/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Bot detection for staff review. Instead of quizzing players (the Macro
 * Daemon, kept until this proves itself), watch how they play: commands at
 * machine-regular intervals, walking the same few tiles over and over, and
 * playing for hours without a break. Suspects are logged as TEL bot_suspect
 * lines and listed by the staff command /suspects; nobody is punished
 * automatically.
 */

#ifndef BOTCHECK_H
#define BOTCHECK_H

#define BC_INTERVALS 128 // input gaps looked at
#define BC_MOVES 256 // move targets looked at

#define BC_TIMING 1 // input gaps too regular
#define BC_PATH 2 // the same few move targets again and again
#define BC_MARATHON 4 // no break for a long time

#define BC_TIMING_CV 150 // gap spread below 15% of the mean gap
#define BC_TIMING_MAX_MEAN (10 * TICKS) // only for steady play, not idling
#define BC_PATH_DISTINCT 100 // under 10% of moves to a new tile
#define BC_MARATHON_SECS (6 * 3600) // active this long
#define BC_BREAK_SECS (15 * 60) // a gap this long counts as a break
#define BC_REPORT_SECS (10 * 60) // log a suspect at most this often

void botcheck_gap_stats(const unsigned short *gap, int n, int *mean, int *cv_permille);
int botcheck_distinct_permille(const unsigned int *target, int n);
int botcheck_flags(int mean, int cv_permille, int ngaps, int distinct_permille, int nmoves, int active_secs);

void botcheck_input(int nr);
void botcheck_move(int nr, int x, int y);
void botcheck_list(int cn);

#endif
