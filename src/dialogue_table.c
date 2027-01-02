/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Which states of an NPC belong to which quest, see dialogue.h. The states
 * themselves are the drivers' (cameron.c, aston.c, exkordon.c, ...): the tests
 * tests/unit/dialogue_test.c and dialogue_areas_test.c play the drivers in every
 * state against this table.
 */

#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "drdata.h"
#include "drvlib.h"
#include "death.h"
#include "tool.h"
#include "item_id.h"
#include "quest_exp.h"
#include "cameron.h"
#include "aston.h"
#include "exkordon.h"
#include "misc2_ppd.h"
#include "vault_ppd.h"
#include "nomad_ppd.h"
#include "caligar_ppd.h"
#include "arkhata.h"
#include "military.h"
#include "date.h"
#include "questlog.h"
#include "dialogue.h"

#define GUILD_MASTER_KILL 16 // check_first_kill() number, see reskin_driver()

static const struct dlg_quest quests[] = {
    // clang-format off
    // driver, quest, from, open, wait, last, skip, item, takes it from-to, money
    {CDR_JAMES, 0, 0, 0, 3, 3, 0, 0, 0, 0, 0, "Visit Lydia in the mage's tower, north of the castle, and ask how she is.", "", NULL},
    {CDR_LYDIA, 0, 0, 0, 4, 4, 0, IID_AREA1_WOODPOTION, 0, 4, 0, "Get Lydia's potion back from the thieves who fled west from the tower.", "A potion", "Hand over the potion."},
    {CDR_GWENDYLON, 1, 0, 0, 5, 5, 0, IID_AREA1_SKELSKULL, 0, 5, MONEY_AREA1_SKULL1, "Find something magical in the old ruin south-east of the tower.", "", "Hand over the skull."},
    {CDR_GWENDYLON, 2, 6, 6, 9, 9, 10, IID_AREA1_WOODSKULL, 6, 9, MONEY_AREA1_SKULL2, "Find the other place with skeletons and bring back the magical item. They might know more in the tavern.", "", "Hand over the second skull."},
    {CDR_GWENDYLON, 3, 10, 10, 12, 12, 13, IID_AREA1_MAGESKULL, 10, 12, MONEY_AREA1_SKULL3, "Find the third skull, adorned with a green jewel.", "", "Hand over the third skull."},
    {CDR_GWENDYLON, 4, 13, 13, 16, 16, 17, IID_AREA1_WARLOCKSKULL, 13, 16, MONEY_AREA1_SKULL4, "Search the mage's tower for the foul magician, kill him and bring back the fourth skull.", "", "Hand over the fourth skull."},
    {CDR_YOAKIN, 5, 0, 2, 4, 4, 0, IID_AREA1_BIGBEAR_TOOTH, 0, 4, MONEY_AREA1_BEARTOOTH, "Kill the huge bear on the path to the city and bring back its teeth.", "", "Hand over the bear's teeth."},
    {CDR_NOOK, 6, 0, 5, 11, 11, 0, IID_AREA1_JESTERCAP, 5, 11, 0, "Hide behind the Brotherhood of Knights at midnight, follow the robber to his hideout and get Nook's cap back.", "", "Hand over the cap."},
    {CDR_GUIWYNN, 7, 0, 0, 5, 5, 0, IID_AREA1_MADPOTION, 0, 5, MONEY_AREA1_MADMAGE1, "Find out what drove the mages mad in the Order, the huge building to the south-east. Bring back anything out of the ordinary.", "", "Hand over the potion."},
    {CDR_GUIWYNN, 8, 6, 6, 8, 8, 11, IID_AREA1_MADNOTE, 6, 8, MONEY_AREA1_MADMAGE2, "Find the recipe of the potion.", "", "Hand over the recipe."},
    {CDR_LOGAIN, 9, 0, 0, 5, 5, 0, IID_AREA1_MADNOTE2, 0, 5, MONEY_AREA1_MADKNIGHT, "Find out where the knights in the Brotherhood, on the eastern edge of town, got their poisoned potions.", "Keys", "Hand over the note."},
    {CDR_RESKIN, 17, 0, 4, 7, 7, 0, 0, 0, 0, 0, "Deal with the new master of the thieves behind the fake wall in the tavern.", "A potion recipe", NULL},

    {CDR_SEYMOUR, 10, 0, 0, 9, 9, 0, IID_AREA2_ZOMBIESKULL1, 9, 9, 0, "Search Loisan's house in Cameron and bring back one of the strange skulls.", "Rank in the Imperial Army", "Hand over the skull."},
    {CDR_SEYMOUR, 11, 10, 10, 11, 11, 12, IID_AREA2_ZOMBIESKULL2, 11, 11, 0, "Search Loisan's house in Aston, on the western side of the street, and bring back a silver skull.", "Army points", "Hand over the silver skull."},
    {CDR_SEYMOUR, 12, 12, 14, 15, 15, 16, IID_AREA2_LOISANNOTE, 15, 15, 0, "Find Loisan, or proof of his whereabouts.", "Army points", "Hand over Loisan's note."},
    {CDR_KELLY, 13, 0, 2, 5, 5, 0, IID_AREA2_CREEPERHEAD, 0, 5, 0, "Slay the huge stone creeper below the park and bring back its head.", "Army points", "Hand over the creeper's head."},
    {CDR_KELLY, 14, 6, 6, 9, 9, 10, 0, 0, 0, 0, "Find the shrines in the underground park. The way in is a hole in the northern part of the forest, in the southern corner of Aston.", "Exp and army points for each shrine", NULL},
    {CDR_KELLY, 15, 10, 14, 15, 16, 19, 0, 0, 0, 0, "Go to the outpost in the swamp north of Aston, speak to Clara and report back.", "Army points", NULL},
    {CDR_KELLY, 60, 17, 20, 25, 25, 26, IID_CALIGARPLAQUE, 25, 25, 500000, "Take Kelly's letter to Gwendylon, find Glori in Caligar and get the Emperor's plaque back.", "", "Hand over the plaque."},
    {CDR_ASTRO2, 16, 0, 0, 4, 4, 0, IID_AREA2_ASTRONOTE, 0, 4, MONEY_AREA3_MOONIES, "Get the astronomer's notes back from the creatures in the telescope garden.", "", "Hand over the notes."},
    {CDR_THOMAS, 18, 0, 0, 1, 0, 0, 0, 0, 0, 0, "Speak to Sir Jones, inside the house.", "", NULL},
    {CDR_SIRJONES, 18, 1, 1, 9, 11, 0, 0, 0, 0, 0, "Slay the toughest creature in the crypt below the Aston graveyard.", "", NULL},
    {CDR_SIRJONES, 19, 12, 12, 14, 14, 14, 0, 0, 0, 0, "Slay the even tougher creature. Its lair is behind the wall in the western corner of the Vampire Lord's room.", "", NULL},
    {CDR_CARLOS, 20, 0, 0, 5, 5, 0, IID_STAFF_DRAGONSTAFF, 0, 5, 0, "Go below the crypt, find out what the noise is and bring back the staff.", "", "Hand over the staff."},
    {DLG_RITUAL, 61, 0, 0, 4, 4, 0, IID_VAULT_RITUAL, 0, 4, 0, "Bring Carlos the scroll with the ritual from the Imperial Vault. Rouven, at the bottom of the stairs next door, knows the way.", "", "Hand over the scroll."},

    // Exkordon. The guild master pays the first two jobs by what was done.
    {CDR_TWOSANWYN, 29, 0, 0, 6, 7, 0, 0, 0, 0, 0, "Find papers that show the governor of Exkordon has dirty hands. The thieves guild in the sewers might help you get into the palace.", "Army points for each paper", NULL},
    {CDR_TWOTHIEFMASTER, 25, 0, 5, 9, 10, 11, 0, 0, 0, 0, "Kill as many robbers as you can in the eastern part of Exkordon, then tell the guild master that you are done.", "Exp for the robbers and a lockpick", NULL},
    {CDR_TWOTHIEFMASTER, 26, 11, 11, 13, 14, 15, 0, 0, 0, 0, "Burn the barrels in the store next to the governor's palace.", "Exp for the fire and a sewer key", NULL},
    {CDR_TWOTHIEFMASTER, 27, 15, 15, 17, 17, 18, IID_AREA17_MERCHANTNOTE1, 17, 17, 0, "Get a copy of the merchants' agreement. Culd's shop is close to the governor's palace, go there at night.", "Another sewer key", "Hand over the agreement."},
    {CDR_TWOTHIEFMASTER, 28, 18, 18, 19, 19, 20, IID_AREA17_GOLDENLOCKPICK, 19, 19, 0, "Find the golden lockpick in the sewers, close to the Greenling King.", "A key to the palace", "Hand over the golden lockpick."},
    {CDR_TWOSKELLY, 30, 0, 0, 2, 2, 0, IID_AREA17_CROSS, 0, 2, 0, "Pass the green, go to the red, find the cross and bring the old governor peace.", "", "Hand over the cross."},
    {CDR_TWOALCHEMIST, 31, 0, 0, 4, 4, 0, IID_AREA17_POISON, 0, 4, 0, "Bring back poison from a bright red spider. They live in the ancients' underground plantage, close to the transport portal.", "A potion the first time", "Hand over the poison."},

    // swamp and forest
    {CDR_SWAMPCLARA, 21, 0, 6, 9, 14, 0, 0, 0, 0, 0, "Slay the huge swamp beast. It is immune to common weapons: a man who lived with the beasts north-east of the camp might know a way.", "Army points", NULL},
    {CDR_FORESTWILLIAM, 22, 0, 0, 2, 2, 3, 0, 0, 0, 0, "Go east, then north-east, and hunt bears for the imp.", "", NULL},
    {CDR_FORESTWILLIAM, 23, 3, 3, 6, 6, 7, IID_AREA16_MANTIS, 6, 6, 2000, "Hunt a praying mantis for William's stew. They live in the northern corner of the forest: east, then north, then north-west.", "", "Hand over the mantis."},
    {CDR_FORESTHERMIT, 24, 0, 0, 4, 5, 0, 0, 0, 0, 0, "Slay the spider queen with a holy weapon. Her lair is south, then north-west at the old ruin.", "", NULL},

    // below Aston
    {CDR_SMUGGLECOM, 35, 0, 0, 4, 4, 0, IID_STAFF_SMUGGLEBOOK, 0, 4, 0, "Find the contraband book of the smugglers.", "", "Hand over the book."},
    {CDR_SMUGGLECOM, 36, 5, 5, 6, 6, 7, 0, 0, 0, 0, "Bring back the Rainbow Pearls, the Crimson Ring, the Leopard Cape and the Emerald Necklace.", "Exp for each of them", NULL},
    {CDR_SMUGGLECOM, 37, 7, 7, 8, 9, 10, 0, 0, 0, 0, "Kill the leader of the smugglers.", "", NULL},

    // the Imperial Vault
    {CDR_ROUVEN, 62, 0, 0, 5, 6, 0, 0, 0, 0, 0, "Find out what drove the guards mad. It began in the armory, through the left door.", "", NULL},
    {CDR_ROUVEN, 63, 7, 8, 10, 10, 0, IID_VAULT_JOURNAL, 8, 10, 0, "Find the journal of Seyan I in the archives, through the right door.", "A key to the treasury", "Hand over the journal."},

    // the forest of Brannington and the town
    {CDR_ARISTOCRAT, 38, 0, 0, 7, 7, 0, IID_STAFF_ARIAMULET, 0, 7, 100000, "Get the aristocrat's amulet back from the creatures at the large lake in the north.", "", "Hand over the amulet."},
    {CDR_YOATIN, 39, 0, 0, 8, 8, 0, IID_STAFF_BEARHEAD, 0, 8, 0, "Slay the bear that killed a family's son and bring back proof.", "Yoatin's belt", "Hand over the bear's head."},
    {CDR_COUNTBRAN, 40, 0, 0, 4, 4, 0, 0, 0, 0, 50000, "Get the family's jewels back from the three thief mages.", "Exp for each jewel", NULL},
    {CDR_BRENNETHBRAN, 41, 0, 0, 4, 4, 0, IID_STAFF_BRENNETHDAGGER, 0, 4, 0, "Find something of Brenneth's among the grolms, to help him remember.", "", "Hand over the dagger."},
    {CDR_BRENNETHBRAN, 42, 5, 5, 8, 8, 9, IID_STAFF_BRENNETHPOTION, 5, 8, 0, "Look for more of Brenneth's things. His captor may have hidden some.", "", "Hand over the potion."},
    {CDR_BRENNETHBRAN, 43, 9, 9, 11, 11, 12, IID_STAFF_BRENNETHJOURNAL, 9, 11, 0, "Find out why Brenneth carried poison.", "", "Hand over the journal."},
    {CDR_SPIRITBRAN, 44, 0, 0, 4, 4, 0, IID_STAFF_HOLYRELIC, 0, 4, 0, "Take the Holy Relic of Brannington from the necromancer. Count Brannington can open the crypt doors.", "A save the first time", "Hand over the relic."},
    {CDR_BROKLIN, 45, 0, 0, 4, 4, 0, IID_STAFF_PICKAXE, 0, 4, 0, "Get Broklin's pickaxe back from the robbers. One of the shopkeepers might be with them.", "2,000 gold units the first time", "Hand over the pickaxe."},
    {CDR_BROKLIN, 46, 5, 5, 10, 10, 11, 0, 0, 0, 0, "Kill the head robber. Start in the sewers under the town.", "", NULL},
    {CDR_GUARDBRAN, 64, 0, 2, 6, 6, 0, 0, 0, 0, 0, "Find out who lives in the mountains above the mines, and whether they are friendly.", "", NULL},

    // nomad plains
    {DLG_NOMAD + 1, 32, 0, 0, 8, 8, 0, IID_AREA19_SALT, 0, 8, 0, "Collect 100 ounces of salt for Kalanur. He trades salt for wolf skins.", "Membership in the Vana Kiru", "Hand over 100 ounces of salt."},
    {DLG_NOMAD + 4, 33, 0, 0, 3, 3, 0, IID_AREA19_KIRLETTER, 0, 3, 0, "Find out what happened to brother Sarkilar, who went into the mountain.", "", "Hand over the letter."},
    {DLG_NOMAD + 5, 34, 0, 0, 3, 3, 0, IID_AREA19_KIR, 0, 3, 0, "Bring Kir Garan a golden statue of Kir. One of the nomads sells them.", "", "Hand over the statue."},

    // Caligar
    {CDR_CALIGARGLORI, 55, 0, 0, 5, 7, 0, 0, 0, 0, 0, "Watch the minions fight in the three training facilities to the east and report to Glori.", "", NULL},
    {CDR_CALIGARGLORI, 56, 8, 8, 10, 10, 0, 0, 0, 0, 0, "Search the dungeons below the traders' shops and bring what you find: there should be three.", "", NULL},
    {CDR_CALIGARGLORI, 57, 11, 11, 12, 12, 0, 0, 0, 0, 0, "Ask Arquin outside what the obelisks are for, and bring Glori the three parts of the key.", "", NULL},
    {CDR_CALIGARGLORI, 58, 13, 14, 16, 16, 0, 0, 0, 0, 0, "Have the blacksmith south-west of the library forge the parts into one key.", "", NULL},
    {CDR_CALIGARHOMDEN, 59, 0, 1, 4, 4, 0, IID_CALIGARHOMDENRING, 4, 4, 0, "Get Homden's ring back from the amazons. Start in the cave to the east.", "What Homden knows of his brothers", "Hand over the ring."},

    // Arkhata
    {CDR_RAMMY, 65, 0, 7, 10, 10, 0, IID_ARKHATA_CROWN, 10, 10, 0, "Get Rammy's crown back from the bandits, south past the fortress.", "", "Hand over the crown."},
    {CDR_RAMMY, 71, 11, 13, 17, 17, 0, 0, 0, 0, 0, "Bring Rammy's letter to the captain in the fortress and find a way for travellers to pass.", "", NULL},
    {CDR_JAZ, 66, 0, 1, 5, 5, 0, IID_ARKHATA_BRACELET, 5, 5, 0, "Cross the bridge to the north-east and take Jaz's bracelet back from the Knogers.", "", "Hand over the bracelet."},
    {CDR_FIONA, 67, 0, 1, 3, 3, 0, IID_ARKHATA_RING, 3, 3, 0, "Get Queen Fiona's ring back from the vampire lair on the cemetery east of the Knogers.", "She lets you fight her students", "Hand over the ring."},
    {CDR_RAMIN, 68, 0, 1, 6, 6, 0, 0, 0, 0, 0, "Explore the hole in the trader's bedroom and destroy what lives in it.", "", NULL},
    {DLG_MONK + 3, 69, 8, 8, 12, 12, 0, 0, 0, 0, 0, "Find the three parts of the library's key in the old building across the bridge, south-west of here, and give each monk his own.", "", NULL},
    {DLG_MONK + 4, 70, 15, 15, 19, 19, 0, 0, 0, 0, 20000, "Slay the huge book eater in the backroom of the library.", "", NULL},
    {DLG_MONK + 3, 78, 21, 21, 28, 28, 0, IID_ARKHATA_DICTIONARY, 28, 28, 300000, "Find somebody of dwarf blood who can help translate the book. He might forge metal for a high price.", "", "Hand over the dictionary."},
    {CDR_KRENACH, 78, 0, 0, 0, 0, 0, 0, 0, 0, 500000, "Tell Krenach about his grandson.", "", NULL},
    {CDR_JADA, 72, 0, 1, 4, 4, 0, IID_ARKHATA_BLADE, 1, 4, 0, "Find the source of the evil in the caves below the fortress and bring it to Jada.", "", "Hand over the blade."},
    {CDR_POTMAKER, 73, 0, 1, 3, 3, 0, IID_ARKHATA_IRONPOT, 1, 3, 0, "Find the stolen pot. Search the forest south of Thai Pan's temple.", "A pot", "Hand over the pot."},
    {CDR_THAIPAN, 74, 0, 1, 8, 8, 0, IID_ARKHATA_SCROLL2, 1, 8, 0, "Find the ancient scroll in the ruins on the shore north of the temple.", "", "Hand over the scroll."},
    {CDR_TRAINER, 75, 0, 1, 6, 6, 0, 0, 0, 0, 0, "Free the student from the gang's guild, east of the academy.", "", NULL},
    {CDR_ARKHATACLERK, 76, 0, 1, 4, 5, 0, 0, 0, 0, 0, "Find the three stolen notes before the traitors pass them on: three hours, Astonia time.", "", NULL},
    {CDR_HUNTER, 77, 0, 5, 9, 9, 0, IID_ARKHATA_HARPY, 5, 9, 15000, "Slay the blue harpy and bring back its skin.", "", "Hand over the skin."},
    // clang-format on
};

