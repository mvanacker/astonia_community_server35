/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

int init_database(void);
int save_char(int cn, int area);
// what a transaction is made of, for exchange.c
void batch_begin(void);
void batch_char(int cn, int area);
struct stash;
void batch_stash(struct stash *st, int leaves); // what changed in it since the last save
void batch_clan(int cnr);
void batch_club(int cnr);
unsigned long long batch_number(void); // for a new keep
int batch_things(unsigned long long keep, int cID, const int *item, int cnt, int stored);
void batch_bury(unsigned long long keep, int refused); // refused: only if this batch is refused
void batch_bury_held(unsigned long long keep); // the same with tokens: back to their owner
void batch_tokens(int sID, int tokens); // payment tokens for an account, whose stash may be anywhere
// An NPC holds tokens of account sID. The row goes with batch_held_done(), and back to him when a save is refused or the server starts
void batch_held(unsigned long long keep, int sID, int tokens);
void batch_held_done(unsigned long long keep);
void batch_node(int node, int save); // what this save is called, see exchange.c,
void batch_needs(int node, int save); // and one it builds on: refused with it
int batch_empty(void);
void batch_gift(const char *gift);
int batch_end(void);
int database_waits(void); // queries that the database thread hasn't begun
void tel_saves(int oldest); // the minute's telemetry line. oldest: seconds the most patient player waited
// One query of such a transaction, database thread only. Anything but TRX_OK: give up and return it.
enum { TRX_OK,
       TRX_AGAIN, // connection lost or deadlock, the whole transaction runs again
       TRX_REFUSED, // a row of it isn't ours any more: nothing of it is written, now or later
       TRX_FAILED }; // the database can't do it at the moment: nothing of it is written yet, see docs/saves.md
int trx_query(const char *query);
// A transaction of its own: work() until it comes through, so it must be able to run again after it worked and only
// the answer was lost. Returns what work() does if that isn't TRX_OK, and nothing of it is written then
int db_transaction(int (*work)(void *), void *arg);
int trx_stash(const struct stash *st); // part of one: what changed in the stash
struct item;
void convert_old_item(struct item *in, int version); // from a table that isn't converted with the character's save
// After a refused save: what the database has is right, and free for everybody again
void batch_release_char(int cn);
void batch_release_stash(int sID);
void batch_release_things(unsigned long long keep);
int db_late_stash(int sID); // database thread: does a save with this stash still wait?
void exit_database(void);
void sweep_database(void);
void area_alive(int godown);
int get_area(int ID, int mirror, int *pserver, int *pport);
int change_area(int cn, int area, int x, int y);
int db_preconnect(char *opt1, char *opt2); // queue a pass write or check for the database thread (preconnect.c)
void db_check_password(char *name, char *password, unsigned int ip); // database thread: a password checked before its login, which then is quick
int db_party(char *opt1, char *opt2); // queue party work for the database thread (party.c)
int db_armory(char *opt1, char *opt2); // for armory.c
int db_stash(char *opt1, char *opt2); // for stash.c
int db_late_saves(int cnID, int giveup); // tells staff which saves wait, or gives up that one
void db_stash_owed(int sID, int tokens);
int dlog(int cn, int in, char *format, ...) __attribute__((format(printf, 3, 4)));
unsigned long long get_mail(int to, int from, char *buf, unsigned long long start);
int send_mail(int to, int from, char *text);
int find_login(char *name, char *password, int *area_ptr, int *cn_ptr, int *mirror_ptr, int *ID_ptr, unsigned int ip, int *ptimeleft);
void tick_login(void);
int query_ID(unsigned int ID);
int query_name(char *name);
unsigned long db_escape(char *to, const char *from, unsigned long len); // like mysql_real_escape_string(), in any thread
char *sql_esc(char *dst, size_t dstsize, const char *src);
int add_task(void *task, int len);
int add_note(int sID, int kind, char *desc, ...);
int readnotes(int masterID, int victimID);
void lock_server(void);
void unlock_server(void);
int get_mirror(int ID, int mirror);
int db_unpunish(int ID, void *pm, int pmlen);
void list_queries(int cn);
int add_clanlog(int clan, int serial, int cID, int prio, char *format, ...) __attribute__((format(printf, 5, 6)));
;
int lookup_clanlog(int cnID, int clan, int serial, int coID, int prio, int from_time, int to_time);
void call_check_task(void);
void call_area_load(void);
int exterminate(int masterID, int victimID, char *desc);
int do_rename(int masterID, char *from, char *to);
int do_lockname(int masterID, char *from);
int do_unlockname(int masterID, char *from);
int rescue_char(int ID);
int check_area(int ID, int mirror);
void call_stat_update(void);
int lastseen(int uID, int rID);
int db_create_club(int cnr);
void schedule_clubs(void);
void db_update_club(int cnr);
int karmalog(int rID);
void db_update_clan(int cnr);
void schedule_clans(void);
void schedule_clan_membercount(int cnr);
int punish(int masterID, int victimID, char *desc);
int warn(int masterID, int victimID, char *desc);
int plrnotes(int victimID, int sID);
int showalts(int masterID, int victimID);
int summary(char *key, int sID);
void log_dc(int cn);
