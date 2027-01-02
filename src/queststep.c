/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The steps of every quest, see queststep.h.
 *
 * For each quest the first row that fits is the step. The last row of a quest has
 * no condition. One row is one line: tools/quests reads them too, to check every
 * place against the zone files and to find out in which part of its area it lies.
 *
 * A place is the exact spot if the quest's text tells where it is. Where looking
 * for it is the point of the quest it is a wide circle around where the text sends
 * the player. Riddles have a text and no place.
 */

#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "drdata.h"
#include "drvlib.h"
#include "tool.h"
#include "date.h"
#include "item_id.h"
#include "aston.h"
#include "exkordon.h"
#include "misc2_ppd.h"
#include "nomad_ppd.h"
#include "caligar_ppd.h"
#include "arkhata.h"
#include "questlog.h"
#include "dialogue.h"
#include "queststep.h"

// conditions
#define READY .ready = 1
#define STATE(d, a, b) .driver = (d), .from = (a), .to = (b)
#define WITH(i) .item = (i)
#define WITHOUT(i) .noitem = (i)
#define INAREA(a) .area = (a)
#define HOLY(n) .holy = (n)
#define ALWAYS .count = 0
#define COUNT .count = 1

// places
#define PERSON(d) {0, 0, 0, 0, 0, 0, (d), NULL}
#define SPOT(a, x, y, m) {(a), (x), (y), 0, 0, 0, 0, (m)}
#define AROUND(a, x, y, r, m) {(a), (x), (y), (r), 0, 0, 0, (m)}
#define ENTRY(a, x, y, m) {(a), (x), (y), 0, 0, QP_ENTRY, 0, (m)}
#define PIECE(n, a, x, y, r, m) {(a), (x), (y), (r), (n), 0, 0, (m)}
#define PIECEFOR(n, d) {0, 0, 0, 0, (n), 0, (d), NULL}

static const struct qperson people[] = {
    // clang-format off
    {CDR_JAMES, "James", 1, 122, 183, "ch=knight_castle_james"},
    {CDR_LYDIA, "Lydia", 1, 100, 129, "ch=knight_castle_lydia"},
    {CDR_GWENDYLON, "Gwendylon", 1, 100, 119, "ch=knight_castle_mage"},
    {CDR_YOAKIN, "Yoakin", 1, 134, 139, "ch=knight_castle_fighter"},
    {CDR_NOOK, "Nook", 1, 108, 126, "ch=knight_castle_nook"},
    {CDR_GUIWYNN, "Guiwynn", 1, 126, 90, "ch=mad_guiwynn"},
    {CDR_LOGAIN, "Logain", 1, 132, 89, "ch=mad_logain"},
    {CDR_RESKIN, "Reskin", 1, 126, 88, "ch=city_reskin"},
    {CDR_TERION, "Terion", 1, 130, 91, "ch=village_terion"},
    {CDR_SEYMOUR, "Seymour", 3, 212, 240, "ch=seymour"},
    {CDR_KELLY, "Kelly", 3, 165, 207, "ch=kelly"},
    {CDR_ASTRO2, "Gerassimo", 3, 181, 174, "ch=aston_wise_astro"},
    {CDR_SIRJONES, "Sir Jones", 3, 154, 232, "ch=aston_sir_jones"},
    {CDR_CARLOS, "Carlos", 3, 131, 172, "ch=aston_carlos"},
    {CDR_TWOSANWYN, "Sanwyn", 17, 54, 111, "ch=sanwyn"},
    {CDR_TWOTHIEFMASTER, "the guild master", 17, 232, 17, "ch=thiefmaster"},
    {CDR_TWOSKELLY, "the old governor", 17, 85, 42, "it=skel_raiser_governor"},
    {CDR_TWOALCHEMIST, "Cervik", 17, 51, 54, "ch=cervik"},
    {CDR_SWAMPCLARA, "Clara", 15, 232, 63, "ch=clara"},
    {CDR_FORESTWILLIAM, "William", 16, 182, 125, "ch=william"},
    {CDR_FORESTHERMIT, "the hermit", 16, 25, 113, "ch=hermit"},
    {CDR_SMUGGLECOM, "the commander", 26, 127, 107, "ch=commander"},
    {CDR_ROUVEN, "Rouven", 26, 67, 225, "ch=vault_rouven"},
    {CDR_ARISTOCRAT, "the aristocrat", 28, 195, 231, "ch=ws_aristocrat"},
    {CDR_YOATIN, "Yoatin", 28, 137, 233, "ch=ws_yoatin"},
    {CDR_COUNTBRAN, "Count Brannington", 29, 195, 176, "ch=count_brannington"},
    {CDR_BRENNETHBRAN, "Brenneth", 29, 3, 27, "ch=brenneth"},
    {CDR_SPIRITBRAN, "the spirit", 29, 96, 99, "ch=ancestral_spirit"},
    {CDR_BROKLIN, "Broklin", 29, 19, 4, "ch=ws_broklin"},
    {CDR_GUARDBRAN, "the guard", 29, 192, 226, "ch=guard"},
    {DLG_NOMAD + 1, "Kalanur", 19, 229, 236, "ch=nomad1"},
    {DLG_NOMAD + 4, "Kir Laas", 19, 223, 13, "ch=monk1"},
    {DLG_NOMAD + 5, "Kir Garan", 19, 204, 11, "ch=monk2"},
    {CDR_CALIGARGLORI, "Glori", 36, 87, 123, "ch=carmin_glori"},
    {CDR_CALIGARARQUIN, "Arquin", 36, 90, 131, "ch=carmin_library_guard"},
    {CDR_CALIGARSMITH, "the blacksmith", 36, 89, 161, "ch=carmin_blacksmith"},
    {CDR_CALIGARHOMDEN, "Homden", 36, 27, 42, "ch=carmin_mage_homden"},
    {CDR_RAMMY, "Rammy", 37, 98, 63, "ch=rammy"},
    {CDR_JAZ, "Jaz", 37, 21, 37, "ch=jaz"},
    {CDR_FIONA, "Queen Fiona", 37, 15, 233, "ch=queen_fiona"},
    {CDR_RAMIN, "Ramin", 37, 36, 27, "ch=armin"},
    {DLG_MONK + 1, "Gregor", 37, 6, 49, "ch=monk_gregor"},
    {DLG_MONK + 2, "Johan", 37, 18, 54, "ch=monk_johan"},
    {DLG_MONK + 3, "Johnatan", 37, 17, 67, "ch=monk_johnatan"},
    {DLG_MONK + 4, "Tracy", 37, 5, 63, "ch=librarian_tracy"},
    {CDR_CAPTAIN, "the captain", 37, 136, 116, "ch=fortress_captain"},
    {CDR_JUDGE, "the judge", 37, 131, 24, "ch=judge"},
    {CDR_JADA, "Jada", 37, 23, 37, "ch=jada"},
    {CDR_POTMAKER, "the pot maker", 37, 42, 18, "ch=pot_maker"},
    {CDR_HUNTER, "the hunter", 37, 154, 194, "ch=hunter"},
    {CDR_THAIPAN, "Thai Pan", 37, 96, 131, "ch=buddah_monk"},
    {CDR_TRAINER, "the trainer", 37, 6, 245, "ch=training_monster"},
    {CDR_ARKHATACLERK, "the clerk", 37, 198, 153, "ch=clerk_clerk"},
    // clang-format on
};