// Items of a quest that asks for several of them, or of somebody else's quest.
static const struct {
    int driver;
    int item;
    int bit; // in handed_in()
    char *label;
} handins[] = {
    // clang-format off
    {CDR_TWOSANWYN, IID_AREA17_PALACENOTE1, 1, "Hand over the first paper."},
    {CDR_TWOSANWYN, IID_AREA17_PALACENOTE2, 2, "Hand over the second paper."},
    {CDR_TWOSANWYN, IID_AREA17_PALACENOTE3, 4, "Hand over the third paper."},
    {CDR_SMUGGLECOM, IID_STAFF_SMUGGLEPEARLS, 1, "Hand over the pearls."},
    {CDR_SMUGGLECOM, IID_STAFF_SMUGGLERING, 2, "Hand over the ring."},
    {CDR_SMUGGLECOM, IID_STAFF_SMUGGLECAPE, 4, "Hand over the cape."},
    {CDR_SMUGGLECOM, IID_STAFF_SMUGGLENECKLACE, 8, "Hand over the necklace."},
    {CDR_COUNTBRAN, IID_STAFF_COUNTJEWEL, 1, "Hand over the Count's jewel."},
    {CDR_COUNTBRAN, IID_STAFF_COUNTESSAJEWEL, 2, "Hand over the Countess' jewel."},
    {CDR_COUNTBRAN, IID_STAFF_DAUGHTERJEWEL, 4, "Hand over the daughter's jewel."},
    {CDR_COUNTBRAN, IID_ARKHATA_LETTER3, 0, "Hand over the judge's letter."},
    {CDR_FORESTBRAN, IID_STAFF_FORESTMAP, 0, "Show him the map."},
    {DLG_NOMAD + 1, IID_AREA19_WOLFSSKIN, 0, "Trade the wolf skins for salt."},
    {DLG_NOMAD + 1, IID_AREA19_WOLFSSKIN2, 0, "Trade the white wolf skins for salt."},
    {DLG_NOMAD + 5, IID_AREA19_KIR, 0, "Hand over a statue, for lost experience."},
    {CDR_CAPTAIN, IID_ARKHATA_LETTER1, 0, "Hand over Rammy's letter."},
    {CDR_CAPTAIN, IID_ARKHATA_LETTER4, 0, "Hand over the judge's letter."},
    {CDR_RAMIN, IID_ARKHATA_LETTER2, 0, "Hand over the judge's letter."},
    {DLG_MONK + 1, IID_ARKHATA_MONKPART1, 1, "Hand over his part of the key."},
    {DLG_MONK + 2, IID_ARKHATA_MONKPART3, 2, "Hand over his part of the key."},
    {DLG_MONK + 3, IID_ARKHATA_MONKPART2, 4, "Hand over his part of the key."},
    {CDR_THAIPAN, IID_ARKHATA_BUDDA, 0, "Hand over the figure, for lost experience."},
    {CDR_ARKHATACLERK, IID_ARKHATA_NOTE1, 1, "Hand over the first note."},
    {CDR_ARKHATACLERK, IID_ARKHATA_NOTE2, 2, "Hand over the second note."},
    {CDR_ARKHATACLERK, IID_ARKHATA_NOTE3, 4, "Hand over the third note."},
    // clang-format on
};

