
struct config_data {
    char *dbhost;
    char *dbuser;
    char *dbpass;
    char *dbname;
    char *chathost;
    char *svrkey;
    int min_client_version; // older clients are refused at login
    int new_dungeons; // 1: random dungeons with rooms and a boss (dungeon.h), 0: 3.5's mazes
    int dense_pents; // 1: groups of weaker demons at every pentagram (demonkind.h), 0: 3.5's one demon
    int party_pents; // 1: pentagrams call more groups when a party touches them (demonkind.h), 0: one, as for everybody
    int lord_attacks; // 1: demon lords mark the ground for big attacks (lordattack.h), 0: they only strike
    int hell_pents; // 1: the door in Brannington leads to Hell (area 27), 0: it is shut (docs/hell.md)
    int mirror_cap; // players per area mirror before the next mirror takes new arrivals
    int class_picks; // 1: characters pick their defining skills (classpick.h), 0: the classes of 3.5
    int crafts; // 1: the crafts belong to everybody (craftrule.h), 0: 3.5's professions
    int no_skill_limit; // 1: raised skills and items have no limit (nolimit.h), 0: 100 and +20
    int test_server; // 1: gods have the command /quiet (quiet.h). Never where people play
    int hardcore; // 1: new characters may become hardcore (hardcore.h), 0: nobody is
};
extern struct config_data config_data;

void config_string(char *buf);
void config_file(char *file, int isfailok);
void config_getenv(void);
