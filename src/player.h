/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#include "botcheck.h"

#define MAXPLAYER 256
#define CRAFT_PACK 45 // bytes of a message of craftnet.c

#define ST_CONNECT 1
#define ST_NORMAL 2
#define ST_EXIT 3
#define ST_VIEWER 4 // Astonia 4: view-only connection, see preconnect.c

#define PAC_IDLE 0
#define PAC_MOVE 1
#define PAC_TAKE 2
#define PAC_DROP 3
#define PAC_KILL 4
#define PAC_USE 5
#define PAC_BLESS 6
#define PAC_HEAL 7
#define PAC_FREEZE 8
#define PAC_FIREBALL 9
#define PAC_BALL 10
#define PAC_MAGICSHIELD 11
#define PAC_FLASH 12
#define PAC_WARCRY 13
#define PAC_LOOK_MAP 14
#define PAC_GIVE 15
#define PAC_FIREBALL2 16
#define PAC_BALL2 17
#define PAC_TELEPORT 18
#define PAC_PULSE 19
#define PAC_WHIRLWIND 20 // class skills (classfight.c)
#define PAC_CHARGE 21
#define PAC_BANNER 22
#define PAC_FROSTBOLT 23

#define MAXEF 64

#ifdef NEED_PLAYER_STRUCT
#define OBUFSIZE (16384 * 2) // 32K should be fine for everything. protocol 3 can handle up to 64K if needed.

#define MAXSCROLLBACK 8192

#define PLR_INVENTORYSIZE 120 // must be max of MAXDEPOT, INVENTORYSIZE and STORESIZE

struct cmd_queue {
    int action;
    int act1, act2;
};

struct player {
    // connection data
    int sock;
    unsigned int addr;
    unsigned int client_version;
    unsigned char knows_kinds; // what the client said it can draw: 0 or a KNOWS_* (demonkind.h)
    unsigned char knows_trade; // the client said it has the trade window (trade.h)
    int dist;
    char area_told; // the area's driver knows of this connection (CDT_PLAYER)

    // idle ticker
    int lastcmd;

    // telemetry (telemetry.c)
    unsigned int tel_cmds; // commands received
    unsigned long long tel_last_us; // when the last one came in
    double tel_isum, tel_isq; // sum and sum of squares of the gaps, in us
    unsigned int tel_login_gold, tel_login_exp; // at login, for the deltas
    int tel_move_tick; // tick the last move command arrived, 0 once its walk started

    // bot detection (botcheck.c)
    unsigned short bc_gap[BC_INTERVALS]; // ticks between commands, ring buffer
    unsigned int bc_move[BC_MOVES]; // move targets x | y << 16, ring buffer
    int bc_ngaps, bc_nmoves; // counts so far (index into the rings modulo their size)
    int bc_last_tick, bc_last_input; // last command: tick and realtime
    int bc_active_since; // realtime the current stretch without a break began
    int bc_last_report, bc_reported; // realtime and flags of the last bot_suspect line
    int bc_flags, bc_cv, bc_distinct; // latest result, for /suspects

    // input buffer
    unsigned char inbuf[256];
    int in_len;

    // early login (preconnect.c)
    int early_first, early_check; // realtime of the first one on this connection and of the last password check
    int seam_until; // tick: until then a character that still is in its old area is waited for

    // output ring buffer
    unsigned char obuf[OBUFSIZE];
    int iptr, optr;

    // pre-compress buffer
    unsigned char tbuf[OBUFSIZE];
    int tptr;

    // state of connection (NEW/LOGIN/PLAYING etc)
    unsigned int state;

    // character data
    unsigned long long usnr; // character ID
    unsigned int cn; // character number on current server
    char passwd[16]; // character password as sent from client
    char command[256]; // command issued by player

    // for compression
    struct z_stream_s zs;

    // cache of client data
    struct cmap cmap[(DISTMAX * 2 + 1) * (DISTMAX * 2 + 1)]; // map
    int x, y; // last position on map