// Quests with several items: which ones the NPC has, and what cn has to carry.
static const struct {
    int qnr;
    int count;
    int item[4];
} collections[] = {
    {29, 3, {IID_AREA17_PALACENOTE1, IID_AREA17_PALACENOTE2, IID_AREA17_PALACENOTE3}},
    {36, 4, {IID_STAFF_SMUGGLEPEARLS, IID_STAFF_SMUGGLERING, IID_STAFF_SMUGGLECAPE, IID_STAFF_SMUGGLENECKLACE}},
    {40, 3, {IID_STAFF_COUNTJEWEL, IID_STAFF_COUNTESSAJEWEL, IID_STAFF_DAUGHTERJEWEL}},
    {56, 3, {IID_CALIGAROBELISK1, IID_CALIGAROBELISK2, IID_CALIGAROBELISK3}},
    {57, 3, {IID_CALIGARKEYP1, IID_CALIGARKEYP2, IID_CALIGARKEYP3}},
    {69, 3, {IID_ARKHATA_MONKPART1, IID_ARKHATA_MONKPART3, IID_ARKHATA_MONKPART2}},
    {76, 3, {IID_ARKHATA_NOTE1, IID_ARKHATA_NOTE2, IID_ARKHATA_NOTE3}},
};

// The states after which an NPC only waits or has nothing new: line is where the
// last thing they said starts. Left out where saying it again would pay or
// teleport again.
static const struct {
    int driver, state, line;
} last_lines[] = {
    // clang-format off
    {CDR_JAMES, 5, 4}, // advice
    {CDR_LYDIA, 7, 6}, // go and see her father
    {CDR_GWENDYLON, 18, 17},
    {CDR_SEYMOUR, 17, 16}, // go and see Kelly
    {CDR_KELLY, 27, 26}, // the plaque
    {CDR_SIRJONES, 5, 4}, // his question
    {CDR_SMUGGLECOM, 11, 10}, // the delivery list
    {CDR_ROUVEN, 13, 11}, // the key
    {CDR_SPIRITBRAN, 6, 5}, // the letter
    {CDR_JADA, 6, 5}, // the blade
    {CDR_SIRJONES, 7, 6}, // his better offer
    {CDR_TWOBARKEEPER, 2, 1}, // sells passes
    {CDR_TWOTHIEFGUARD, 2, 1}, // the fee
    {CDR_SWAMPCLARA, 1, 0},
    {CDR_SWAMPCLARA, 5, 2}, // her report
    {CDR_SWAMPCLARA, 17, 15},
    {CDR_FORESTIMP, 2, 0},
    {CDR_FORESTIMP, 7, 6}, // find the old one
    {CDR_FORESTIMP, 11, 10}, // the treasure
    {CDR_FORESTHERMIT, 8, 6},
    {CDR_BRENNETHBRAN, 15, 12},
    {CDR_FORESTBRAN, 4, 2}, // the maps
    {CDR_COUNTESSABRAN, 1, 0},
    {CDR_DAUGHTERBRAN, 1, 0},
    {CDR_GUARDBRAN, 1, 0},
    {CDR_GUARDBRAN, 8, 7},
    {CDR_BROKLIN, 15, 14}, // his trade
    {CDR_BROKLIN, 18, 17},
    {CDR_GRINNICH, 2, 1},
    {CDR_GRINNICH, 4, 3},
    {DLG_NOMAD + 1, 10, 9},
    {DLG_NOMAD + 2, 2, 1}, // sells dice
    {DLG_NOMAD + 3, 2, 1}, // plays
    {DLG_NOMAD + 4, 6, 4},
    {DLG_NOMAD + 5, 5, 4}, // gives back lost experience
    {DLG_NOMAD + 6, 2, 1}, // sells statues
    {CDR_CALIGARGLORI, 18, 17},
    {CDR_CALIGARARQUIN, 3, 1},
    {CDR_CALIGARARQUIN, 6, 4},
    {CDR_CALIGARSMITH, 2, 1}, // the key
    {CDR_CALIGARSMITH, 8, 7}, // the dictionary
    {CDR_CALIGARHOMDEN, 12, 6}, // his brothers
    {CDR_RAMMY, 6, 4}, // report to the guard
    {CDR_RAMMY, 13, 12}, // see Jaz
    {CDR_RAMMY, 20, 19}, // see Ramin
    {CDR_JAZ, 7, 6},
    {CDR_JAZ, 9, 7}, // see Fiona
    {CDR_FIONA, 7, 6}, // her students
    {CDR_FIONA, 8, 6},
    {CDR_FIONA, 9, 6},
    {CDR_FIONA, 10, 6},
    {CDR_FIONA, 11, 6},
    {CDR_FIONA, 12, 6},
    {CDR_FIONA, 13, 6},
    {CDR_FIONA, 14, 6},
    {CDR_FIONA, 15, 6},
    {CDR_FIONA, 16, 6},
    {CDR_FIONA, 18, 17}, // which skill?
    {CDR_FIONA, 20, 19},
    {CDR_RAMIN, 9, 8}, // see the monks
    {CDR_RAMIN, 11, 10}, // see Rammy
    {CDR_RAMIN, 16, 12}, // see Jada
    {CDR_CAPTAIN, 4, 2}, // see the judge
    {CDR_CAPTAIN, 10, 5}, // see the clerk
    {CDR_JUDGE, 6, 5}, // deliver the letters
    {CDR_TRAINER, 8, 7},
    {CDR_KIDNAPPEE, 3, 2}, // the cage
    {CDR_ARKHATACLERK, 4, 3}, // his question
    {CDR_KRENACH, 5, 4},
    // clang-format on
};

