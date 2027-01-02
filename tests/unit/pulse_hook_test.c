/*
 * What EXT_SV_PULSE says and when it is sent (src/pulse_hook.c). That it
 * names whom the spell slays is checked in combat_py_test.c.
 */

#include <stdio.h>
#include <string.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "ext.h"
#include "talk.h"
#include "pulse.h"

#define ME 1

static struct character chars[20];
struct character *ch = chars;
struct player **player, *slots[3], one;
int ticker = 1000, maxchars = 20;
static int dense = 1, hidden, near[20], weak[20], lines, sends, last_len, failed;
static unsigned char last[PULSE_LIST_LEN];

int pents_dense_here(void) { return dense; }
int pulse_cast(int cn) { return ch[cn].mana >= POWERSCALE; }
int pulse_finishes(int cn, int co, int strength) { return co != cn && weak[co]; }
int pulse_reaches(int cn, int co) { return near[co]; }
int char_see_char(int cn, int co) { return co != hidden; }
int getnext_char(int cn) { return cn + 1 < 20 ? cn + 1 : 0; }
int getfirst_char(void) { return 1; }
int log_char(int cn, int type, int dat1, char *format, ...) { return ++lines; }
int ext_send(int nr, int sub, const void *data, int len) {
    sends++;
    memcpy(last, data, last_len = len);
    return sub == EXT_SV_PULSE;
}

static void expect(const char *what, int got, int want) {
    if (got == want) return;
    printf("%s: got %d, expected %d\n", what, got, want);
    failed = 1;
}

static void ticks(void) {
    int n;

    for (n = 0; n < PULSE_SEND; n++, ticker++) pulse_tick(1);
}

int main(void) {
    int n;

    player = slots;
    player[1] = &one;
    one.cn = ME;
    one.client_version = EXT_PROTOCOL;
    one.dist = 40;
    for (n = 1; n < 20; n++) ch[n].flags = 1, ch[n].x = 100 + n, ch[n].y = 100;
    ch[ME].flags |= CF_PLAYER;

    ticks();
    expect("nothing for whoever has no Pulse", sends, 0);
    ch[ME].value[0][V_PULSE] = 50;
    ch[ME].mana = 50 * POWERSCALE;
    ticks();
    expect("told once that it works here", sends, 1);
    expect("and has nobody", last_len == 1 && last[0] == PULSE_WORKS, 1);
    ticks();
    expect("and only once", sends, 1);

    weak[7] = weak[9] = 1;
    ticks();
    expect("two are weak enough", sends == 2 && last_len == 5 && last[1] == 7 && last[2] == 0 && last[3] == 9, 1);
    expect("but out of reach", last[0], PULSE_WORKS);
    near[9] = 1;
    ticks();
    expect("one comes near", sends == 3 && last[0] == (PULSE_WORKS | PULSE_NOW) && last_len == 5, 1);
    expect("Auto-Pulse looks only as far as it reaches", pulse_now(ME), 0);
    ch[9].x = 102;
    expect("with him in reach it does", pulse_now(ME), 1);
    near[9] = 0;
    expect("weak is not enough", pulse_now(ME), 0);
    near[9] = 1;
    weak[9] = 0;
    expect("nor is near", pulse_now(ME), 0);
    weak[9] = 1;
    ch[9].x = 109;
    hidden = 7;
    ticks();
    expect("one goes behind a wall", sends == 4 && last_len == 3 && last[1] == 9, 1);
    ch[9].x = 200;
    ticks();
    expect("too far to be seen", sends == 5 && last_len == 1, 1);
    ch[9].x = 109;
    ticks();
    ch[ME].mana = POWERSCALE - 1;
    ticks();
    expect("no mana, nobody", sends == 7 && last_len == 1 && last[0] == PULSE_WORKS, 1);
    ch[ME].mana = 50 * POWERSCALE;
    dense = 0;
    ticks();
    expect("where it doesn't work", sends == 8 && last_len == 1 && !last[0], 1);
    ch[ME].value[0][V_PULSE] = 0;
    ticks();
    expect("without the skill nothing new", sends, 8);
    one.client_version = 3;
    one.pulse_sent = 0;
    ch[ME].value[0][V_PULSE] = 50;
    ticks();
    expect("nothing for old clients", sends, 8);

    for (n = 0; n < TICKS * 20; n++, ticker++) pulse_nobody(ME);
    expect("one line every 5 seconds", lines, 4);
    pulse_nobody(2);
    expect("none for monsters", lines, 4);

    return failed;
}
