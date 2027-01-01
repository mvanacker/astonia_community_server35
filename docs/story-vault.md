# The Imperial Vault (design, not built)

Three quests stand in our quest list by name only: "The Imperial Vault", "Tunnel Magics" and "Chronicles of Seyan". The old v3 server still has them whole: the map, the guards, the items and Rouven's lines. 3.5 took them out, and I found no reason written down. This design brings them back and ties them to the seal.

**Level** 26 to 28, alone or in a small group. **Place**: a cellar under Aston, 100 by 100 tiles, stairs in the empty room next to Carlos. **Rouven** stands at the bottom: armory to the left, archives to the right, treasury behind him. All three are one visit.

**Already in v3:** 49 guards and 23 scholars gone mad, 12 burrow fiends, one officer, Rouven, two keys, the scroll, the journal, the burning skulls. **New here:** what is marked *new*, and nothing else.

## 1. The Imperial Vault (Carlos, 20,000 exp)

- **Steps:** Carlos wants a ritual that may stop the attacks on the city. The only copy lies in the emperor's own vault. Rouven gives the first key once his two quests are done, the officer in the treasury carries the second. Bring the scroll to Carlos.
- **Finds out** (*new*): the ritual is real and it is old. Every emperor has held it once. It ends with a signature, and only an emperor's will do.
- **Leaves open:** what the ritual holds back, and what happens now that nobody can sign.
- **Lines:**
  - Carlos, v3: "The only known copy of this ritual was on a scroll stored in the Imperial Vault."
  - Carlos, *new*: "I can read every word of it, and it is of no use to us. The last line is for the emperor's name."

## 2. Tunnel Magics (Rouven, 10,000 exp)

- **Steps:** find out why the guards went mad. Fight through the armory into the tunnels behind it, find the pile of burning skulls, report back.
- **Finds out:** the skulls drove the guards mad, and demons dug their way in. *New*: their tunnel runs past the armory and the archives and ends at the treasury wall, a few feet short.
- **Leaves open:** what they wanted there, and who told them the way.
- **Lines:**
  - Rouven, v3: "Carlos sent you for a ritual? Did he mention the place is cursed?"
  - Rouven, *new*: "Past the swords, past the books, and straight at the emperor's wall. I have known tax collectors with less purpose."

## 3. Chronicles of Seyan (Rouven, 10,000 exp)

- **Steps:** find the journal of Seyan I in the archives, among the mad scholars, and bring it back. *New*: it can be read, two short pages.
- **Finds out** (*new*): Seyan was the first emperor. Ishtar brought him the plaque, and he signed without being told what for. Every emperor after him took the name Seyan with the signature. So the guard is called Seyan'Du, and so Kelly can mourn a Seyan she knew herself.
- **Leaves open:** what they all signed. Kelly's plaque asks the same at level 55.
- **Lines, all** *new*:
  - Journal: "Ishtar asked for my name, and for my sons' names. I asked what for. So that it lasts, he said, and spoke of the harvest."
  - Journal: "I have signed. It was a warm day and my hand was cold until evening."
  - Rouven: "Thank you, %s. I had hoped for plans of the sewers."

## How it fits

It stands beside the hints in Exkordon's library (an emperor signs before he is crowned) and long before Kelly's plaque. Whoever has seen all three can guess that the emperors were part of something. Nobody says that they were the lock, who broke it, or where Ishtar is. Checked against `src/aston.c` (Kelly, Carlos), `src/book.c`, `src/caligar.c` and our own `docs/story-texts.md`.

**Reward:** the experience from the quest list, 40,000 in all, about half of level 26. No item; the guards carry a little gold, as everywhere. Once per character.

## What has to be built

1. **Map:** copy the vault into area 26. The spot is empty there. Add the stairs in Aston.
2. **Rouven and Carlos:** port their lines, with quest windows and markers. In v3 Carlos kept his staff quest back until the vault was done. Here he offers both, so nobody loses a quest he has already begun.
3. **Three v3 mistakes to leave behind:** the skulls finish the quest for players who never got it; the shelves hand out a scroll and a journal at every click; "repeat" with Carlos can restart the wrong quest.
4. **Saves:** a small record of its own, so old saves stay as they are.
5. **Fights:** the guards are v3's. Play them once at level 26 and tune.
6. **3D:** walls, shelves and floors in the new client. The guards are ordinary soldiers and mages; the burrow fiend and the burning skulls may need models.
7. **Tests:** each quest from start to end, and one run through the vault in the smoke test.

## Decisions for you

1. **Bring back what 3.5 took out?** I suggest yes. The place is finished work and fills a gap in the seal thread.
2. **Do all emperors take the name Seyan?** It explains Seyan'Du and Kelly's sentence, but it is our invention. Otherwise Seyan is just the first one, and Kelly's sentence stays odd.
3. **May the journal say that Ishtar brought the plaque?** It is the strongest hint before level 55. Otherwise the journal only says "a teacher".
4. **What does Carlos do with the scroll?** I suggest he keeps it, useless, until arc 5 needs it.
5. **Level 26 to 28?** That is what the quest list says.