int dlg_id(int npc) {
    static char *monk[] = {"Gregor", "Johan", "Johnatan", "Tracy"}; // as arkhatamonk_driver() tells them apart
    struct nomad_data *dat;
    int n;

    if (ch[npc].driver == CDR_NOMAD && (dat = set_data(npc, DRD_NOMADDRIVER, sizeof(struct nomad_data)))) return DLG_NOMAD + dat->nr;
    if (ch[npc].driver == CDR_ARKHATAMONK) {
        for (n = 0; n < (int)ARRAYSIZE(monk); n++) {
            if (!strcmp(ch[npc].name, monk[n])) return DLG_MONK + n + 1;
        }
    }
    return ch[npc].driver;
}

// The ritual first, it is for a lower level, but he finishes what he has begun to say.
// When both are told it is about the one they bring something for.
static int carlos_topic(int cn) {
    struct staffer_ppd *staff = set_data(cn, DRD_STAFFER_PPD, sizeof(struct staffer_ppd));
    struct vault_ppd *vault = set_data(cn, DRD_VAULT_PPD, sizeof(struct vault_ppd));

    if (!staff || !vault || vault->carlos_state > 4) return CDR_CARLOS;
    if (!vault->carlos_state && ch[cn].level < VAULT_LEVEL) return CDR_CARLOS;
    if (dlg_carries(cn, IID_VAULT_RITUAL)) return DLG_RITUAL; // whatever else he was telling
    if (staff->carlos_state > 0 && staff->carlos_state < 5) return CDR_CARLOS;
    if (vault->carlos_state < 4) return DLG_RITUAL;
    if (!staff->carlos_state) return CDR_CARLOS;
    if (staff->carlos_state == 5 && dlg_carries(cn, IID_STAFF_DRAGONSTAFF)) return CDR_CARLOS;
    return DLG_RITUAL;
}

int dlg_topic(int cn, int npc) {
    return ch[npc].driver == CDR_CARLOS ? carlos_topic(cn) : dlg_id(npc);
}

const struct dlg_quest *dlg_quest_row(int driver, int nr) {
    int n;

    for (n = 0; n < (int)ARRAYSIZE(quests); n++) {
        if (quests[n].driver == driver && !nr--) return quests + n;
    }
    return NULL;
}

// A quest of two NPCs belongs to the one it is handed in to.
const struct dlg_quest *dlg_quest_nr(int qnr) {
    const struct dlg_quest *q = NULL;
    int n;

    for (n = 0; n < (int)ARRAYSIZE(quests); n++) {
        if (quests[n].qnr == qnr && (!q || !q->item)) q = quests + n;
    }
    return q;
}

