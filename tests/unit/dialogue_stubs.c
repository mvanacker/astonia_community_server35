/*
 * For dialogue_test.c: functions the NPC drivers' files link to but the talking
 * NPCs don't call. A call ends the test with the function's name. Without the
 * server's headers, so they need no signatures.
 */

#include <stdio.h>
#include <stdlib.h>

#define NOT_CALLED(name)                                                                                                                   \
    void name(void) {                                                                                                                      \
        printf("FAIL the test needs %s()\n", #name);                                                                                       \
        exit(1);                                                                                                                           \
    }

NOT_CALLED(change_area)
NOT_CALLED(check_levelup)
NOT_CALLED(do_use)
NOT_CALLED(fight_driver_attack_visible)
NOT_CALLED(fight_driver_follow_invisible)
NOT_CALLED(fight_driver_set_dist)
NOT_CALLED(fight_driver_set_home)
NOT_CALLED(fight_driver_update)
NOT_CALLED(is_closed)
NOT_CALLED(move_driver)
NOT_CALLED(regenerate_driver)
NOT_CALLED(sector_hear_shout)
NOT_CALLED(spell_self_driver)
NOT_CALLED(standard_message_driver)
NOT_CALLED(use_driver)
NOT_CALLED(use_item)
NOT_CALLED(use_item_at)
NOT_CALLED(add_item_light)
NOT_CALLED(add_lights)
NOT_CALLED(call_item)
NOT_CALLED(drop_char)
NOT_CALLED(drop_char_extended)
NOT_CALLED(exit_char_player)
NOT_CALLED(has_spell)
NOT_CALLED(log_area)
NOT_CALLED(map_dist)
NOT_CALLED(remove_char)
NOT_CALLED(remove_item_light)
NOT_CALLED(remove_lights)
NOT_CALLED(reset_dlight)
NOT_CALLED(reset_los)
NOT_CALLED(set_char)

void *con, *map;
int minute;

// the class picks are off (src/classchoice.c)
int classpick_on(void) {
    return 0;
}
void *classpick_of(int cn) {
    return NULL;
}
int classchoice_trainer(int cn, const char *line, char *reply, int size) {
    return 0;
}
