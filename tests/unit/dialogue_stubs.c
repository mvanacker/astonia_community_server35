/*
 * For dialogue_test.c and dialogue_areas_test.c: functions the NPC drivers' files link to but the talking
 * NPCs don't call. A call ends the test with the function's name. Without the
 * server's headers, so they need no signatures; weak, so a test can have its own.
 */

#include <stdio.h>
#include <stdlib.h>

#define NOT_CALLED(name)                                                                                                                   \
    __attribute__((weak)) void name(void) {                                                                                                \
        printf("FAIL the test needs %s()\n", #name);                                                                                       \
        exit(1);                                                                                                                           \
    }

// nobody in these tests is hardcore
__attribute__((weak)) int is_hardcore(int cn) {
    return 0;
}

__attribute__((weak)) int player_exp(int cn, int val) {
    return val;
}

__attribute__((weak)) int hardcore_no_save(int cn) {
    return 0;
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

// the other areas
NOT_CALLED(can_attack)
NOT_CALLED(check_dlight)
NOT_CALLED(check_light)
NOT_CALLED(create_char)
NOT_CALLED(create_drop_char)
NOT_CALLED(create_edemonball)
NOT_CALLED(create_fireball)
NOT_CALLED(create_show_effect)
NOT_CALLED(destroy_char)
NOT_CALLED(die)
NOT_CALLED(do_heal)
NOT_CALLED(dx2offset)
NOT_CALLED(fight_driver_remove_enemy)
NOT_CALLED(free_effect)
NOT_CALLED(hurt)
NOT_CALLED(is_valid_enemy)
NOT_CALLED(lower_case)
NOT_CALLED(mem_add_driver)
NOT_CALLED(mem_check_driver)
NOT_CALLED(mem_erase_driver)
NOT_CALLED(player_driver_dig_off)
NOT_CALLED(player_driver_dig_on)
NOT_CALLED(player_driver_halt)
NOT_CALLED(player_driver_stop)
NOT_CALLED(poison_someone)
NOT_CALLED(remove_all_poison)
NOT_CALLED(remove_destroy_char)
NOT_CALLED(remove_effect)
NOT_CALLED(remove_item_map)
NOT_CALLED(set_item_map)
NOT_CALLED(add_spell)
NOT_CALLED(remove_item)
NOT_CALLED(swap_move_driver)

void *con, *map, *ef;
int craft_miner(int cn) { return 0; }
int minute, dlight;

void exchange_left(void) {} // nobody is saved here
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
void market_open(int cn, int keeper) {}
// no bank here: fines are paid from the purse (src/stash.c)
void *stash_get(int cn) {
    return NULL;
}
int stash_coming(int cn) {
    return 0;
}
int stash_pay(int cn, void *st, int amount) {
    return 0;
}

// nobody trades here
int trade_refuses(int cn, int in) { return 0; }