int *dlg_state(int cn, int driver) {
    struct area1_ppd *a1 = NULL;
    struct area3_ppd *a3 = NULL;
    struct staffer_ppd *staff = NULL;
    struct twocity_ppd *two = NULL;
    struct caligar_ppd *cal = NULL;
    struct arkhata_ppd *ark = NULL;
    struct nomad_ppd *nomad;
    struct vault_ppd *vault = NULL;

    if (driver > DLG_NOMAD && driver < DLG_NOMAD + MAXNOMAD) {
        if (!(nomad = set_data(cn, DRD_NOMAD_PPD, sizeof(struct nomad_ppd)))) return NULL;
        return &nomad->nomad_state[driver - DLG_NOMAD];
    }

    switch (driver) {
    case CDR_GWENDYLON:
    case CDR_YOAKIN:
    case CDR_TERION:
    case CDR_JAMES:
    case CDR_NOOK:
    case CDR_LYDIA:
    case CDR_RESKIN:
    case CDR_GUIWYNN:
    case CDR_LOGAIN:
        if (!(a1 = set_data(cn, DRD_AREA1_PPD, sizeof(struct area1_ppd)))) return NULL;
        break;
    case CDR_SEYMOUR:
    case CDR_KELLY:
    case CDR_ASTRO2:
    case CDR_THOMAS:
    case CDR_SIRJONES:
    case CDR_SWAMPCLARA:
    case CDR_FORESTWILLIAM:
    case CDR_FORESTIMP:
    case CDR_FORESTHERMIT:
        if (!(a3 = set_data(cn, DRD_AREA3_PPD, sizeof(struct area3_ppd)))) return NULL;
        break;
    case CDR_CARLOS:
    case CDR_SMUGGLECOM:
    case CDR_ARISTOCRAT:
    case CDR_YOATIN:
    case CDR_COUNTBRAN:
    case CDR_COUNTESSABRAN:
    case CDR_DAUGHTERBRAN:
    case CDR_SPIRITBRAN:
    case CDR_GUARDBRAN:
    case CDR_BRENNETHBRAN:
    case CDR_FORESTBRAN:
    case CDR_BROKLIN:
    case CDR_GRINNICH:
    case CDR_SHANRA:
        if (!(staff = set_data(cn, DRD_STAFFER_PPD, sizeof(struct staffer_ppd)))) return NULL;
        break;
    case DLG_RITUAL:
    case CDR_ROUVEN:
        if (!(vault = set_data(cn, DRD_VAULT_PPD, sizeof(struct vault_ppd)))) return NULL;
        break;
    case CDR_TWOBARKEEPER:
    case CDR_TWOTHIEFGUARD:
    case CDR_TWOTHIEFMASTER:
    case CDR_TWOSANWYN:
    case CDR_TWOSKELLY:
    case CDR_TWOALCHEMIST:
        if (!(two = set_data(cn, DRD_TWOCITY_PPD, sizeof(struct twocity_ppd)))) return NULL;
        break;
    case CDR_CALIGARGLORI:
    case CDR_CALIGARARQUIN:
    case CDR_CALIGARSMITH:
    case CDR_CALIGARHOMDEN:
        if (!(cal = set_data(cn, DRD_CALIGAR_PPD, sizeof(struct caligar_ppd)))) return NULL;
        break;
    case CDR_RAMMY:
    case CDR_JAZ:
    case CDR_FIONA:
    case CDR_RAMIN:
    case DLG_MONK + 1:
    case DLG_MONK + 2:
    case DLG_MONK + 3:
    case DLG_MONK + 4:
    case CDR_CAPTAIN:
    case CDR_JUDGE:
    case CDR_JADA:
    case CDR_POTMAKER:
    case CDR_HUNTER:
    case CDR_THAIPAN:
    case CDR_TRAINER:
    case CDR_KIDNAPPEE:
    case CDR_ARKHATACLERK:
    case CDR_KRENACH:
        if (!(ark = set_data(cn, DRD_ARKHATA_PPD, sizeof(struct arkhata_ppd)))) return NULL;
        break;
    }

    switch (driver) {
    case CDR_GWENDYLON:
        return &a1->gwendy_state;
    case CDR_YOAKIN:
        return &a1->yoakin_state;
    case CDR_TERION:
        return &a1->terion_state;
    case CDR_JAMES:
        return &a1->james_state;
    case CDR_NOOK:
        return &a1->nook_state;
    case CDR_LYDIA:
        return &a1->lydia_state;
    case CDR_RESKIN:
        return &a1->reskin_state;
    case CDR_GUIWYNN:
        return &a1->guiwynn_state;
    case CDR_LOGAIN:
        return &a1->logain_state;
    case CDR_SEYMOUR:
        return &a3->seymour_state;
    case CDR_KELLY:
        return &a3->kelly_state;
    case CDR_ASTRO2:
        return &a3->astro2_state;
    case CDR_THOMAS:
    case CDR_SIRJONES:
        return &a3->crypt_state;
    case CDR_CARLOS:
        return &staff->carlos_state;
    case DLG_RITUAL:
        return &vault->carlos_state;
    case CDR_ROUVEN:
        return &vault->rouven_state;
    case CDR_SMUGGLECOM:
        return &staff->smugglecom_state;
    case CDR_ARISTOCRAT:
        return &staff->aristocrat_state;
    case CDR_YOATIN:
        return &staff->yoatin_state;
    case CDR_COUNTBRAN:
        return &staff->countbran_state;
    case CDR_COUNTESSABRAN:
        return &staff->countessabran_state;
    case CDR_DAUGHTERBRAN:
        return &staff->daughterbran_state;
    case CDR_SPIRITBRAN:
        return &staff->spiritbran_state;
    case CDR_GUARDBRAN:
        return &staff->guardbran_state;
    case CDR_BRENNETHBRAN:
        return &staff->brennethbran_state;
    case CDR_FORESTBRAN:
        return &staff->forestbran_state;
    case CDR_BROKLIN:
        return &staff->broklin_state;
    case CDR_GRINNICH:
        return &staff->grinnich_state;
    case CDR_SHANRA:
        return &staff->shanra_state;
    case CDR_SWAMPCLARA:
        return &a3->clara_state;
    case CDR_FORESTWILLIAM:
        return &a3->william_state;
    case CDR_FORESTIMP:
        return &a3->imp_state;
    case CDR_FORESTHERMIT:
        return &a3->hermit_state;
    case CDR_TWOBARKEEPER:
        return &two->barkeeper_state;
    case CDR_TWOTHIEFGUARD:
    case CDR_TWOTHIEFMASTER:
        return &two->thief_state;
    case CDR_TWOSANWYN:
        return &two->sanwyn_state;
    case CDR_TWOSKELLY:
        return &two->skelly_state;
    case CDR_TWOALCHEMIST:
        return &two->alchemist_state;
    case CDR_CALIGARGLORI:
        return &cal->glori_state;
    case CDR_CALIGARARQUIN:
        return &cal->arquin_state;
    case CDR_CALIGARSMITH:
        return &cal->smith_state;
    case CDR_CALIGARHOMDEN:
        return &cal->homden_state;
    case CDR_RAMMY:
        return &ark->rammy_state;
    case CDR_JAZ:
        return &ark->jaz_state;
    case CDR_FIONA:
        return &ark->fiona_state;
    case CDR_RAMIN:
        return &ark->ramin_state;
    case DLG_MONK + 1:
    case DLG_MONK + 2:
    case DLG_MONK + 3:
    case DLG_MONK + 4:
        return &ark->monk_state;
    case CDR_CAPTAIN:
        return &ark->captain_state;
    case CDR_JUDGE:
        return &ark->judge_state;
    case CDR_JADA:
        return &ark->jada_state;
    case CDR_POTMAKER:
        return &ark->pot_state;
    case CDR_HUNTER:
        return &ark->hunter_state;
    case CDR_THAIPAN:
        return &ark->thai_state;
    case CDR_TRAINER:
        return &ark->trainer_state;
    case CDR_KIDNAPPEE:
        return &ark->kid_state;
    case CDR_ARKHATACLERK:
        return &ark->clerk_state;
    case CDR_KRENACH:
        return &ark->krenach_state;
    }
    return NULL;
}

int *dlg_seen_timer(int cn, int driver) {
    struct area1_ppd *a1;
    struct twocity_ppd *two;
    struct arkhata_ppd *ark;

    if (driver == CDR_TWOTHIEFMASTER) { // asks again whether they are done
        if (!(two = set_data(cn, DRD_TWOCITY_PPD, sizeof(struct twocity_ppd)))) return NULL;
        return &two->thief_last_seen;
    }
    if (driver == CDR_KRENACH) { // his own language
        if (!(ark = set_data(cn, DRD_ARKHATA_PPD, sizeof(struct arkhata_ppd)))) return NULL;
        return &ark->krenach_time;
    }

    if (!(a1 = set_data(cn, DRD_AREA1_PPD, sizeof(struct area1_ppd)))) return NULL;

    switch (driver) {
    case CDR_GWENDYLON:
        return &a1->gwendy_seen_timer;
    case CDR_YOAKIN:
        return &a1->yoakin_seen_timer;
    case CDR_LYDIA:
        return &a1->lydia_seen_timer;
    case CDR_RESKIN:
        return &a1->reskin_seen_timer;
    case CDR_GUIWYNN:
        return &a1->guiwynn_seen_timer;
    case CDR_LOGAIN:
        return &a1->logain_seen_timer;
    }
    return NULL;
}

