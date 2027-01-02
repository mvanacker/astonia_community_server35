/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The rules of the governor's missions and of the army ranks: plain numbers
 * in, plain numbers out, no world state (tests/unit/mission_test.c). The
 * talking is in military.c, the counting of kills in death.c and that of
 * silver in mine.c.
 *
 * There is no daily limit, so everything is paid strictly per demon: two
 * missions of 100 pay exactly what one of 200 pays, and a mission ended
 * early pays for what was done. Silver dug in the Mine is counted in demons:
 * so many units are worth one demon of the same level. Fractions that don't
 * make a whole one are kept for the next mission, never rounded away.
 *
 * What a demon pays in exp grows with the army rank, as in Astonia 3, whose
 * governor paid (rank + 5)^4 / 16 for a point's worth of work. He also chose
 * the demons, of level 5 x rank + 5. Here the player does, so a rank counts
 * only as far as it goes with the demons: nobody gets more for weak ones
 * than the soldier they were meant for. And nobody gets less than the
 * demon's level, whatever his rank. See docs/missions.md.
 *
 * On top of that comes the demon lord who hunts whoever finished a mission
 * against demons (missionlord.c). He pays a share of what the mission pays,
 * and the share grows with its length and with how far the demons are above
 * the player: ten short missions never beat a long one, and the hardest lord
 * somebody can still beat pays best.
 */

#ifndef MISSION_H
#define MISSION_H

// ---- everything to tune ----
#define MISSION_LENGTHS {50, 100, 200, 400} // demons a player can ask for, or silver worth as many
#define MISSION_LENGTH_CNT 4
#define MISSION_BELOW 10 // demons at most this far below the character (kill exp ends there too)
#define MISSION_ABOVE 10 // and at most this far above
#define MISSION_MIN_LEVEL 7 // the weakest demons in the pentagram areas
#define MISSION_MAX_LEVEL 118 // the strongest, in Hell
#define MISSION_MAX_ICE 102 // and while Hell is closed
#define MISSION_EXP_PERCENT 100 // exp per demon, percent of its level, at the least
#define MISSION_EXP_WORTH 16 // and by rank what so many of Astonia 3's points paid, per 100 demons; tools/builds/exprate.py missions
#define MISSION_EXP_WORTH_NOLIMIT 13 // the same without the limit of raised skills (nolimit.h), where characters go on getting faster
#define MISSION_POINTS_MIN 8 // military points per 100 demons: this (3.5: 7 to 13 per 75 to 200 demons),
#define MISSION_POINTS_DIV 3 //   or the demons' level through this, so that missions alone keep a rank that goes with the level
#define MISSION_PAY_BASE 75 // Mercenary: (demon level + this) * skill / 30 silver per demon
#define MISSION_PAY_DIV 30 //   (3.5: level / 5 per demon + 2000 per mission, times skill / 6)

// Units of silver that count as one demon, for the parts of the Mine with
// golems of level 10, 20 .. 80. Set so that an hour of digging earns the
// points of an hour of demon missions in dense pents: tools/builds/minerate.py. Each must
// divide MISSION_PARTS (mission_test.c checks).
#define MISSION_SILVER {1, 3, 5, 6, 9, 10, 12, 12}
#define MISSION_DEPTHS 8
#define MISSION_PARTS 50400

// the demon lord at the end; tools/builds/exprate.py lords has what an hour of fighting him pays
#define LORD_HEALTH 3 // he has the health of so many of 3.5's demons per 100 of the mission
#define LORD_HEALTH_DENSE 8 // and in dense pents (demonkind.h), where he has no armor and weapons count in full
#define LORD_EXP_DENSE 250 // there he pays his share of at least so many percent of the demons' level, not MISSION_EXP_PERCENT
#define LORD_SHARE 50 // pays so much of what the mission paid, in permille,
#define LORD_SHARE_100 25 //   so much more per 100 demons of its length,
#define LORD_SHARE_LEVEL 15 // and per level he is above the player
#define LORD_ESSENCE 2 // chance of a rare essence, permille per demon: 10% for 50, 100% for 500
#define LORD_ORB_BASE 1800 // chance of an orb of one skill (skillorb.h), in 10 million per demon of the mission: this
#define LORD_ORB_LEVEL 9 //   and so much more per level of his; one in about 40 hours of penting,
#define LORD_ORB_BELOW 2 //   tools/builds/exprate.py orbs. So many percent less per level he is below the player
#define LORD_ORB_PARTS 10000000
#define LORD_STONES 50 // one stone per so many demons, at least one
#define LORD_ATTACKS {50, 100, 200, 400} // from so many demons on he knows one attack more
#define LORD_POWER 150 // his attacks are cast with so many percent of a demon's skill
#define LORD_RAIN_BASE 4 // strength of his acid rain and mud: this
#define LORD_RAIN_LEVEL 4 //   and one more for every so many levels
#define LORD_BREATH_HP 15 // percent of hp and mana the hunted gets back for every attack that misses him
#define LORD_BREATH_MANA 60 //  (nothing regenerates in combat, and the longest fights take minutes)

