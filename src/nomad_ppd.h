/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#define MAXNOMAD 10

#define TM_TRIBE1 1
#define TM_TRIBE2 2
#define TM_TRIBE3 4

struct nomad_ppd {
    int nomad_state[MAXNOMAD];
    int nomad_win[MAXNOMAD];
    int open_roll1, open_roll2, open_roll3, open_bet;
    int tribe_member;
};

// what a nomad (CDR_NOMAD) keeps itself, DRD_NOMADDRIVER; nr says which one it is
struct nomad_data {
    int nr;
    int dice_skill, min_bet, max_bet;
    int lasttalk;

    int play_with;
    int play_timer;
    int bet;
    int my_throw;
    int max_loss;
};