static int state_of(int cn, int driver) {
    int *state = dlg_state(cn, driver);

    return state ? *state : 0;
}

// Do other quests or the driver's own level checks hold the NPC back?
static int held_back(int cn, const struct dlg_quest *q, int state) {
    struct area1_ppd *a1;
    struct area3_ppd *a3;
    struct staffer_ppd *staff;
    struct arkhata_ppd *ark;
    int level = ch[cn].level;

    if (!(a1 = set_data(cn, DRD_AREA1_PPD, sizeof(struct area1_ppd)))) return 1;
    if (!(a3 = set_data(cn, DRD_AREA3_PPD, sizeof(struct area3_ppd)))) return 1;
    if (!(staff = set_data(cn, DRD_STAFFER_PPD, sizeof(struct staffer_ppd)))) return 1;
    if (!(ark = set_data(cn, DRD_ARKHATA_PPD, sizeof(struct arkhata_ppd)))) return 1;

    switch (q->qnr) {
    case 0:
        return q->driver == CDR_JAMES && a1->lydia_state >= 6; // they have helped her already
    case 5:
        return a1->logain_state < 6;
    case 6:
        return a1->gwendy_state < 13;
    case 7:
        return a1->gwendy_state < 17;
    case 9:
        return a1->guiwynn_state < 11;
    case 17:
        if (state < 1 && (a1->gwendy_state < 6 || a1->terion_state < 4)) return 1;
        return state < 4 && a1->logain_state <= 8;
    case 13:
        return state < 2 && a3->seymour_state < 16;
    case 15:
        return state < 14 && ch[cn].level < 22;
    case 60:
        return state < 20 && ch[cn].level < 56;
    case 61:
        return state < 1 && level < VAULT_LEVEL;
    case 62:
        return state < 1 && !state_of(cn, DLG_RITUAL);
    case 18:
        return q->driver == CDR_THOMAS && ch[cn].level <= 18;
    case 21:
        return state < 6 && a3->kelly_state < 18;
    case 59:
        return state < 1 && !has_item(cn, IID_CALIGARDUNGEONKEY);
    case 64:
        return state < 2 && (level < 45 || (staff->countbran_bits & 7) != 7);
    case 65:
        return state < 7 && staff->guardbran_state < 7;
    case 66:
        return state < 1 && ark->rammy_state < 12;
    case 67:
        return state < 1 && level < 50;
    case 68:
        return state < 1 && ark->fiona_state < 4;
    case 71:
        return state < 14 && (level < 54 || ark->monk_state < 20);
    case 72:
        return state < 1 && ark->ramin_state < 12;
    case 73:
        return state < 1 && level < 48;
    case 74:
        return state < 1 && (level < 49 || ark->pot_state < 4);
    case 75:
        return state < 1 && (level < 53 || ark->fiona_state < 4);
    case 76:
        return state < 1 && ark->captain_state < 5;
    case 77:
        if (state < 1 && ark->pot_state < 1) return 1;
        return state < 5 && level < 58 && (state > 0 || ark->pot_state < 4); // after the pot he skips his level check
    case 78:
        return q->driver == CDR_KRENACH && ark->monk_state < 29;
    }
    return 0;
}

int dlg_blocked(int cn, const struct dlg_quest *q) {
    int *state = dlg_state(cn, q->driver);

    if (!state) return 1;
    // already started; but Yoakin starts over in the middle when he hasn't seen them for a while
    if (*state > q->open && !(q->qnr == 5 && *state == 3)) return 0;

    return held_back(cn, q, *state);
}

// what the NPC has got already of a quest with several items
static int handed_in(int cn, int qnr) {
    struct staffer_ppd *staff = NULL;
    struct twocity_ppd *two;
    struct arkhata_ppd *ark = NULL;

    switch (qnr) {
    case 29:
        return (two = set_data(cn, DRD_TWOCITY_PPD, sizeof(struct twocity_ppd))) ? two->sanwyn_bits & 7 : 0;
    case 36:
    case 40:
        if (!(staff = set_data(cn, DRD_STAFFER_PPD, sizeof(struct staffer_ppd)))) return 0;
        return qnr == 36 ? staff->smugglecom_bits & 15 : staff->countbran_bits & 7;
    case 69:
    case 76:
        if (!(ark = set_data(cn, DRD_ARKHATA_PPD, sizeof(struct arkhata_ppd)))) return 0;
        return (qnr == 69 ? ark->monk_bits : ark->clerk_bits) & 7;
    }
    return 0;
}

static int popcount(int bits) {
    int n;

    for (n = 0; bits; bits &= bits - 1) n++;
    return n;
}

// Would this NPC take handins[n] from cn now?
static int takes_now(int cn, int n) {
    struct arkhata_ppd *ark;
    int state = 0, *statep = dlg_state(cn, handins[n].driver);

    if (!(ark = set_data(cn, DRD_ARKHATA_PPD, sizeof(struct arkhata_ppd)))) return 0;
    if (statep) state = *statep;

    switch (handins[n].item) {
    case IID_AREA17_PALACENOTE1:
    case IID_AREA17_PALACENOTE2:
    case IID_AREA17_PALACENOTE3:
        return state <= 6 && !(handed_in(cn, 29) & handins[n].bit);
    case IID_STAFF_SMUGGLEPEARLS:
    case IID_STAFF_SMUGGLERING:
    case IID_STAFF_SMUGGLECAPE:
    case IID_STAFF_SMUGGLENECKLACE:
        return !(handed_in(cn, 36) & handins[n].bit);
    case IID_STAFF_COUNTJEWEL:
    case IID_STAFF_COUNTESSAJEWEL:
    case IID_STAFF_DAUGHTERJEWEL:
        return !(handed_in(cn, 40) & handins[n].bit);
    case IID_ARKHATA_LETTER1:
        return state == 0;
    case IID_ARKHATA_LETTER2:
        return !(ark->letter_bits & 2);
    case IID_ARKHATA_LETTER3:
        return !(ark->letter_bits & 4);
    case IID_ARKHATA_LETTER4:
        return !(ark->letter_bits & 8);
    case IID_ARKHATA_MONKPART1:
    case IID_ARKHATA_MONKPART2:
    case IID_ARKHATA_MONKPART3:
        return state == 12 && !(handed_in(cn, 69) & handins[n].bit);
    case IID_ARKHATA_NOTE1:
    case IID_ARKHATA_NOTE2:
    case IID_ARKHATA_NOTE3:
        return state == 5 && realtime - ark->clerk_time < CLERKTIME && !(handed_in(cn, 76) & handins[n].bit);
    case IID_AREA19_KIR:
        return state > 3 && ch[cn].exp < ch[cn].exp_used;
    case IID_ARKHATA_BUDDA:
        return state > 0 && ch[cn].exp < ch[cn].exp_used && realtime - ark->last_budda > 60 * 60 * 24;
    }
    return 1;
}

int dlg_handin(int cn, int driver, int nr, char **label) {
    int n;

    for (n = 0; n < (int)ARRAYSIZE(handins); n++) {
        if (handins[n].driver != driver || !dlg_carries(cn, handins[n].item) || !takes_now(cn, n)) continue;
        if (nr--) continue;
        *label = handins[n].label;
        return handins[n].item;
    }
    return 0;
}

// The backpack or the hand, not what is worn. Salt comes in stacks: Kalanur wants 100 ounces in one.
int dlg_carries(int cn, int ID) {
    int n, in;

    for (n = 29; n < INVENTORYSIZE; n++) {
        in = n == 29 ? ch[cn].citem : ch[cn].item[n];
        if (in && it[in].ID == ID && (ID != IID_AREA19_SALT || *(unsigned int *)it[in].drdata >= 100)) return in;
    }
    return 0;
}

