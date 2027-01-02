/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#ifndef LOSTCON_H
#define LOSTCON_H

struct lostcon_ppd {
    int autobless;
    int autoturn;

    int nomana;
    int nolife;
    int nocombo;
    int norecall;

    int maxlag;

    int nowarcry;
    int noshield;

    int autopulse;
    int nopulse;
};

#endif
