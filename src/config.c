#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>

#include "config.h"

#define MAXNAME 80
#define MAXVALUE 200
#define MAXLINE 300

struct config_data config_data = {
    .dbhost = "localhost",
    .dbuser = "root",
    .dbpass = "tgbdwf3h",
    .dbname = "merc35",
    .chathost = "localhost",
    .svrkey = "4242",
    .min_client_version = 3,
    .new_dungeons = 1,
    .dense_pents = 1,
    .party_pents = 1,
    .lord_attacks = 1,
    .hell_pents = 0,
    .mirror_cap = 200};

void config_set_name(char *name, char *value) {
    if (!strcmp(name, "dbhost")) {
        config_data.dbhost = strdup(value);
        return;
    }
    if (!strcmp(name, "dbuser")) {
        config_data.dbuser = strdup(value);
        return;
    }
    if (!strcmp(name, "dbpass")) {
        config_data.dbpass = strdup(value);
        return;
    }
    if (!strcmp(name, "dbname")) {
        config_data.dbname = strdup(value);
        return;
    }
    if (!strcmp(name, "chathost")) {
        config_data.chathost = strdup(value);
        return;
    }
    if (!strcmp(name, "svrkey")) {
        config_data.svrkey = strdup(value);
        return;
    }
    if (!strcmp(name, "min_client_version")) {
        config_data.min_client_version = atoi(value);
        return;
    }
    if (!strcmp(name, "new_dungeons")) {
        config_data.new_dungeons = atoi(value);
        return;
    }
    if (!strcmp(name, "party_pents")) {
        config_data.party_pents = atoi(value);
        return;
    }
    if (!strcmp(name, "dense_pents")) {
        config_data.dense_pents = atoi(value);
        return;
    }
    if (!strcmp(name, "lord_attacks")) {
        config_data.lord_attacks = atoi(value);
        return;
    }
    if (!strcmp(name, "hell_pents")) {
        config_data.hell_pents = atoi(value);
        return;
    }
    if (!strcmp(name, "mirror_cap")) {
        config_data.mirror_cap = atoi(value);
        return;
    }
    if (!strcmp(name, "class_picks")) {
        config_data.class_picks = atoi(value);
        return;
    }
    if (!strcmp(name, "crafts")) {
        config_data.crafts = atoi(value);
        return;
    }
    if (!strcmp(name, "no_skill_limit")) {
        config_data.no_skill_limit = atoi(value);
        return;
    }
    if (!strcmp(name, "test_server")) {
        config_data.test_server = atoi(value);
        return;
    }
    if (!strcmp(name, "hardcore")) {
        config_data.hardcore = atoi(value);
        return;
    }
    fprintf(stderr, "config_set: unknown name '%s'.\n", name);
    exit(1);
}

// accepts name = value
void config_string(char *buf) {
    char name[MAXNAME], value[MAXVALUE], *ptr, quote = 0, c;
    int n;

    for (ptr = buf; isspace(*ptr);) ptr++;
    if (*ptr == 0 || *ptr == '#') return; // ignore empty lines and comments

    if (*ptr == '"' || *ptr == '\'') quote = *ptr++;

    for (n = 0; n < MAXNAME; n++) {
        if (n == MAXNAME - 1) {
            fprintf(stderr, "config_set: name exceeds max length(%d).\n", MAXNAME);
            exit(1);
        }
        if (!ptr[n]) {
            fprintf(stderr, "config_set: input ends early when parsing name.\n");
            exit(1);
        }
        if (ptr[n] == '=' || isspace(ptr[n])) break;
        name[n] = tolower(ptr[n]);
    }
    name[n] = 0;
    ptr += n;

    while (isspace(*ptr)) ptr++;
    if (*ptr != '=') {
        fprintf(stderr, "config_set: missing '='.\n");
        exit(1);
    } else ptr++;
    while (isspace(*ptr)) ptr++;

    if (*ptr == '"' || *ptr == '\'') quote = *ptr++;

    for (n = 0; n < MAXVALUE; n++) {
        if (n == MAXVALUE - 1) {
            fprintf(stderr, "config_set: name exceeds max length(%d).\n", MAXVALUE);
            exit(1);
        }
        c = ptr[n];

        if (c == '\n') c = 0;
        if (!quote && isspace(c)) break;
        if (c == quote) break;

        if (!c) {
            if (quote) {
                fprintf(stderr, "config_set: value misses closing quotes..\n");
                exit(1);
            }
            break;
        }
        value[n] = ptr[n];
    }
    value[n] = 0;

    config_set_name(name, value);
}

void config_file(char *file, int isfailok) {
    FILE *fp;
    char buf[MAXLINE];

    if (!(fp = fopen(file, "r"))) {
        if (!isfailok) {
            fprintf(stderr, "Could not open config file '%s'.\n", file);
            exit(1);
        } else return;
    }

    while (fgets(buf, MAXLINE, fp))
        config_string(buf);

    fclose(fp);
}

void config_getenv(void) {
    char *tmp;

    if ((tmp = getenv("AS35_DBHOST"))) config_data.dbhost = tmp;
    if ((tmp = getenv("AS35_DBUSER"))) config_data.dbuser = tmp;
    if ((tmp = getenv("AS35_DBPASS"))) config_data.dbpass = tmp;
    if ((tmp = getenv("AS35_DBNAME"))) config_data.dbname = tmp;
    if ((tmp = getenv("AS35_CHATHOST"))) config_data.chathost = tmp;
    if ((tmp = getenv("AS35_SVRKEY"))) config_data.svrkey = tmp;
    if ((tmp = getenv("AS35_MIN_CLIENT_VERSION"))) config_data.min_client_version = atoi(tmp);
    if ((tmp = getenv("AS35_NEW_DUNGEONS"))) config_data.new_dungeons = atoi(tmp);
    if ((tmp = getenv("AS35_PARTY_PENTS"))) config_data.party_pents = atoi(tmp);
    if ((tmp = getenv("AS35_DENSE_PENTS"))) config_data.dense_pents = atoi(tmp);
    if ((tmp = getenv("AS35_LORD_ATTACKS"))) config_data.lord_attacks = atoi(tmp);
    if ((tmp = getenv("AS35_HELL_PENTS"))) config_data.hell_pents = atoi(tmp);
    if ((tmp = getenv("AS35_MIRROR_CAP"))) config_data.mirror_cap = atoi(tmp);
    if ((tmp = getenv("AS35_CLASS_PICKS"))) config_data.class_picks = atoi(tmp);
    if ((tmp = getenv("AS35_CRAFTS"))) config_data.crafts = atoi(tmp);
    if ((tmp = getenv("AS35_NO_SKILL_LIMIT"))) config_data.no_skill_limit = atoi(tmp);
    if ((tmp = getenv("AS35_TEST_SERVER"))) config_data.test_server = atoi(tmp);
    if ((tmp = getenv("AS35_HARDCORE"))) config_data.hardcore = atoi(tmp);
}
