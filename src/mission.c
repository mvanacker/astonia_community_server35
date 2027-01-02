/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Rules of the governor's missions and army ranks, see mission.h.
 */

#include <stdlib.h>
#include <string.h>

#include "killshare.h"
#include "mission.h"
#include "nolimit.h"

const int mission_length[MISSION_LENGTH_CNT] = MISSION_LENGTHS;
const int mission_silver[MISSION_DEPTHS] = MISSION_SILVER;

int hell_open = 0;

static int last_level(void) {
    return hell_open ? MISSION_MAX_LEVEL : MISSION_MAX_ICE;
}

int mission_low(int level) {
    int low = level - MISSION_BELOW;

    if (low < MISSION_MIN_LEVEL) return MISSION_MIN_LEVEL;
    if (low > last_level()) return last_level();
    return low;
}

int mission_high(int level) {
    int high = level + MISSION_ABOVE;

    if (high < MISSION_MIN_LEVEL) return MISSION_MIN_LEVEL;
    if (high > last_level()) return last_level();
    return high;
}

int mission_clamp(int demon, int level) {
    if (demon < mission_low(level)) return mission_low(level);
    if (demon > mission_high(level)) return mission_high(level);
    return demon;
}

// The steps are those of 3.5, counted from the character's level instead of
// from his military points. "hard" is his own level.
int mission_difficulty(int nr, int level) {
    int step;

    if (level < 20) step = 1;
    else if (level < 50) step = 2;
    else step = 3;

    return mission_clamp(level + (nr - 3) * step, level);
}

int mission_valid_length(int count, int per) {
    int n;

    for (n = 0; n < MISSION_LENGTH_CNT; n++)
        if (mission_length[n] * per == count) return 1;

    return 0;
}

// The first and the last part of the Mine stay open to those the limits
// would leave with nothing, as the weakest and strongest demons do.
int mission_depth_low(int level) {
    int low = (level - MISSION_BELOW + 9) / 10 * 10;

    if (low < 10) return 10;
    if (low > MISSION_DEPTHS * 10) return MISSION_DEPTHS * 10;
    return low;
}

int mission_depth_high(int level) {
    int high = (level + MISSION_ABOVE) / 10 * 10;

    if (high < 10) return 10;
    if (high > MISSION_DEPTHS * 10) return MISSION_DEPTHS * 10;
    return high;
}

int mission_depth_clamp(int depth, int level) {
    depth = (depth + 5) / 10 * 10;
    if (depth < mission_depth_low(level)) return mission_depth_low(level);
    if (depth > mission_depth_high(level)) return mission_depth_high(level);
    return depth;
}

// Miners 1 to 8 are the silver golems of level 10 to 80, 9 to 16 the gold
// golems behind them.
int mission_mine_depth(int miner) {
    return miner < 1 ? 0 : (miner - 1) % MISSION_DEPTHS * 10 + 10;
}

int mission_wants(const struct mission *m, int demon) {
    return m->type == MISSION_DEMONS && m->done < m->count && demon == m->level;
}

int mission_kill(struct mission *m, int demon) {
    if (!mission_wants(m, demon)) return 0;

    m->done++;
    return 1;
}

int mission_party_parts(int members) {
    return members < 2 ? MISSION_DEMON_PARTS : MISSION_DEMON_PARTS * (100 + KILLSHARE_BONUS * (members - 1)) / 100 / members;
}

int mission_kill_parts(struct mission *m, int demon, int parts, int *rest) {
    if (!mission_wants(m, demon)) return 0;

    *rest += parts;
    if (*rest < MISSION_DEMON_PARTS) return 0;
    *rest -= MISSION_DEMON_PARTS;
    return mission_kill(m, demon);
}

int mission_dig(struct mission *m, int depth, int amount) {
    if (m->type != MISSION_DIG_ANYWHERE && (m->type != MISSION_DIG || depth != m->level)) return 0;

    if (amount > m->count - m->done) amount = m->count - m->done;
    if (amount < 1) return 0;

    m->done += amount;
    return amount;
}

int mission_solved(const struct mission *m) {
    return m->count > 0 && m->done >= m->count;
}

static int whole(long long sum, int div, int *rest) {
    sum += *rest;
    *rest = sum % div;
    return sum / div;
}

int mission_points_for(int demon) {
    int points = demon / MISSION_POINTS_DIV;

    return points > MISSION_POINTS_MIN ? points : MISSION_POINTS_MIN;
}

