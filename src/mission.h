/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The rules of the governor's missions and of the army ranks: plain numbers
 * in, plain numbers out, no world state (tests/unit/mission_test.c). The
 * talking is in military.c, the counting of kills in death.c.
 *
 * There is no daily limit, so everything is paid strictly per demon: two
 * missions of 100 pay exactly what one of 200 pays, and a mission ended
 * early pays for what was done. Fractions that don't make a whole military
 * point or silver piece are kept for the next mission, never rounded away.
 */

#ifndef MISSION_H
#define MISSION_H

// ---- everything to tune ----
#define MISSION_LENGTHS {50, 100, 200, 400} // demons a player can ask for
#define MISSION_LENGTH_CNT 4
#define MISSION_BELOW 10 // demons at most this far below the character (kill exp ends there too)
#define MISSION_ABOVE 10 // and at most this far above
#define MISSION_MIN_LEVEL 7 // the weakest demons in the pentagram areas
#define MISSION_MAX_LEVEL 102 // the strongest
#define MISSION_EXP_PERCENT 100 // exp per demon, percent of its level
#define MISSION_POINTS 8 // military points per 100 demons (3.5: 7 to 13 per 75 to 200 demons)
#define MISSION_PAY_BASE 75 // Mercenary: (demon level + this) * skill / 30 silver per demon
#define MISSION_PAY_DIV 30 //   (3.5: level / 5 per demon + 2000 per mission, times skill / 6)

#define ARMY_RANKS 46 // ranks with a name, rank n takes n^3 points: 97,336 for the last
#define ARMY_RANK_RULES 24 // Warlord: ranks above it are a title, no rule counts them

struct mission {
    int count; // demons to slay, 0: no mission
    int done; // demons slain
    int level; // only demons of exactly this level count
    int points; // military points per 100 demons, as agreed when he took it
    int started; // realtime he took it, 0: unknown
};

struct mission_reward {
    int exp, points, pay; // pay in silver
};

extern const int mission_length[MISSION_LENGTH_CNT];

int mission_low(int level); // demon levels a character of this level may ask for
int mission_high(int level);
int mission_clamp(int demon, int level);
int mission_difficulty(int nr, int level); // 3.5's words, 0 very easy to 6 insane, as a demon level
int mission_valid_length(int count);
int mission_kill(struct mission *m, int demon); // 1 if a demon of this level counted
int mission_solved(const struct mission *m);
void mission_pay(const struct mission *m, int mercenary, int *points_rest, int *pay_rest, struct mission_reward *r);
int mission_words(char word[][256], int cnt, int *count, int *level);

int army_rank_for(int points);

#endif