    short value[2][V_MAX]; // character values

    unsigned int item[INVENTORYSIZE]; // item carried by character
    unsigned int item_flags[INVENTORYSIZE]; // item flags for inv
    unsigned int item_price[INVENTORYSIZE]; // item price for inv

    short hp, mana, endurance, lifeshield; // actual power values

    unsigned int citem_sprite, citem_flags; // current item (mouse cursor) sprite and flags

    unsigned char nameflag[TOTAL_MAXCHARS / 8]; // flag is set if client has the name for character X
    unsigned int wornsig[TOTAL_MAXCHARS]; // worn_signature() the client was sent for character X, 0: nothing yet
    unsigned char combat_sent; // REGEN_* state the client was told last
    unsigned int pulse_sent; // checksum of the last EXT_SV_PULSE, 0: none (pulse_hook.c)

    // dialogue window and markers (dialogue.h)
    int dlg_features; // what the client asked for, 0: nothing
    unsigned char dlgmark[TOTAL_MAXCHARS]; // marker the client was sent for character X, 0: none
    unsigned char craft_wants; // the client has a crafting window (craftnet.c): 1 always, 2 it is open
    unsigned int craft_told[4]; // the recipes it knows to be known, and whether it has the list
    unsigned char craft_pack[CRAFT_PACK]; // what it was told of the backpack
    unsigned char craft_sign[TOTAL_MAXCHARS]; // the sign of a craft it was sent for character X, 0: none
    unsigned char party_sent; // the client was told its party once (party.c)
    unsigned int shares_sent; // checksum of the last EXT_SV_LOOTSHARE, 0: none or an empty one (looting.c)

    unsigned int exp, exp_used, gold, mil_exp;
    unsigned int speed_mode, fight_mode;
    int rage;

    int con_type; // 0 = none, 1 = dead body, 2 = store
    char con_name[80];
    int con_cnt; // number of items in container/store
    int container[PLR_INVENTORYSIZE]; // sprites of items in container/store
    int price[PLR_INVENTORYSIZE]; // prices in store
    int cprice;

    union ceffect ceffect[MAXEF];
    unsigned int seffect[MAXEF];
    unsigned long long uf;

    // player character driver
    int action; // action
    int act1, act2; // vars
    int isautoaction;
    struct cmd_queue queue[16];
    int ticker; // last tick we received from client
    int next_fightback_cn;
    int next_fightback_serial;
    int next_fightback_ticker;
    int nofight_timer;

    unsigned char svactbuf[7];

    // speed-ups
    int dlight;

    // statistics
    int login_time;

    // complaint buffer
    char scrollback[MAXSCROLLBACK];
    int scrollpos;
};

extern struct player **player;
#endif

void tick_player(void);
int log_player(int nr, int color, char *format, ...);
void set_player_knows_name(int nr, int cn, int flag);
void kick_player(int nr, char *reason);
void exit_char(int cn);
void backup_players(void);
void player_to_server(int nr, unsigned int server, int port);
void plr_send_inv(int cn, int co);
void player_driver(int cn, int ret, int last_action);
void player_idle(int nr);
void player_client_exit(int nr, char *reason);
void remove_input(int nr, int len); // the first len bytes of what he sent are dealt with
void kick_char(int cn);
void write_scrollback(int nr, int cn, char *reason, char *namea, char *nameb);
void player_special(int cn, unsigned int type, unsigned int opt1, unsigned int opt2);
void reset_name(int cn);
void sanity_check(int cn);
void player_reset_map_cache(int nr);
void player_limits(void); // tell everybody again how far skills and items go (nolimit.h)
void exit_char_player(int cn);
unsigned int get_player_addr(int nr);
void sendquestlog(int cn, int nr);
int get_player_version(int nr);
int get_char_version(int cn);
int get_char_viewdist(int cn);

#define AIC_SETID 0
#define AIC_CLEAR 1
#define AIC_REVEAL 2
void player_areainfo(int nr, unsigned short cmd, unsigned short x, unsigned short y);