static const struct qstep steps[] = {
    // clang-format off
    // Cameron
    {0, READY, .text = "Bring the potion to Lydia in the mage's tower.", .place = {PERSON(CDR_LYDIA)}},
    {0, STATE(CDR_LYDIA, 0, 0), .text = "Visit Lydia in the mage's tower and ask how she is.", .place = {PERSON(CDR_LYDIA)}},
    {0, ALWAYS, .text = "Get Lydia's potion back from the thieves in the west.", .place = {AROUND(1, 82, 156, 14, "ch=wood_thief")}},
    {1, READY, .text = "Bring the skull to Gwendylon.", .place = {PERSON(CDR_GWENDYLON)}},
    {1, ALWAYS, .text = "Search the old ruin south-east of the mage's tower for something magical.", .place = {AROUND(1, 172, 143, 30, "ch=skeleton_maze_skelly_skull")}},
    {2, READY, .text = "Bring the second skull to Gwendylon.", .place = {PERSON(CDR_GWENDYLON)}},
    {2, STATE(CDR_TERION, 0, 3), .text = "Ask in the tavern about the skeletons in the forest.", .place = {PERSON(CDR_TERION)}},
    {2, ALWAYS, .text = "Find the skeletons near the small path west of the tavern.", .place = {AROUND(1, 80, 84, 20, "ch=wood_skelly_key1")}},
    {3, READY, .text = "Bring the third skull to Gwendylon.", .place = {PERSON(CDR_GWENDYLON)}},
    {3, STATE(CDR_TERION, 0, 5), .text = "Find the skull with the green jewel. Terion in the tavern might know of more ruins.", .place = {PERSON(CDR_TERION)}},
    {3, ALWAYS, .text = "Search the old ruins near Yoakin's house for the skull with the green jewel.", .place = {AROUND(1, 138, 138, 14, "it=mage_teleport")}},
    {4, READY, .text = "Bring the last skull to Gwendylon.", .place = {PERSON(CDR_GWENDYLON)}},
    {4, ALWAYS, .text = "Find the foul magician, who hides somewhere in the mage's tower, and kill him.", .place = {AROUND(1, 108, 119, 20, "it=knight_teleport")}},
    {5, READY, .text = "Bring the bear's teeth to Yoakin.", .place = {PERSON(CDR_YOAKIN)}},
    {5, ALWAYS, .text = "Kill the huge bear on the path to the city.", .place = {AROUND(1, 34, 28, 30, "ch=south_wood_mama_bear")}},
    {6, READY, .text = "Bring the cap back to Nook.", .place = {PERSON(CDR_NOOK)}},
    {6, ALWAYS, .text = "Hide behind the Brotherhood of Knights at midnight and follow the robber to his hideout.", .place = {AROUND(1, 145, 72, 6, "ch=mad_knight")}},
    {7, READY, .text = "Bring the strange potion to Guiwynn.", .place = {PERSON(CDR_GUIWYNN)}},
    {7, ALWAYS, .text = "Search the Order of Mages for what drove them mad.", .place = {AROUND(1, 178, 100, 28, "ch=mad_mage_potion")}},
    {8, READY, .text = "Bring the recipe to Guiwynn.", .place = {PERSON(CDR_GUIWYNN)}},
    {8, ALWAYS, .text = "Search the Order of Mages for the recipe of the potion.", .place = {AROUND(1, 178, 100, 28, "ch=mad_mage_note")}},
    {9, READY, .text = "Bring the note to Logain.", .place = {PERSON(CDR_LOGAIN)}},
    {9, ALWAYS, .text = "Find out in the Brotherhood of Knights who made their potions.", .place = {AROUND(1, 158, 68, 20, "ch=mad_knight_note2")}},
    {17, READY, .text = "Tell Reskin that the guild master won't trouble him again.", .place = {PERSON(CDR_RESKIN)}},
    {17, ALWAYS, .text = "Deal with the master of the thieves behind the fake wall in the tavern.", .place = {AROUND(1, 162, 250, 6, "ch=guild_master"), ENTRY(1, 108, 92, "it=city_teleport5")}},

    // Aston and below
    {10, READY, .text = "Bring the strange skull to Seymour.", .place = {PERSON(CDR_SEYMOUR)}},
    {10, STATE(CDR_SEYMOUR, 0, 0), .text = "Follow the road through the north-western woods to Aston and speak to Seymour.", .place = {PERSON(CDR_SEYMOUR)}},
    {10, ALWAYS, .text = "Search Loisan's house in Cameron, next to the tavern, and what lies below it.", .place = {AROUND(1, 119, 107, 4, "ch=mad_skelly_speller"), AROUND(2, 50, 45, 50, "ch=standard_baddy")}},
    {11, READY, .text = "Bring the silver skull to Seymour.", .place = {PERSON(CDR_SEYMOUR)}},
    {11, ALWAYS, .text = "Search Loisan's house in Aston, on the western side of Seymour's street, for a silver skull.", .place = {ENTRY(3, 194, 250, "it=link_loisan_below"), AROUND(2, 60, 80, 65, "it=shrine3")}},
    {12, READY, .text = "Bring the note to Seymour.", .place = {PERSON(CDR_SEYMOUR)}},
    {12, ALWAYS, .text = "Find Loisan, or proof of where he is, below his house in Aston.", .place = {ENTRY(3, 194, 250, "it=link_loisan_below"), AROUND(2, 90, 75, 45, "it=loisan_chest5")}},
    {13, READY, .text = "Bring the creeper's head to Kelly.", .place = {PERSON(CDR_KELLY)}},
    {13, ALWAYS, .text = "Slay the huge stone creeper in the depths below the park.", .place = {ENTRY(3, 195, 120, "it=link_creeper_below"), AROUND(2, 75, 155, 50, "ch=evil_two")}},
    {14, READY, COUNT, .text = "Report the shrines to Kelly.", .place = {PERSON(CDR_KELLY)}},
    {14, COUNT, .text = "Find the shrines in the underground park and report to Kelly. One is enough to begin with.", .place = {ENTRY(3, 222, 214, "it=link_park_below"), AROUND(2, 160, 145, 85, "it=park_shrine2")}},
    {15, READY, .text = "Report to Kelly that Clara is well.", .place = {PERSON(CDR_KELLY)}},
    {15, ALWAYS, .text = "Find Clara at the outpost in the swamp north of Aston.", .place = {PERSON(CDR_SWAMPCLARA)}},
    {16, READY, .text = "Bring the notes to Gerassimo.", .place = {PERSON(CDR_ASTRO2)}},
    {16, ALWAYS, .text = "Get the astronomer's notes back from the creatures that came into the garden.", .place = {ENTRY(3, 208, 168, "it=link_moony_below"), AROUND(2, 60, 215, 45, "ch=moony_note")}},
    {18, STATE(CDR_SIRJONES, 0, 7), .text = "Speak to Sir Jones, inside his house.", .place = {PERSON(CDR_SIRJONES)}},
    {18, ALWAYS, .text = "Slay the toughest creature in the crypt below the graveyard.", .place = {ENTRY(3, 82, 180, "it=link_crypt_below"), AROUND(2, 222, 155, 65, "ch=strong_vampire")}},
    {19, ALWAYS, .text = "Find the lair of the even tougher creature: through the wall in the western corner of the Vampire Lord's room.", .place = {ENTRY(3, 82, 180, "it=link_crypt_below"), AROUND(2, 232, 123, 5, "it=sun3_chest39")}},
    {20, READY, .text = "Bring the staff to Carlos.", .place = {PERSON(CDR_CARLOS)}},
    {20, ALWAYS, .text = "Find the staff below the crypt. Carlos' key opens the door to the stairs.", .place = {ENTRY(2, 230, 3, "it=link_dragron_breath"), AROUND(26, 90, 28, 85, "ch=breath_of_death_staff")}},
    {61, READY, .text = "Bring the scroll with the ritual to Carlos.", .place = {PERSON(CDR_CARLOS)}},
    {61, STATE(CDR_ROUVEN, 0, 0), .text = "Talk to Rouven in the Imperial Vault, down the stairs next door to Carlos.", .place = {PERSON(CDR_ROUVEN)}},
    {61, STATE(CDR_ROUVEN, 1, 5), .text = "Help Rouven first, he has the key to the treasury: find out what drove the guards mad.", .place = {AROUND(26, 60, 146, 20, "it=vault_skulls")}},
    {61, STATE(CDR_ROUVEN, 8, 10), WITHOUT(IID_VAULT_JOURNAL), .text = "Help Rouven first, he has the key to the treasury: find the journal of Seyan I.", .place = {AROUND(26, 98, 170, 30, "it=vault_shelf2")}},
    {61, STATE(CDR_ROUVEN, 6, 12), .text = "Hear what Rouven says. He has the key to the treasury.", .place = {PERSON(CDR_ROUVEN)}},
    {61, WITHOUT(IID_VAULT_KEY1), .text = "Ask Rouven for another key to the treasury.", .place = {PERSON(CDR_ROUVEN)}},
    {61, WITHOUT(IID_VAULT_KEY2), .text = "Take the second key from the officer in the treasury behind Rouven.", .place = {AROUND(26, 67, 176, 4, "ch=vault_guard2")}},
    {61, ALWAYS, .text = "Search the shelves in the emperor's own vault for the scroll.", .place = {AROUND(26, 62, 188, 2, "it=vault_shelf3")}},
    {62, READY, .text = "Tell Rouven of the demons and the burning skulls.", .place = {PERSON(CDR_ROUVEN)}},
    {62, ALWAYS, .text = "Find out what drove the guards mad. It began in the armory, through the left door.", .place = {AROUND(26, 60, 146, 20, "it=vault_skulls")}},
    {63, READY, .text = "Bring the journal of Seyan I to Rouven.", .place = {PERSON(CDR_ROUVEN)}},
    {63, ALWAYS, .text = "Search the shelves of the archives, through the right door, for the journal of Seyan I.", .place = {AROUND(26, 98, 170, 30, "it=vault_shelf2")}},
    {35, READY, .text = "Bring the contraband book to the commander.", .place = {PERSON(CDR_SMUGGLECOM)}},
    {35, ALWAYS, .text = "Find the contraband book of the smugglers.", .place = {AROUND(26, 60, 88, 50, "chest=72")}},
    {36, READY, COUNT, .text = "Bring the contraband to the commander.", .place = {PERSON(CDR_SMUGGLECOM)}},
    {36, COUNT, .text = "Take the pearls, the ring, the cape and the necklace from the smugglers.", .place = {AROUND(26, 60, 88, 50, "ch=smuggler")}},
    {37, READY, .text = "Tell the commander that the smugglers have lost their leader.", .place = {PERSON(CDR_SMUGGLECOM)}},
    {37, ALWAYS, .text = "Kill the leader of the smugglers.", .place = {AROUND(26, 30, 70, 30, "ch=smuggle_leader")}},

    // the swamp and the forest
    {21, READY, .text = "Tell Clara that the huge beast is dead.", .place = {PERSON(CDR_SWAMPCLARA)}},
    {21, STATE(CDR_SWAMPCLARA, 12, 13), HOLY(36), .text = "Slay the huge swamp beast with your holy weapon.", .place = {AROUND(15, 110, 30, 35, "ch=swamp_king")}},
    {21, HOLY(36), .text = "Show your holy weapon to Clara.", .place = {PERSON(CDR_SWAMPCLARA)}},
    {21, HOLY(1), COUNT, .text = "Perform the ritual in all three stone circles in the swamp.", .place = {AROUND(15, 120, 125, 85, "ch=swamp27")}},
    {21, ALWAYS, .text = "Find out how to hurt the huge swamp beast. A man lived with the beasts north-east of the camp.", .place = {AROUND(15, 238, 14, 16, "it=swamp_book1")}},
    {22, STATE(CDR_FORESTIMP, 0, 1), .text = "Go east, then north-east, to the bears: somebody is waiting there.", .place = {AROUND(16, 235, 20, 12, "ch=imp")}},
    {22, STATE(CDR_FORESTIMP, 2, 2), COUNT, .text = "Kill bears for the imp.", .place = {AROUND(16, 235, 22, 16, "ch=bear35")}},
    {22, ALWAYS, .text = "The bears are dead. Go back to the imp.", .place = {AROUND(16, 234, 17, 6, "ch=imp")}},
    {23, READY, .text = "Bring the praying mantis to William.", .place = {PERSON(CDR_FORESTWILLIAM)}},
    {23, ALWAYS, .text = "Hunt a praying mantis in the northern corner of the forest.", .place = {AROUND(16, 24, 22, 24, "ch=mantiss36")}},
    {24, READY, .text = "Tell the hermit that the spider queen is dead.", .place = {PERSON(CDR_FORESTHERMIT)}},
    {24, HOLY(38), .text = "Slay the spider queen with your holy weapon.", .place = {AROUND(16, 16, 238, 14, "ch=spider38")}},
    {24, HOLY(1), .text = "Make your holy weapon stronger: there is a stone circle east of the skeleton ruin.", .place = {AROUND(16, 176, 196, 24, "ch=wolf33")}},
    {24, ALWAYS, .text = "Get a holy weapon for the spider queen. Clara in the swamp knows something about them.", .place = {PERSON(CDR_SWAMPCLARA)}},

    // Exkordon
    {25, READY, COUNT, .text = "Hear what the guild master says about the robbers you killed.", .place = {PERSON(CDR_TWOTHIEFMASTER)}},
    {25, COUNT, .text = "Kill robbers in the eastern part of Exkordon, then tell the guild master that you are done.", .place = {AROUND(17, 140, 35, 45, "ch=robber1")}},
    {26, READY, .text = "Tell the guild master about the fire.", .place = {PERSON(CDR_TWOTHIEFMASTER)}},
    {26, ALWAYS, .text = "Burn the barrels in the store next to the governor's palace.", .place = {AROUND(17, 81, 12, 8, "it=barrel")}},
    {27, READY, .text = "Bring the agreement to the guild master.", .place = {PERSON(CDR_TWOTHIEFMASTER)}},
    {27, ALWAYS, .text = "Search Culd's shop, close to the governor's palace, for the merchants' agreement. Better go at night.", .place = {AROUND(17, 60, 60, 4, "it=drawer_note4")}},
    {28, READY, .text = "Bring the golden lockpick to the guild master.", .place = {PERSON(CDR_TWOTHIEFMASTER)}},
    {28, ALWAYS, .text = "Find the golden lockpick in the sewers, close to the Greenling King.", .place = {AROUND(17, 203, 32, 15, "ch=ratling5")}},
    {29, READY, COUNT, .text = "Bring the papers to Sanwyn.", .place = {PERSON(CDR_TWOSANWYN)}},
    {29, COUNT, .text = "Find papers in the governor's palace that show his dirty hands. The thieves guild can help you to get in.", .place = {AROUND(17, 30, 20, 28, "it=drawer_note1")}},
    {30, READY, .text = "Bring the cross to the old governor.", .place = {PERSON(CDR_TWOSKELLY)}},
    {30, ALWAYS, .text = "Pass the green, go to the red and find the old governor's cross.", .place = {ENTRY(17, 87, 41, "it=skelly_hole"), AROUND(17, 60, 222, 32, "ch=red_skeleton_cross")}},
    {31, READY, .text = "Bring the poison to Cervik.", .place = {PERSON(CDR_TWOALCHEMIST)}},
    {31, ALWAYS, .text = "Get the poison of a bright red spider in the ancients' plantage.", .place = {ENTRY(17, 59, 103, "it=spider_hole"), AROUND(17, 120, 220, 42, "ch=mean_spider")}},

    // the forest of Brannington and the town
    {38, READY, .text = "Bring the amulet to the aristocrat.", .place = {PERSON(CDR_ARISTOCRAT)}},
    {38, ALWAYS, .text = "Find the amulet among the creatures of the large lake in the north.", .place = {AROUND(28, 200, 75, 30, "ch=ws_lake_beast_boss")}},
    {39, READY, .text = "Bring the bear's head to Yoatin.", .place = {PERSON(CDR_YOATIN)}},
    {39, ALWAYS, .text = "Find and slay the bear that killed the family's son. The forest is full of bears.", .place = {AROUND(28, 80, 210, 50, "ch=ws_forest_bear_strong_quest")}},
    {40, READY, COUNT, .text = "Bring the jewels to Count Brannington.", .place = {PERSON(CDR_COUNTBRAN)}},
    {40, COUNT, .text = "Get the family's jewels back from the three thief mages.", .place = {PIECE(1, 29, 90, 228, 26, "chest=78"), PIECE(2, 29, 96, 130, 26, "chest=80"), PIECE(3, 29, 150, 82, 26, "chest=82")}},
    {41, READY, .text = "Bring the dagger to Brenneth.", .place = {PERSON(CDR_BRENNETHBRAN)}},
    {41, ALWAYS, .text = "Find something of Brenneth's among the grolms.", .place = {AROUND(29, 212, 40, 30, "it=grolmtrap1")}},
    {42, READY, .text = "Bring the potion to Brenneth.", .place = {PERSON(CDR_BRENNETHBRAN)}},
    {42, ALWAYS, .text = "Look for more of Brenneth's things, maybe where the thief mages hide.", .place = {AROUND(29, 90, 228, 26, "chest=77")}},
    {43, READY, .text = "Bring the journal to Brenneth.", .place = {PERSON(CDR_BRENNETHBRAN)}},
    {43, ALWAYS, .text = "Find out why Brenneth carried poison. Somebody below the thief mages may have written it down.", .place = {AROUND(29, 150, 82, 26, "it=necromancer_stair_down")}},
    {44, READY, .text = "Bring the Holy Relic to the spirit.", .place = {PERSON(CDR_SPIRITBRAN)}},
    {44, WITHOUT(IID_STAFF_MAUSOLEUMKEY1), .text = "Ask Count Brannington for the keys to the crypt. He wants his jewels back first.", .place = {PERSON(CDR_COUNTBRAN)}},
    {44, ALWAYS, .text = "Take the Holy Relic from the necromancer in the crypt.", .place = {ENTRY(29, 194, 158, "it=abandoned_halls_stair_down"), AROUND(29, 75, 40, 40, "ch=necromancer")}},
    {45, READY, .text = "Bring the pickaxe to Broklin.", .place = {PERSON(CDR_BROKLIN)}},
    {45, ALWAYS, .text = "Get Broklin's pickaxe back from the robbers. One of the shopkeepers might be with them.", .place = {AROUND(28, 222, 225, 30, "chest=85")}},
    {46, ALWAYS, .text = "Find the head robber and kill him. Start in the sewers under the town.", .place = {ENTRY(29, 169, 190, "it=to_ws_robber"), AROUND(28, 215, 205, 50, "ch=aston_robber_boss")}},
    {64, READY, .text = "Tell the guard who lives in the mountains.", .place = {PERSON(CDR_GUARDBRAN)}},
    {64, ALWAYS, .text = "Find out who lives in the mountains above the mines.", .place = {AROUND(29, 92, 235, 30, "it=link_arkhata")}},

    // the nomad plains
    {32, READY, COUNT, .text = "Bring the salt to Kalanur.", .place = {PERSON(DLG_NOMAD + 1)}},
    {32, WITH(IID_AREA19_WOLFSSKIN), COUNT, .text = "Trade your wolf skins for salt with Kalanur.", .place = {PERSON(DLG_NOMAD + 1)}},
    {32, WITH(IID_AREA19_WOLFSSKIN2), COUNT, .text = "Trade your white wolf skins for salt with Kalanur.", .place = {PERSON(DLG_NOMAD + 1)}},
    {32, COUNT, .text = "Collect 100 ounces of salt. Kalanur gives salt for wolf skins.", .place = {AROUND(19, 220, 185, 32, "ch=wolf2")}},
    {33, READY, .text = "Bring the letter to Kir Laas.", .place = {PERSON(DLG_NOMAD + 4)}},
    {33, ALWAYS, .text = "Find out what happened to brother Sarkilar in the mountain.", .place = {AROUND(19, 95, 85, 40, "it=gate_to_underground")}},
    {34, READY, .text = "Bring the golden statue to Kir Garan.", .place = {PERSON(DLG_NOMAD + 5)}},
    {34, STATE(DLG_NOMAD + 1, 0, 8), .text = "The nomads don't trade with strangers. Join Kalanur's tribe first.", .place = {PERSON(DLG_NOMAD + 1)}},
    {34, ALWAYS, .text = "Buy a golden statue of Kir from one of the nomads, for 10,000 ounces of salt.", .place = {AROUND(19, 50, 135, 14, "ch=nomad6")}},

    // Caligar
    {54, INAREA(36), .text = "Find Glori, who collects information on Caligar.", .place = {PERSON(CDR_CALIGARGLORI)}},
    {54, WITHOUT(IID_CALIGARLETTER), .text = "Ask Kelly for her letter to Gwendylon.", .place = {PERSON(CDR_KELLY)}},
    {54, ALWAYS, .text = "Give Kelly's letter to Gwendylon. He will send you to Caligar.", .place = {PERSON(CDR_GWENDYLON)}},
    {60, READY, .text = "Bring the plaque to Kelly.", .place = {PERSON(CDR_KELLY)}},
    {60, STATE(CDR_CALIGARGLORI, 0, 16), INAREA(36), .text = "Help Glori to find a way to the plaque.", .place = {PERSON(CDR_CALIGARGLORI)}},
    {60, STATE(CDR_CALIGARGLORI, 0, 16), .text = "Give Kelly's letter to Gwendylon and help Glori in Caligar.", .place = {PERSON(CDR_GWENDYLON)}},
    {60, STATE(CDR_CALIGARHOMDEN, 0, 8), .text = "Ask Homden in the forest of Caligar where the plaque is.", .place = {PERSON(CDR_CALIGARHOMDEN)}},
    {60, ALWAYS, .text = "Go down the hole in the north of Caligar's forest, through the palace, and take the plaque from the chest on its last floor.", .place = {ENTRY(36, 6, 6, "it=caligar_hole_underground"), AROUND(36, 6, 6, 2, "it=caligar_hole_underground")}},
    {55, READY, COUNT, .text = "Tell Glori how the minions fight.", .place = {PERSON(CDR_CALIGARGLORI)}},
    {55, COUNT, .text = "Watch the minions in the three training facilities in the east.", .place = {PIECE(1, 36, 136, 124, 1, "it=training_trap1"), PIECE(2, 36, 150, 152, 1, "it=training_trap3"), PIECE(3, 36, 150, 123, 1, "it=training_trap2")}},
    {56, READY, COUNT, .text = "Bring the obelisks to Glori.", .place = {PERSON(CDR_CALIGARGLORI)}},
    {56, COUNT, .text = "Search the dungeons below Caligar. One is below a trader's shop, the others are hidden in the town.", .place = {PIECE(2, 36, 190, 127, 8, "it=caligar_hole_dungeon1"), PIECE(1, 36, 120, 210, 30, "it=caligar_hole_dungeon2"), PIECE(3, 36, 100, 180, 25, "it=caligar_hole_dungeon3")}},
    {57, READY, COUNT, .text = "Bring the key parts to Glori.", .place = {PERSON(CDR_CALIGARGLORI)}},
    {57, STATE(CDR_CALIGARARQUIN, 0, 0), COUNT, .text = "Ask Arquin, outside the library, what the obelisks are for.", .place = {PERSON(CDR_CALIGARARQUIN)}},
    {57, COUNT, .text = "Use the obelisks on the gates in the training facilities and find the three parts of the key.", .place = {PIECE(1, 36, 126, 122, 6, "has=caligar_skel_training_keyp"), PIECE(2, 36, 157, 160, 6, "has=caligar_zomb_training_keyp"), PIECE(3, 36, 164, 123, 6, "has=caligar_vamp_training_keyp")}},
    {58, READY, .text = "Show the forged key to Glori.", .place = {PERSON(CDR_CALIGARGLORI)}},
    {58, ALWAYS, .text = "Have the blacksmith south-west of the library forge the parts into one key, for 5,000 gold.", .place = {PERSON(CDR_CALIGARSMITH)}},
    {59, READY, .text = "Bring the ring to Homden.", .place = {PERSON(CDR_CALIGARHOMDEN)}},
    {59, ALWAYS, .text = "Get Homden's ring back from the amazons. Start in the cave to the east.", .place = {ENTRY(36, 139, 6, "it=amazon_den_hole"), AROUND(36, 222, 215, 36, "chest=111")}},

    // Arkhata
    {65, READY, .text = "Bring the crown to Rammy.", .place = {PERSON(CDR_RAMMY)}},
    {65, ALWAYS, .text = "Get Rammy's crown back from the bandits, south past the fortress.", .place = {AROUND(37, 232, 212, 38, "ch=bandit_boss")}},
    {71, READY, COUNT, .text = "Tell Rammy that the fortress is open.", .place = {PERSON(CDR_RAMMY)}},
    {71, STATE(CDR_CAPTAIN, 0, 3), .text = "Bring Rammy's letter to the captain in the fortress.", .place = {PERSON(CDR_CAPTAIN)}},
    {71, STATE(CDR_JUDGE, 0, 4), .text = "Ask the judge to write the letters for the fortress.", .place = {PERSON(CDR_JUDGE)}},
    {71, COUNT, .text = "Bring the judge's letters to Ramin, Count Brannington and the captain.", .place = {PIECEFOR(1, CDR_RAMIN), PIECEFOR(2, CDR_COUNTBRAN), PIECEFOR(3, CDR_CAPTAIN)}},
    {66, READY, .text = "Bring the bracelet to Jaz.", .place = {PERSON(CDR_JAZ)}},
    {66, ALWAYS, .text = "Cross the bridge to the north-east and take Jaz's bracelet back from the Knogers in the hut.", .place = {ENTRY(37, 80, 32, "it=stairs__down"), AROUND(37, 128, 16, 34, "ch=knoger_lord")}},
    {67, READY, .text = "Bring the ring to Queen Fiona.", .place = {PERSON(CDR_FIONA)}},
    {67, ALWAYS, .text = "Find Queen Fiona's ring in the vampire lair, on the cemetery east of the Knogers.", .place = {AROUND(37, 216, 22, 24, "ch=vampire_boss")}},
    {68, ALWAYS, .text = "Go down the hole in the trader's bedroom and destroy everything that lives there.", .place = {ENTRY(37, 34, 3, "it=shop_hole"), AROUND(37, 222, 30, 42, "ch=skeleton_boss")}},
    {69, READY, WITH(IID_ARKHATA_MONKPART1), COUNT, .text = "Give Gregor his part of the key.", .place = {PERSON(DLG_MONK + 1)}},
    {69, READY, WITH(IID_ARKHATA_MONKPART3), COUNT, .text = "Give Johan his part of the key.", .place = {PERSON(DLG_MONK + 2)}},
    {69, READY, WITH(IID_ARKHATA_MONKPART2), COUNT, .text = "Give Johnatan his part of the key.", .place = {PERSON(DLG_MONK + 3)}},
    {69, COUNT, .text = "Find the three parts of the library's key in the old building across the bridge, south-west of the library.", .place = {ENTRY(37, 108, 168, "it=big_room_tele1"), AROUND(37, 112, 200, 9, "ch=skelly_lord")}},
    {70, ALWAYS, .text = "Slay the huge book eater. The way to him begins in the southern corner of the library.", .place = {AROUND(37, 30, 67, 2, "it=creeper_hole")}},
    {78, STATE(DLG_MONK + 3, 29, 99), .text = "Somewhere in the mountains lives the smith's father. Tell him about his grandson.", .place = {AROUND(37, 226, 112, 20, "it=father_hole")}},
    {78, READY, .text = "Bring the dictionary to Johnatan.", .place = {PERSON(DLG_MONK + 3)}},
    {78, ALWAYS, .text = "Find somebody of dwarf blood who can help with the language: a smith above ground who asks a ridiculous price."},
    {72, READY, .text = "Bring the blade to Jada.", .place = {PERSON(CDR_JADA)}},
    {72, ALWAYS, .text = "Go down the hole in Jada's house and find the source of the evil below the fortress.", .place = {ENTRY(37, 26, 41, "it=mine_quest_hole"), AROUND(37, 130, 242, 42, "chest=113")}},
    {73, READY, .text = "Bring the pot to the pot maker.", .place = {PERSON(CDR_POTMAKER)}},
    {73, STATE(CDR_HUNTER, 0, 2), .text = "Search the forest south of Thai Pan's temple for the stolen pot.", .place = {AROUND(37, 140, 185, 30, "ch=hunter")}},
    {73, ALWAYS, .text = "Find the stolen pot. The hunter heard the strangest noises from the bandits' hideout.", .place = {AROUND(37, 232, 212, 38, "it=ice_tele_to_ice")}},
    {74, READY, .text = "Bring the scroll to Thai Pan.", .place = {PERSON(CDR_THAIPAN)}},
    {74, ALWAYS, .text = "Find the ancient scroll in the ruins on the shore north of Thai Pan's temple.", .place = {AROUND(37, 50, 108, 18, "it=holy_pool")}},
    {75, READY, .text = "Tell the trainer that the student is free.", .place = {PERSON(CDR_TRAINER)}},
    {75, WITH(IID_ARKHATA_IRONPOTION), .text = "Open the student's cage.", .place = {AROUND(37, 81, 241, 3, "it=golem_useable_cage")}},
    {75, STATE(CDR_KIDNAPPEE, 2, 3), .text = "Take the secret of the cage from the leader of the gang.", .place = {AROUND(37, 94, 241, 6, "ch=gang_leader")}},
    {75, ALWAYS, .text = "Find the student in the gang's guild, east of the academy.", .place = {AROUND(37, 85, 232, 24, "ch=gang_member")}},
    {76, READY, COUNT, .text = "Bring the notes to the clerk before the time is over.", .place = {PERSON(CDR_ARKHATACLERK)}},
    {76, STATE(CDR_ARKHATACLERK, 5, 5), COUNT, .text = "Find the three stolen notes within three hours, Astonia time.", .place = {AROUND(37, 25, 128, 22, "has=forterss_quest_note1")}},
    {76, ALWAYS, .text = "Tell the clerk in the fortress that you are ready to find the traitors.", .place = {PERSON(CDR_ARKHATACLERK)}},
    {77, READY, .text = "Bring the harpy's skin to the hunter.", .place = {PERSON(CDR_HUNTER)}},
    {77, ALWAYS, .text = "Find and slay the blue harpy. It moves over a vast territory.", .place = {AROUND(37, 130, 185, 40, "ch=harpy_blue")}},
    // clang-format on
};