#define ARMY_RANKS 46 // ranks with a name, rank n takes n^3 points: 97,336 for the last
#define ARMY_RANK_RULES 24 // Warlord: ranks above it are a title, no rule counts them

enum {
    MISSION_DEMONS, // demons of exactly that level
    MISSION_DIG, // silver from the part of the Mine with golems of that level
    MISSION_DIG_ANYWHERE, // silver from any part: only missions taken in 3.5
};

struct mission {
    int count; // demons to slay or units of silver to dig, 0: no mission
    int done; // slain or dug
    int level; // of the demons or golems
    int points; // military points per 100 demons, as agreed when he took it
    int started; // realtime he took it, 0: unknown
    int type; // MISSION_DEMONS ..
    int per; // units that count as one demon, as agreed; 1 for demons
};

struct mission_rest { // fractions not paid yet, see mission_pay()
    int exp, points, pay;
};

struct mission_reward {
    int exp, points, pay; // pay in silver
};

extern const int mission_length[MISSION_LENGTH_CNT];
extern const int mission_silver[MISSION_DEPTHS];

extern int hell_open; // 0: nobody gets through the door to Hell, and no mission sends there. Config hell_pents, env AS35_HELL_PENTS
int mission_low(int level); // demon levels a character of this level may ask for
int mission_high(int level);
int mission_clamp(int demon, int level);
int mission_difficulty(int nr, int level); // 3.5's words, 0 very easy to 6 insane, as a demon level
int mission_valid_length(int count, int per);
int mission_depth_low(int level); // levels of the Mine he may ask for: 10, 20 .. 80
int mission_depth_high(int level);
int mission_depth_clamp(int depth, int level); // the nearest of them
int mission_mine_depth(int miner); // level of the golems of a wall, mine.itm drdata[2]
int mission_wants(const struct mission *m, int demon); // would a demon of this level count
int mission_kill(struct mission *m, int demon); // 1 if a demon of this level counted
// In dense pents a party's demons count for the missions of all its fighters, each a part that grows as the exp does (killshare.h):
// 25% more in all for each further member. 400 parts are a demon, so that parties of 2 to 6 get whole ones: 250, 200, 175, 160, 150.
#define MISSION_DEMON_PARTS 400
int mission_party_parts(int members);
// The same as mission_kill() for so many parts; rest is what he has over from earlier ones, less than a demon.
int mission_kill_parts(struct mission *m, int demon, int parts, int *rest);
int mission_dig(struct mission *m, int depth, int amount); // units that counted
int mission_solved(const struct mission *m);
int mission_points_for(int demon); // military points per 100 demons
int mission_exp_for(int demon, int have); // exp per 100 demons for somebody with so many military points
// have: his military points before this is added to them
void mission_pay(const struct mission *m, int have, int mercenary, struct mission_rest *rest, struct mission_reward *r);

int mission_lord_health(int demon_hp, int count, int dense); // hp of the lord after count demons with demon_hp each
int mission_lord_share(int count, int demon, int level); // permille of the mission's pay
int mission_lord_attacks(int count); // how many of his attacks he knows, 1 .. 4
int mission_lord_essence(int count); // permille
int mission_lord_orb(int count, int demon, int level); // in LORD_ORB_PARTS
int mission_lord_stones(int count);
int mission_lord_rain(int demon);
// Pay for the lord of a mission for count demons with points military points per 100.
void mission_lord_pay(int count, int demon, int points, int have, int level, int mercenary, int dense, struct mission_rest *rest, struct mission_reward *r);

int mission_words(char word[][256], int cnt, int *count, int *level, int *type);

int army_rank_for(int points);
const char *army_rank_name(int rank); // 0 "nobody" .. ARMY_RANKS, all of them in one table in mission.c

#endif
