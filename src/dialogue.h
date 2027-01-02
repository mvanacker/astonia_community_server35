/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Dialogue window and quest markers (Astonia 4), see docs/dialogue.md for the
 * design and docs/protocol.md for the messages.
 *
 * dialogue_table.c: which states of an NPC belong to which quest, and the marker
 * that follows from them. dialogue.c: the window. It plays the NPC's own driver
 * and catches what it says, so there is no quest logic here.
 */

#ifndef DIALOGUE_H
#define DIALOGUE_H

// markers above heads, on the wire
#define DLG_MARK_NONE 0
#define DLG_MARK_QUEST 1 // has quest text the player hasn't heard: exclamation mark
#define DLG_MARK_HANDIN 2 // the quest can be handed in: question mark
#define DLG_MARK_WAITING 3 // the player is working on the quest
#define DLG_MARK_MERCHANT 4 // bag
#define DLG_MARK_USEFUL 5 // not a quest giver at the moment, but worth talking to

#define DLG_MARKF_LEVEL 1 // the quest is meant for a higher level

// why a window closed, on the wire
#define DLG_CLOSE_AWAY 1 // too far away
#define DLG_CLOSE_SIGHT 2 // they can't see each other
#define DLG_CLOSE_FIGHT 3 // the player got hurt
#define DLG_CLOSE_GONE 4 // the player or the NPC left or died
#define DLG_CLOSE_CHOICE 5 // farewell
#define DLG_CLOSE_TRADE 6 // it is a merchant, the store opens instead
#define DLG_CLOSE_BUSY 7 // the NPC is doing something else
#define DLG_CLOSE_NOTHING 8 // no window for this character: do what a click did before

// choice types, on the wire (for the client's icon)
#define DLG_CHOICE_WORD 1 // says a word to the NPC
#define DLG_CHOICE_GIVE 2 // hands over an item
#define DLG_CHOICE_AGAIN 3 // tell me again
#define DLG_CHOICE_REOPEN 4 // do an old quest again
#define DLG_CHOICE_OLDWORK 5 // shows the old quests to choose from
#define DLG_CHOICE_BYE 6

#define DLG_MAX_CHOICES 4

// Who an NPC is, for all functions below: its driver, or one of these where
// several people share one.
#define DLG_NOMAD 10000 // + their number, CDR_NOMAD
#define DLG_MONK 10100 // + 1 Gregor, 2 Johan, 3 Johnatan, 4 Tracy, CDR_ARKHATAMONK
#define DLG_RITUAL 10200 // Carlos when it is about the Imperial Vault, CDR_CARLOS is he about the staff
int dlg_id(int npc);
// The same, but for somebody with two quests at a time the one he talks about with cn now.
int dlg_topic(int cn, int npc);

struct dlg_quest {
    int driver; // of the NPC, see dlg_id()
    int qnr;
    int from; // first state that leads to the quest
    int open; // the state whose text starts the quest, the last one where a condition can hold it back
    int wait; // the quest is told, the NPC waits
    int last; // last state that belongs to the quest, if after wait
    int skip; // where the driver goes if the quest is done already, 0: it doesn't check
    int item; // IID of what is handed in, 0: nothing
    int give_from, give_to; // states in which the driver takes it
    int money; // silver, paid the first time only
    char *goal;
    char *reward; // besides exp and money
    char *give; // label of the choice that hands it in
};

// Has Logain in Cameron word from Aston for him, where the quests go on? state: what he heard from Logain.
#define ASTON_WORD_LEVEL 8
int dlg_aston_word(int cn, int state);

// The marker of character npc for player cn, and DLG_MARKF_ flags.
int dlg_marker(int cn, int npc, int *flags);

// The saved state cn has with this kind of NPC, NULL if the table doesn't know them.
int *dlg_state(int cn, int driver);
// When the NPC last saw cn (for greetings), NULL if it doesn't keep track.
int *dlg_seen_timer(int cn, int driver);

// Row nr of an NPC's quests, NULL after the last one.
const struct dlg_quest *dlg_quest_row(int driver, int nr);

// The row of this quest, NULL if nobody gives it.
const struct dlg_quest *dlg_quest_nr(int qnr);
// The row whose states include the one cn is in, NULL if none.
const struct dlg_quest *dlg_current(int cn, int driver);
// Does something else have to happen before the NPC talks about this quest?
int dlg_blocked(int cn, const struct dlg_quest *q);
// Can cn finish the quest by talking (no item to hand in)?
int dlg_ready(int cn, const struct dlg_quest *q);
// How far along cn is with the quest's goal.
void dlg_progress(int cn, const struct dlg_quest *q, int *have, int *need);

// One bit for each piece of a quest with several items that the NPC has, or with carried also that cn has with him.
int dlg_pieces(int cn, int qnr, int carried);
// Would the driver take the quest's item in this state?
int dlg_takes(const struct dlg_quest *q, int state);
// Quests with several items, and letters for somebody else's quest: IID number nr
// of what cn carries and the NPC would take now, 0 if there is none.
int dlg_handin(int cn, int driver, int nr, char **label);
// The item cn could hand over, 0 if there is none.
int dlg_carries(int cn, int ID);
// Where the NPC starts when told to tell a quest again.
int dlg_replay_start(const struct dlg_quest *q, int state);
// The state before an NPC's last line, to hear that line again, -1 if there is none.
int dlg_last_line(int driver, int state);
// Is that line a question or offer that stays open in the middle of a quest?
int dlg_question(int driver, int state);
// The word that makes an NPC without quests explain itself, NULL if they have no window.
char *dlg_opener(int driver);
// Something to ask for that the NPC doesn't mention: the label, and the word to say. NULL if nothing.
char *dlg_request(int cn, int driver, char **word);
// Does the NPC have stories to repeat in this state?
int dlg_stories(int driver, int state);

// ---- the window (dialogue.c) ----

struct dlg_session;

// A message from the client (EXT_CL_DIALOG).
void dialogue_receive(int nr, const unsigned char *data, int len);
// Once per tick for each player, before the map is sent. May remove the player.
void dialogue_tick(int nr);
// After the map: tell the client about changed markers.
void dialogue_send_markers(int nr);

// For the drivers: is NPC cn being played for player co right now? Then the
// pauses between lines and "busy with someone else" don't apply.
int dlg_talking(int cn, int co);

// Does NPC cn stay where he is, because a player has his window open? Until it is closed, for two minutes after the last
// click at most, and not if he was hurt since. secure_move_driver() asks, which takes everybody to his place for the hour.
int dlg_holds(int cn);
int dlg_subject(int cn, int npc); // dlg_topic(), but while a window plays the one it opened with: telling a quest again sets its state back
// For talk.c: cn says something. Returns 1 if it stays in the window.
int dlg_capture(int cn, const char *text);
// For talk.c: cn gets a system message.
void dlg_note(int cn, const char *text);

#endif