const struct qstep *qstep_row(int nr) {
    return nr >= 0 && nr < (int)ARRAYSIZE(steps) ? steps + nr : NULL;
}

const struct qperson *qstep_person(int nr) {
    return nr >= 0 && nr < (int)ARRAYSIZE(people) ? people + nr : NULL;
}

int qstep_pieces(int cn, int qnr, int carried) {
    struct caligar_ppd *cal;
    struct arkhata_ppd *ark;
    struct area3_ppd *a3;

    switch (qnr) {
    case 14:
        if (!(a3 = set_data(cn, DRD_AREA3_PPD, sizeof(struct area3_ppd)))) return 0;
        return (a3->kelly_found1 ? 1 : 0) | (a3->kelly_found2 ? 2 : 0) | (a3->kelly_found3 ? 4 : 0);
    case 55:
        return (cal = set_data(cn, DRD_CALIGAR_PPD, sizeof(struct caligar_ppd))) ? cal->watch_flag & 7 : 0;
    case 71: // the judge's letters to Ramin, the Count and the captain
        return (ark = set_data(cn, DRD_ARKHATA_PPD, sizeof(struct arkhata_ppd))) ? (ark->letter_bits >> 1) & 7 : 0;
    }
    return dlg_pieces(cn, qnr, carried);
}