static int robbers_killed(int cn) {
    struct twocity_ppd *two = set_data(cn, DRD_TWOCITY_PPD, sizeof(struct twocity_ppd));
    int n;

    for (n = 0; two && n < 6; n++) {
        if (two->thief_killed[n]) return 1;
    }
    return 0;
}

int dlg_ready(int cn, const struct dlg_quest *q) {
    struct area3_ppd *a3;
    int have, need, *state = dlg_state(cn, q->driver);
    struct caligar_ppd *cal;
    struct arkhata_ppd *ark;

    if (q->item) return 0;
    if (q->qnr == 17) return check_first_kill(cn, GUILD_MASTER_KILL);
    if (!(a3 = set_data(cn, DRD_AREA3_PPD, sizeof(struct area3_ppd)))) return 0;

    switch (q->qnr) {
    case 14:
        return a3->kelly_found1 + a3->kelly_found2 + a3->kelly_found3 > a3->kelly_found_cnt || a3->kelly_found_cnt == 3;
    case 15:
        return a3->clara_state >= 5 || a3->kelly_state == 16;
    case 18:
        return q->driver == CDR_SIRJONES && a3->crypt_state >= 10 && a3->crypt_state <= 11;
    case 21:
    case 26: // the barrels burn
        return *state == 14;
    case 24:
        return *state == 5;
    case 25: // "I am done", see dlg_progress()
        return *state == 10 && robbers_killed(cn);
    case 29:
        return *state == 7;
    case 36:
        return *state == 6 && handed_in(cn, 36) == 15;
    case 37:
        return *state == 9;
    case 62:
        return *state == 6;
    case 55:
        return *state > 5 || ((cal = set_data(cn, DRD_CALIGAR_PPD, sizeof(struct caligar_ppd))) && (cal->watch_flag & 7) == 7 && *state == 5);
    case 56:
    case 57:
        dlg_progress(cn, q, &have, &need);
        return *state == q->wait && have == need;
    case 58:
        return *state == 16 && has_item(cn, IID_CALIGARDUNGEONKEY);
    }

    if (!(ark = set_data(cn, DRD_ARKHATA_PPD, sizeof(struct arkhata_ppd)))) return 0;

    switch (q->qnr) {
    case 64:
        return *state >= 6 && ark->rammy_state > 0;
    case 71:
        return *state >= 17 && ark->letter_bits == (2 | 4 | 8);
    case 75:
        return *state == 6 && ark->kid_state == 5;
    case 78:
        return q->driver == CDR_KRENACH && ark->monk_state >= 29;
    }
    return 0;
}

static int salt_carried(int cn) { // the largest stack, up to what Kalanur wants
    int n, in, most = 0;

    for (n = 29; n < INVENTORYSIZE; n++) {
        in = n == 29 ? ch[cn].citem : ch[cn].item[n];
        if (in && it[in].ID == IID_AREA19_SALT) most = max(most, (int)*(unsigned int *)it[in].drdata);
    }
    return min(most, 100);
}

int dlg_pieces(int cn, int qnr, int carried) {
    int n, i, bits = handed_in(cn, qnr);

    for (n = 0; carried && n < (int)ARRAYSIZE(collections); n++) {
        if (collections[n].qnr != qnr) continue;
        for (i = 0; i < collections[n].count; i++) {
            if (has_item(cn, collections[n].item[i])) bits |= 1 << i;
        }
    }
    return bits;
}

void dlg_progress(int cn, const struct dlg_quest *q, int *have, int *need) {
    struct area3_ppd *a3;
    struct caligar_ppd *cal;
    struct arkhata_ppd *ark;
    int n;

    *need = 1;

    for (n = 0; n < (int)ARRAYSIZE(collections); n++) {
        if (collections[n].qnr != q->qnr) continue;
        *have = popcount(dlg_pieces(cn, q->qnr, 1));
        *need = collections[n].count;
        return;
    }

    if (q->item) *have = has_item(cn, q->item) ? 1 : 0;
    else *have = dlg_ready(cn, q) ? 1 : 0;

    switch (q->qnr) {
    case 22: // the imp counts the bears
        if (!(a3 = set_data(cn, DRD_AREA3_PPD, sizeof(struct area3_ppd)))) return;
        *need = 21;
        *have = a3->imp_state > 2 ? 21 : min(a3->imp_kills, 21);
        return;
    case 25: // any robber will do, more of them pay more
        *have = robbers_killed(cn);
        return;
    case 32:
        *have = salt_carried(cn);
        *need = 100;
        return;
    case 55:
        if (!(cal = set_data(cn, DRD_CALIGAR_PPD, sizeof(struct caligar_ppd)))) return;
        *have = popcount(cal->watch_flag & 7);
        *need = 3;
        return;
    case 71:
        if (!(ark = set_data(cn, DRD_ARKHATA_PPD, sizeof(struct arkhata_ppd)))) return;
        *have = popcount(ark->letter_bits & (2 | 4 | 8));
        *need = 3;
        return;
    }

    if (q->qnr == 14 && (a3 = set_data(cn, DRD_AREA3_PPD, sizeof(struct area3_ppd)))) {
        *have = a3->kelly_found1 + a3->kelly_found2 + a3->kelly_found3;
        *need = 3;
    }
}

int dlg_takes(const struct dlg_quest *q, int state) {
    return q->item && state >= q->give_from && state <= q->give_to;
}

// the driver steps over a quest that is done when it gets to it
static int skipped(int cn, const struct dlg_quest *q, int state) {
    if (!q->skip || state > q->open) return 0;
    if (q->qnr == 60) return questlog_count(cn, 60) > 0;
    if (q->qnr == 25) return has_item(cn, IID_AREA17_LOCKPICK) != 0; // the guild master goes by his tools
    if (q->qnr == 26) return has_item(cn, IID_AREA17_SEWERKEY1) != 0;
    if (q->qnr == 27) return has_item(cn, IID_AREA17_SEWERKEY2) != 0;
    if (q->qnr == 28) return has_item(cn, IID_AREA17_PALACEKEY3) != 0;
    return questlog_isdone(cn, q->qnr);
}

const struct dlg_quest *dlg_current(int cn, int driver) {
    const struct dlg_quest *q;
    int n, state, *statep;

    if (!(statep = dlg_state(cn, driver))) return NULL;
    state = *statep;

    if (driver == CDR_COUNTBRAN && state < 4 && questlog_isdone(cn, 40)) return NULL; // only tells his story again

    if (driver == CDR_ARKHATACLERK && state == 6 && !questlog_isdone(cn, 76)) return dlg_quest_row(driver, 0); // he offers another try

    for (n = 0; (q = dlg_quest_row(driver, n)); n++) {
        if (state < q->from || state > q->last) continue;
        if (skipped(cn, q, state) && !held_back(cn, q, state)) {
            state = q->skip;
            continue;
        }
        return q;
    }
    return NULL;
}

int dlg_replay_start(const struct dlg_quest *q, int state) {
    // Clara gives points for the holy weapon in state 9
    if (q->driver == CDR_SWAMPCLARA && state >= 10) return state >= 12 ? 12 : 10;
    return q->open;
}

int dlg_last_line(int driver, int state) {
    int n;

    for (n = 0; n < (int)ARRAYSIZE(last_lines); n++) {
        if (last_lines[n].driver == driver && last_lines[n].state == state) return last_lines[n].line;
    }
    return -1;
}

int dlg_question(int driver, int state) {
    if (driver == CDR_SIRJONES) return state == 5 || state == 7;
    if (driver == CDR_ARKHATACLERK) return state == 4;
    return driver == CDR_FIONA && state >= 7 && state <= 16;
}

char *dlg_opener(int driver) {
    if (driver == CDR_RUBY) return "repeat";
    if (driver == CDR_MILITARY_MASTER) return "repeat";
    if (driver == CDR_PROFESSOR) return "teach";
    if (driver == CDR_RESPEC) return "unlearn";
    if (driver == CDR_GEARSMITH) return "repeat";
    return NULL;
}