// The rank with its fraction, in hundredths: the cube root of the points, at
// most the last rank that counts.
static int rank_hundredths(int points) {
    int low = 0, high = ARMY_RANK_RULES * 100, mid;

    while (low < high) {
        mid = (low + high + 1) / 2;
        if ((long long)mid * mid * mid <= points * 1000000LL) low = mid;
        else high = mid - 1;
    }
    return low;
}

// What the rank is worth against these demons. Astonia 3 sent rank n against
// demons of level 5n + 5, so that is as much rank as they can use.
static int exp_by_rank(int demon, int have) {
    int rank = rank_hundredths(have), fits = demon * 20 - 100;
    long long n;

    if (rank > fits) rank = fits < 0 ? 0 : fits;
    n = rank + 500;

    return (nolimit_on ? MISSION_EXP_WORTH_NOLIMIT : MISSION_EXP_WORTH) * (n * n * n * n) / (16 * 100000000LL);
}

static int exp_or(int least, int demon, int have) {
    int exp = exp_by_rank(demon, have);

    return exp > demon * least ? exp : demon * least;
}

int mission_exp_for(int demon, int have) {
    return exp_or(MISSION_EXP_PERCENT, demon, have);
}

// Every demon is paid by the points he had when he slew it, those of this
// mission included: else many short missions would pay more than a long one.
static void pay(long long parts, int least, int level, int points, int have, int mercenary, struct mission_rest *rest, struct mission_reward *r) {
    long long left = parts, n, exp = 0;
    int point = rest->points;

    while (left > 0) {
        n = points > 0 ? (100 * MISSION_PARTS - point + points - 1) / points : left; // until the next whole point
        if (n > left) n = left;
        exp += n * exp_or(least, level, have);
        left -= n;
        point += n * points;
        if (point >= 100 * MISSION_PARTS) {
            point -= 100 * MISSION_PARTS;
            have++;
        }
    }
    r->exp = whole(exp, 100 * MISSION_PARTS, &rest->exp);
    r->points = whole(parts * points, 100 * MISSION_PARTS, &rest->points);
    r->pay = mercenary > 0 ? whole(parts * (level + MISSION_PAY_BASE) * mercenary, MISSION_PAY_DIV * MISSION_PARTS, &rest->pay) : 0;
}

// Pay for what was done so far. Every demon or its silver is
// MISSION_PARTS parts, and what is left of the division is carried over in
// *rest, so it does not matter how the work is split over missions.
void mission_pay(const struct mission *m, int have, int mercenary, struct mission_rest *rest, struct mission_reward *r) {
    long long parts = (long long)m->done * MISSION_PARTS / (m->per > 0 ? m->per : 1);

    pay(parts, MISSION_EXP_PERCENT, m->level, m->points, have, mercenary, rest, r);
}

int mission_lord_health(int demon_hp, int count, int dense) {
    int hp = demon_hp * count * (dense ? LORD_HEALTH_DENSE : LORD_HEALTH) / 100;

    return hp < demon_hp ? demon_hp : (hp > 30000 ? 30000 : hp); // character values are shorts
}

int mission_lord_share(int count, int demon, int level) {
    int above = demon > level ? demon - level : 0;

    return LORD_SHARE + LORD_SHARE_100 * count / 100 + LORD_SHARE_LEVEL * above;
}

int mission_lord_attacks(int count) {
    static const int from[] = LORD_ATTACKS;
    int n, cnt = 1;

    for (n = 1; n < (int)(sizeof(from) / sizeof(from[0])); n++)
        if (count >= from[n]) cnt = n + 1;

    return cnt;
}

int mission_lord_essence(int count) {
    return count * LORD_ESSENCE > 1000 ? 1000 : count * LORD_ESSENCE;
}

int mission_lord_orb(int count, int demon, int level) {
    int below = demon < level ? level - demon : 0;
    long long chance = (long long)count * (LORD_ORB_BASE + LORD_ORB_LEVEL * demon);

    chance = chance * (below * LORD_ORB_BELOW > 100 ? 0 : 100 - below * LORD_ORB_BELOW) / 100;

    return chance > LORD_ORB_PARTS ? LORD_ORB_PARTS : chance;
}
int mission_lord_stones(int count) {
    return count < LORD_STONES ? 1 : count / LORD_STONES;
}

