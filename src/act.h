/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#define AC_IDLE 0
#define AC_WALK 1
#define AC_TAKE 2
#define AC_DROP 3

#define AC_ATTACK1 4
#define AC_ATTACK2 5
#define AC_ATTACK3 6

#define AC_USE 7

#define AC_FIREBALL1 10
#define AC_FIREBALL2 11

#define AC_BALL1 12
#define AC_BALL2 13

#define AC_MAGICSHIELD 14
#define AC_FLASH 15

#define AC_BLESS_SELF 16
#define AC_BLESS1 17
#define AC_BLESS2 18

#define AC_HEAL_SELF 19
#define AC_HEAL1 20
#define AC_HEAL2 21

#define AC_FREEZE 22
#define AC_WARCRY 23
#define AC_GIVE 24

#define AC_EARTHRAIN 25
#define AC_EARTHMUD 26

#define AC_FIRERING 27

// class skills of Astonia 4 (classfight.c); clients are told classfight_action()
#define AC_WHIRLWIND 29
#define AC_CHARGE 30
#define AC_BANNER 31
#define AC_FROSTBOLT1 32
#define AC_FROSTBOLT2 33
#define AC_SMASH 28 // heavy blow at a tile, clients see AC_ATTACK3 (act_shown)

#define AC_PULSE 34 // clients see AC_FREEZE (act_shown)

#define AC_DIE 50

void tick_char(void);
void class_blow(int cn, int co, int offense, int percent); // of a normal blow, offense -1: always hits
void hurt_equipment(int cn, int divi);
int act_shown(int action); // the action clients are told
int smash_damage(int cn, int roll); // of a heavy blow, before armor
int bless_someone(int co, int strength, int duration);
void check_container_item(int cn);
void check_merchant(int cn);