static int has_watch(int cn) {
    int n, in;

    for (n = 29; n < INVENTORYSIZE; n++) {
        in = n == 29 ? ch[cn].citem : ch[cn].item[n];
        if (in && it[in].driver == IDR_ARKHATA && it[in].drdata[0] == 1) return 1;
    }
    return 0;
}

char *dlg_request(int cn, int driver, char **word) {
    struct arkhata_ppd *ark;

    if (!(ark = set_data(cn, DRD_ARKHATA_PPD, sizeof(struct arkhata_ppd)))) return NULL;

    if (driver == CDR_SHANRA && state_of(cn, CDR_SHANRA) == 2) {
        *word = "repeat";
        return "Send me to the basement again.";
    }
    if (driver == CDR_ARKHATACLERK && ark->clerk_state == 5 && !has_watch(cn)) {
        *word = "watch";
        return "I need another watch.";
    }
    if (driver == CDR_JUDGE && ark->judge_state >= 5 && (!has_item(cn, IID_ARKHATA_LETTER5) || (!(ark->letter_bits & 2) && !has_item(cn, IID_ARKHATA_LETTER2)) || (!(ark->letter_bits & 4) && !has_item(cn, IID_ARKHATA_LETTER3)) || (!(ark->letter_bits & 8) && !has_item(cn, IID_ARKHATA_LETTER4)))) {
        *word = "repeat";
        return "I lost one of the papers.";
    }
    return NULL;
}

int dlg_stories(int driver, int state) {
    if (driver == CDR_TERION) return 1;
    if (driver == CDR_COUNTBRAN) return state == 4; // and he gives his keys again
    return driver == CDR_NOOK && state >= 12 && state <= 15;
}

static int useful(int cn, int npc) {
    int *state;

    switch (ch[npc].driver) {
    case CDR_JAMES: // advice
    case CDR_RESPEC:
    case CDR_GEARSMITH:
    case CDR_RUBY:
    case CDR_MILITARY_MASTER:
    case CDR_MILITARY_ADVISOR:
    case CDR_GATE_WELCOME:
    case CDR_PROFESSOR:
    case CDR_BANK:
    case CDR_TRADER:
    case CDR_ARENAMANAGER:
    case CDR_CLUBMASTER:
    case CDR_CLANMASTER:
        return 1;
    case CDR_RESKIN: // buys ingredients
        return (state = dlg_state(cn, CDR_RESKIN)) && *state >= 3;
    case CDR_KELLY: // pays for swamp beast heads
        return (state = dlg_state(cn, CDR_KELLY)) && *state >= 17 && *state <= 19;
    case CDR_GWENDYLON:
        return has_item(cn, IID_CALIGARLETTER);
    case CDR_TWOBARKEEPER:
    case CDR_CALIGARARQUIN:
        return 1;
    case CDR_TWOTHIEFGUARD:
        return state_of(cn, CDR_TWOTHIEFGUARD) < 4;
    case CDR_TWOTHIEFMASTER: // new members
        return state_of(cn, CDR_TWOTHIEFMASTER) >= 3;
    case CDR_SWAMPCLARA: // Kelly's report
        return state_of(cn, CDR_SWAMPCLARA) < 5 && state_of(cn, CDR_KELLY) >= 15;
    case CDR_FORESTIMP:
        return state_of(cn, CDR_FORESTIMP) != 5;
    case CDR_FORESTBRAN:
    case CDR_GRINNICH:
        return 1;
    case CDR_SHANRA:
        return state_of(cn, CDR_SHANRA) < 5;
    case CDR_BROKLIN: // trades gold and silver
        return state_of(cn, CDR_BROKLIN) >= 11;
    case CDR_NOMAD: // salt for skins, dice, games, statues; they don't deal with strangers
        if (dlg_id(npc) == DLG_NOMAD + 1 || dlg_id(npc) == DLG_NOMAD + 5) return 1;
        return dlg_id(npc) != DLG_NOMAD + 4 && state_of(cn, DLG_NOMAD + 1) > 8;
    case CDR_CALIGARSMITH:
        return state_of(cn, CDR_CALIGARSMITH) > 0;
    case CDR_RAMMY: // whom the guard of Brannington looks for
        return state_of(cn, CDR_RAMMY) < 6 && state_of(cn, CDR_GUARDBRAN) >= 2;
    case CDR_FIONA:
        return state_of(cn, CDR_FIONA) >= 5 && state_of(cn, CDR_FIONA) <= 18;
    case CDR_ARKHATAMONK:
        if (dlg_id(npc) == DLG_MONK + 1) return state_of(cn, DLG_MONK + 1) < 7 && state_of(cn, CDR_RAMIN) >= 7;
        return dlg_id(npc) == DLG_MONK + 2 && state_of(cn, DLG_MONK + 2) == 7;
    case CDR_CAPTAIN:
    case CDR_JUDGE:
        return state_of(cn, CDR_CAPTAIN) > 0;
    case CDR_KIDNAPPEE:
        return state_of(cn, CDR_TRAINER) > 0 && state_of(cn, CDR_KIDNAPPEE) < 5;
    }
    return 0;
}

int dlg_aston_word(int cn, int state) {
    struct area3_ppd *a3 = set_data(cn, DRD_AREA3_PPD, sizeof(struct area3_ppd));

    if (!a3 || a3->seymour_state || ch[cn].level < ASTON_WORD_LEVEL) return 0;
    if (state && state != 5 && state != 9) return 0; // in the middle of his own story
    return !questlog_isopen(cn, 10) && !questlog_isdone(cn, 10);
}

int dlg_marker(int cn, int npc, int *flags) {
    const struct dlg_quest *q;
    struct military_ppd *mil;
    int state = 0, minlevel, maxlevel, have, need, id;
    char *label;

    *flags = 0;
    if (ch[npc].flags & (CF_PLAYER | CF_DEAD)) return DLG_MARK_NONE;

    id = dlg_topic(cn, npc);
    if (dlg_handin(cn, id, 0, &label)) return DLG_MARK_HANDIN;
    if (id == CDR_FORESTIMP && state_of(cn, id) == 3) return DLG_MARK_HANDIN; // enough bears

    if ((q = dlg_current(cn, id))) {
        state = state_of(cn, q->driver);

        if (state >= q->wait && questlog_isdone(cn, q->qnr)) q = NULL; // done, but the NPC has nothing new
    }

    if (q && q->item && dlg_carries(cn, q->item) && (dlg_takes(q, state) || (q->qnr == 6 && dlg_takes(q, q->open)) || !dlg_blocked(cn, q))) return DLG_MARK_HANDIN;

    if (q && !dlg_blocked(cn, q)) {
        if (dlg_ready(cn, q)) return DLG_MARK_HANDIN;
        if (id == CDR_LOGAIN && dlg_aston_word(cn, state)) return DLG_MARK_QUEST;
        if (state >= q->wait) {
            dlg_progress(cn, q, &have, &need);
            return q->qnr == 25 && have ? DLG_MARK_HANDIN : DLG_MARK_WAITING;
        }

        questlog_levels(q->qnr, &minlevel, &maxlevel);
        if (ch[cn].level < minlevel) *flags |= DLG_MARKF_LEVEL;
        return DLG_MARK_QUEST;
    }

    if (id == CDR_LOGAIN && dlg_aston_word(cn, state_of(cn, id))) return DLG_MARK_QUEST;

    if (ch[npc].driver == CDR_MILITARY_MASTER && (mil = set_data(cn, DRD_MILITARY_PPD, sizeof(struct military_ppd))) && mil->mis.count)
        return mission_solved(&mil->mis) ? DLG_MARK_HANDIN : DLG_MARK_WAITING;

    if (ch[npc].store) return DLG_MARK_MERCHANT;
    if (useful(cn, npc)) return DLG_MARK_USEFUL;

    return DLG_MARK_NONE;
}