// The strongest holy weapon they carry, 0 if there is none; circles: which stone circles of the swamp it has seen.
static int holy_weapon(int cn, int *circles) {
    int n, in, best = 0;

    *circles = 0;
    for (n = 0; n <= INVENTORYSIZE; n++) {
        in = n == INVENTORYSIZE ? ch[cn].citem : ch[cn].item[n];
        if (!in || it[in].ID != IID_HARDKILL || it[in].drdata[37] <= best) continue;
        best = it[in].drdata[37];
        *circles = it[in].drdata[36] & 7;
    }
    return best;
}

static int bits(int n) {
    int cnt;

    for (cnt = 0; n; n &= n - 1) cnt++;
    return cnt;
}

static int is_ready(int cn, const struct dlg_quest *q, int state) {
    int have, need;

    if (q->item) return dlg_carries(cn, q->item) && state <= q->give_to;
    if (dlg_ready(cn, q) && q->qnr != 14) return 1; // Kelly hears of every shrine, but the quest is to find all

    dlg_progress(cn, q, &have, &need);
    return need > 1 && q->qnr != 22 && have >= need;
}

static int fits(int cn, const struct qstep *s, int ready, int holy) {
    int *state;

    if (s->ready && !ready) return 0;
    if (s->driver && (!(state = dlg_state(cn, s->driver)) || *state < s->from || *state > s->to)) return 0;
    if (s->item && !dlg_carries(cn, s->item)) return 0;
    if (s->noitem && has_item(cn, s->noitem)) return 0;
    if (s->area && s->area != areaID) return 0;
    if (s->holy && holy < s->holy) return 0;
    return 1;
}

