/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Regeneration out of combat (Astonia 4). A player regenerates hp and mana
 * at the full rate, standing or walking, once he has been out of combat for
 * four seconds, ten after fighting another player. In combat: he hits or
 * casts at somebody, is hit or hit by a spell, or something is after him,
 * whether it sees him or not. Monsters keep the 3.5 rule (act_idle()), and
 * so does everybody's endurance.
 *
 * Nothing is searched for: every character has a mark that says until when
 * his regeneration waits. Whoever hits or hunts him pushes it forward, and
 * once a tick each player is paid if his mark has run out.
 *
 * regen.c has the pure rules (tests/unit/regen_test.c), regen_hook.c ties
 * them to the game.
 */

#ifndef REGEN_H
#define REGEN_H

#define REGEN_TIME_PVP (10 * TICKS) // the wait after fighting another player, REGEN_TIME is the other one

// A monster on its way to where it last saw you gives up after so long.
// It normally gives up by itself when it gets there; this is for the one
// that never does, for example because it keeps using a locked door.
#define REGEN_CHASE_UNSEEN (30 * TICKS)

#define REGEN_FREE 0 // out of combat, regenerating
#define REGEN_FIGHT 1 // in combat, or less than REGEN_TIME after
#define REGEN_PVP 2 // the same against players

struct regen_mark {
    int serial; // of the character it belongs to, numbers get reused
    int fight, pvp; // regeneration waits up to and including this tick
};

void regen_note(struct regen_mark *mark, int now, int pvp);

// whoever helps somebody in combat waits as long as he does. Taking his
// mark over instead of starting a new wait keeps two healers who help each
// other from holding themselves in combat for good.
void regen_note_help(struct regen_mark *helper, const struct regen_mark *friend_);

int regen_state(const struct regen_mark *mark, int now); // REGEN_FREE, ...

int regen_action_hostile(int action);
int regen_action_help(int action); // on somebody else, his number is in act1

// Is a monster that just started this action after its enemy? No if it runs
// away, stands there to regenerate or casts on itself: the enemy's wait
// starts right then. unseen: ticks since it last saw him.
int regen_action_chase(int action, int fleeing, int unseen);

int regen_per_tick(int skill); // points (POWERSCALE per hp or mana) for Regenerate or Meditate

// ----- regen_hook.c -----
void regen_reset(int cn); // logged in: no old marks, the usual wait
void regen_carry(int cn); // about to walk over a paired border: the marks go along in his save
void regen_arrive(int cn, int seam); // after regen_reset(): over a border the marks go on where they were
void regen_fight(int cn, int co); // cn did something hostile to co, 0: nobody did (a trap, poison)
void regen_chase(int cn, int co); // cn is after co
int regen_is_free(int cn); // out of combat
void regen_tick(int cn); // once a tick for every player
void regen_send(int nr); // EXT_SV_COMBAT, when it changed

#endif