int mission_lord_rain(int demon) {
    return LORD_RAIN_BASE + demon / LORD_RAIN_LEVEL;
}

void mission_lord_pay(int count, int demon, int points, int have, int level, int mercenary, int dense, struct mission_rest *rest, struct mission_reward *r) {
    long long parts = (long long)count * mission_lord_share(count, demon, level) * MISSION_PARTS / 1000;

    pay(parts, dense ? LORD_EXP_DENSE : MISSION_EXP_PERCENT, demon, points, have, mercenary, rest, r);
}

// Understand "200", "200 demons", "level 45", "200 level 45", "200 45",
// "silver", "400 silver" or "400 silver level 40". Sets what was named, the
// others stay 0, *type -1. Returns 0 if the words are not about a mission.
int mission_words(char word[][256], int cnt, int *count, int *level, int *type) {
    static const char *filler[] = {"of", "at", "in", "the", "mine", "slay", "dig", "for", "units", "please", "mission", "a", NULL};
    int n, f, nr, is_level = 0;
    char *end;

    *count = *level = 0;
    *type = -1;

    for (n = 0; n < cnt; n++) {
        if (!strcmp(word[n], "level") || !strcmp(word[n], "lvl")) {
            is_level = 1;
            continue;
        }
        if (!strcmp(word[n], "demon") || !strcmp(word[n], "demons")) {
            *type = MISSION_DEMONS;
            continue;
        }
        if (!strcmp(word[n], "silver")) {
            *type = MISSION_DIG;
            continue;
        }
        for (f = 0; filler[f]; f++)
            if (!strcmp(word[n], filler[f])) break;
        if (filler[f]) continue;

        nr = strtol(word[n], &end, 10);
        if (*end || end == word[n] || nr < 1 || nr > 100000) return 0;

        if (is_level || *count) {
            if (*level) return 0;
            *level = nr;
            is_level = 0;
        } else *count = nr;
    }

    return *count || *level || *type != -1;
}

// Rank n takes n * n * n points.
int army_rank_for(int points) {
    int rank = 0;

    while (rank < ARMY_RANKS && (rank + 1) * (rank + 1) * (rank + 1) <= points) rank++;

    return rank;
}

// Names of the army ranks, the only place that has them.
static const char *rankname[] = {
    "nobody", //0
    "Private", //1
    "Private First Class", //2
    "Lance Corporal", //3
    "Corporal", //4
    "Sergeant", //5	lvl 30
    "Staff Sergeant", //6
    "Master Sergeant", //7
    "First Sergeant", //8	lvl 45
    "Sergeant Major", //9
    "Second Lieutenant", //10	lvl 55
    "First Lieutenant", //11
    "Captain", //12
    "Major", //13
    "Lieutenant Colonel", //14
    "Colonel", //15
    "Brigadier General", //16
    "Major General", //17
    "Lieutenant General", //18
    "General", //19
    "Field Marshal", //20 	lvl 105
    "Knight of Astonia", //21
    "Baron of Astonia", //22
    "Earl of Astonia", //23
    "Warlord of Astonia", //24	lvl 125
    // Astonia 4: titles only, no rule counts them (ARMY_RANK_RULES)
    "High Warlord of Astonia", //25	15,625 points
    "Demon Hunter", //26
    "Demon Slayer", //27
    "Demon Bane", //28
    "Scourge of Demons", //29
    "Terror of Demons", //30	27,000
    "Warden of the Earth Pentagrams", //31
    "Warden of the Fire Pentagrams", //32
    "Warden of the Ice Pentagrams", //33
    "Master of the Pentagrams", //34
    "Shield of Cameron", //35	42,875
    "Shield of Aston", //36
    "Shield of Brannington", //37
    "Shield of Arkhata", //38
    "Shield of Astonia", //39
    "Sword of Astonia", //40	64,000
    "Guardian of the Realm", //41
    "Champion of the Realm", //42
    "Hero of the Realm", //43
    "Legend of the Realm", //44
    "Champion of Ishtar", //45	91,125
    "Hand of Ishtar" //46	97,336
};
_Static_assert(sizeof(rankname) / sizeof(rankname[0]) == ARMY_RANKS + 1, "every army rank needs a name (mission.h)");

const char *army_rank_name(int rank) {
    if (rank < 0) rank = 0;
    return rankname[rank > ARMY_RANKS ? ARMY_RANKS : rank];
}