static void count(int cn, const struct dlg_quest *q, int circles, struct qobjective *o) {
    struct twocity_ppd *two;
    int n;

    if (q->qnr == 21) {
        o->have = bits(circles);
        o->need = 3;
    } else if (q->qnr == 25) { // as many as they like
        if (!(two = set_data(cn, DRD_TWOCITY_PPD, sizeof(struct twocity_ppd)))) return;
        for (n = 0; n < 6; n++) o->have += two->thief_killed[n];
    } else {
        dlg_progress(cn, q, &o->have, &o->need);
    }
}

// where the NPC is now; William sleeps at night, see william_driver()
static void find_person(int driver, struct qplace *p) {
    int n;

    for (n = 0; n < (int)ARRAYSIZE(people); n++) {
        if (people[n].driver != driver) continue;
        p->area = people[n].area;
        p->x = people[n].x;
        p->y = people[n].y;
        if (driver == CDR_FORESTWILLIAM && (hour >= 20 || hour < 6)) {
            p->x = 176;
            p->y = 120;
        }
        return;
    }
}

int qstep_now(int cn, int qnr, struct qobjective *o) {
    const struct dlg_quest *q;
    int n, i, *state, ready, holy, circles, pieces;

    if (!questlog_isopen(cn, qnr)) return 0;

    if (qnr == 54) { // Kelly's letter to Gwendylon has no row of its own in the dialogues
        q = NULL;
        ready = 0;
    } else {
        if (!(q = dlg_quest_nr(qnr)) || !(state = dlg_state(cn, q->driver))) return 0;
        ready = is_ready(cn, q, *state);
    }
    holy = holy_weapon(cn, &circles);

    for (n = 0; n < (int)ARRAYSIZE(steps); n++) {
        if (steps[n].qnr == qnr && fits(cn, steps + n, ready, holy)) break;
    }
    if (n == (int)ARRAYSIZE(steps)) return 0;

    memset(o, 0, sizeof(*o));
    o->qnr = qnr;
    o->ready = steps[n].ready;
    o->text = steps[n].text;
    if (steps[n].count && q) count(cn, q, circles, o);

    pieces = qstep_pieces(cn, qnr, !steps[n].ready);
    for (i = 0; i < QPLACES; i++) {
        const struct qplace *p = &steps[n].place[i];

        if (!p->area && !p->person) break;
        if (p->bit && (pieces & (1 << (p->bit - 1)))) continue;
        o->place[o->places] = *p;
        if (p->person) find_person(p->person, &o->place[o->places]);
        o->places++;
    }
    return 1;
}
