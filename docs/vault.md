# The Imperial Vault

Three quests below Aston, brought back from v3: The Imperial Vault (61, Carlos, 20,000 exp), Tunnel Magics (62, Rouven, 10,000) and Chronicles of Seyan (63, Rouven, 10,000). Level 26 to 28, one visit, once per character. What they are about and why is in docs/story-vault.md, the lines we wrote are in docs/story-texts.md.

## The way through

1. **Carlos** (Aston, 131,172) tells of the ritual from level 26 on. The stairs are next door, at 142,171.
2. **Rouven** (area 26, 67,225) sends everybody who doesn't come from Carlos back to him. First he wants to know what drove the guards mad: through the armory (west) to the steps at 23,145, into the tunnel, to the burning skulls at 53,146, and back to tell him.
3. Then the **journal** of Seyan I: a shelf in the archives (east) at 98,156. It can be read.
4. For the journal he gives the key to the treasury behind him (door at 67,209). The **officer** in there (67,176) has the key to the emperor's vault (door at 67,187), where the shelf at 62,188 holds the **scroll** for Carlos.

"Repeat" to Rouven after that replaces a lost key.

## Rules

- **Nothing without the quest.** The skulls count only while quest 62 is open, and the quest is done when Rouven hears of it. A shelf gives the journal or the scroll only while its quest is open, and not to somebody who carries one. In v3 the skulls finished the quest for everybody, and each click gave another book.
- **Carlos' two quests** (this one and the staff, 20) have a state each. `dlg_topic()` (src/dialogue_table.c) says which one he talks about, in the window and aloud; "repeat" starts neither over that is done. The scroll goes before everything else, and while a window plays he stays with the quest it opened with (`dlg_subject()`): telling a quest again sets its state back for a moment.
- **Saves:** the two states are in a record of their own, `struct vault_ppd` (src/vault_ppd.h, `DRD_VAULT_PPD`), so the save version stays as it is.
- **Keys and books** have the item IDs 0x14000010 to 0x14000013 (src/item_id.h). The doors name their key in their `arg`.
- **Exp** comes from the quest log and the usual kills. Each of the four kinds has a first-kill class (608 to 611), as all 3.5 monsters do.

## The fights

| | Number | Level (v3's numbers would be) | Comes back after |
|---|---|---|---|
| Vault Guard | 49 | 24 (26) | 10 minutes (v3: 140 seconds) |
| Burrow Fiend, in the tunnel | 12 | 26 (26) | 10 minutes |
| Vault Scholar, in the archives | 23 | 23 (28) | 10 minutes |
| Vault Officer, with the second key | 1 | 26 (28) | 1 minute (v3: 200 seconds) |

The officer comes back after a minute so that the next player doesn't wait for the key; the way past him is short, so he stops nobody who comes back with the scroll.

They were converted as 3.5 did with its own: no Bless and Magic Shield beside Tactics, `balanced=1`. That made them too strong for one player of level 26: pairs of guards killed a warrior in the third fight. So their values are lower than v3's. What made the scholars deadly was mana: two or three of them flash at once from afar, and somebody in armor can't run from them. Now each has mana for a few flashes and then only the staff. To tune them, change `V_MANA` first.

Played by a scripted warrior of level 26 (six plain magic items with +3 or +4, 45 hitpoints, offense and defense 240, immunity 45), alone, without potions and without ever running away: 20 minutes from Carlos and back to him, 52 kills, no death, never below 24 of 45 hitpoints. Armory 5 minutes, tunnel 2.5, back to Rouven 2, archives 4, treasury and officer 3.5, way out 2.5. The tightest spot is behind the treasury's door, where up to three guards come at once (11 hitpoints left in another run). A mage has not been played.

The tunnel is dark. Without a light the fiends hardly see anybody, and nobody sees them.
