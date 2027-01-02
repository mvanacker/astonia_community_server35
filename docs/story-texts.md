# Story texts

Every line of text we wrote ourselves, with place and speaker, so it can be read and changed in one go. The original game's text is not in here. To change a line: change it here and in the file named with it; `tests/unit/story_texts_test.py` fails while the two differ. `%s` is the player's name.

## Clues between the regions

Three threads run through the regions: who wakes the dead (**skulls**), who may rule (**seal**) and where the demons come from (**gates**). A region answers one question and raises one. Each clue is one line, said when that person's own story is over; players who finished it long ago hear it on their next visit. Nobody explains the whole. Three things stay open and no line may answer them: who broke the seal, whether Ishtar still appears, and how it ends.

### The skulls

**Cameron: Gwendylon**, after the fourth skull, before "I do not have any more work" (src/cameron.c)

> One thing troubles me, %s. There is a number chalked inside the last skull, in a merchant's hand: two hundred and eleven. One does not number four skulls.

- Answers: Where did Moakin get his skulls? They were delivered.
- Raises: Who delivers skulls by the hundred?
- Checked against: `BOOK_LOISAN1` in src/book.c (Moakin made his skulls from ones Loisan showed him), Gwendylon's own lines in src/cameron.c

**Below Aston: Imperial Commander**, after the smugglers' leader is dead (src/below_aston2.c)

> One more thing, %s. The last page of that book is a delivery list: skulls, numbered, by the crate. The last crate went to Brannington. It doesn't say who paid.

- Answers: Who moves the skulls? The smugglers.
- Raises: Who paid, and what does Brannington want with them?
- Checked against: the commander's lines about the contraband book in src/below_aston2.c

**Brannington: Spirit in the crypt**, after the relic is back (src/brannington.c)

> I watched the Necromancer from down here. He read one letter again and again, and it was short: 'Do as Moakin did. The skulls are paid for.' There was no name on it.

- Answers: Who got the skulls, and who taught him?
- Raises: Who writes the letters? (Not answered on purpose.)
- Checked against: the spirit's lines in src/brannington.c (he watches "from below here"), Moakin in src/book.c

### The seal

**Exkordon: two library books, 4 and 11 below**, the bookcases of the library (src/exkordon.c)

- Answers: What is the emperor's plaque? Every emperor signs it before he is crowned.
- Raises: What does he sign?
- Checked against: Kelly on the plaque in src/aston.c, plaque in zones/36/Caligar_Palace.itm

**Nomad plains: Kir Laas, in the monastery**, after Sarkilar's letter (src/nomad.c)

> She promises him land that only an emperor could give, as if she knew that there is none. I wonder who carries the news to her.

- Answers: What was Sarkilar promised, and by whom?
- Raises: How does Islena know that the throne is empty?
- Checked against: `BOOK_EVILKIR` in src/book.c (the letter, signed Islena)

**Caligar: Homden**, after his story about his brothers (src/caligar.c)

> You wonder what they need the plaque for? Grendom always says that a dead man forgets his name, but not his signature. I never found out what he meant by it.

- Answers: Why do the Carmin need the plaque to raise the emperor? Because of his signature.
- Raises: What does a signature bind a dead man to?
- Checked against: Homden's and Glori's lines in src/caligar.c, Grendom Carmin in src/aston.c

**Aston: Kelly**, after the plaque is back (src/aston.c)

> I always took this plaque for a list of names, %s. But there is writing above the first one, in letters I cannot read. This is no list. They all signed something.

- Answers: What did the emperors put their names to? A text, not a list.
- Raises: What does it say, and who can read it?
- Checked against: Kelly's lines in src/aston.c; letters nobody can read: `SIGN_EDEMON1` in src/book.c

### The Imperial Vault

The seal again, long before Kelly's plaque (docs/vault.md). All other lines there are v3's.

**Aston: Carlos**, for the scroll (src/aston.c)

> I can read every word of it, and it is of no use to us. The last line is for the emperor's name. I will keep it nonetheless.

- Answers: What is the ritual? One that only an emperor can end, with his signature.
- Raises: What does it hold back, and who signs now?

**Aston: Carlos**, when one of his two quests is told and he begins the other (src/aston.c)

> Hello again, %s. I have another mission for thee.

**Imperial Vault: Rouven**, when he hears of the tunnel (src/below_aston2.c)

> Past the swords, past the books, and straight at the emperor's wall. I have known tax collectors with less purpose.

- Raises: What did the demons want there, and who told them the way?

**Imperial Vault: Rouven**, for the journal (src/below_aston2.c)

> Thank you, %s. I had hoped for plans of the sewers.

**Imperial Vault: Rouven**, with the key; the first sentence is v3's (src/below_aston2.c)

> Take this key and when you find the scroll return to Carlos. The officer in there has the other key. He won't hand it over.

**Imperial Vault: the journal of Seyan I**, `BOOK_SEYAN` (src/book.c)

> Ishtar came to court and brought a plaque with room on it for many names.

> Ishtar asked for my name, and for my sons' names. I asked what for. So that it lasts, he said, and spoke of the harvest.

> Whoever follows me shall sign as Seyan too, whatever his mother called him. My eldest is not pleased. He had got used to Egbert.

> I have signed. It was a warm day and my hand was cold until evening.

- Answers: Why is every emperor called Seyan, and his guard Seyan'Du? The name belongs to the signature.
- Raises: What did he sign? Nobody in the vault knows.
- Checked against: Kelly's lines in src/aston.c (she mourns a Seyan she knew)

### The gates

**Swamp: Clara**, after the swamp beast is dead (src/swamp.c)

> One thing is still on my mind, %s. When the first beasts came out of the swamp, they were not hunting. They were running. I would like to know from what.

- Answers: Why did the beasts leave the swamp? They fled.
- Raises: From what?
- Checked against: Clara's lines in src/swamp.c, `BOOK_SWAMP` in src/book.c

**Forest: Hermit**, after the spider queen is dead, right after "I know not why these demons have come" (src/forest.c)

> All I can tell thee is that their tracks begin in the middle of a clearing, as if somebody had opened a door there. I found no door.

- Answers: Where did the demons come from? Out of nothing, in a clearing.
- Raises: Who opened a door there?
- Checked against: the hermit's lines in src/forest.c

**Arkhata: Jada**, when she has the Darkness Blade (src/arkhata.c)

> Strange. Thou hast carried it all the way up here and not cut thyself once. This was made to open something, %s, not to cut. And there is a name on the hilt: Cerasa.

- Answers: What is the source of the evil? Something made to open, by the Cerasa.
- Raises: What does it open?
- Checked against: Jada and Ramin in src/arkhata.c, the blade in zones/37/test_chest.itm, `BOOK_EDEMON4` in src/book.c (the Cerasa opened a demon gate before they left)

The order in which players meet the clues follows the levels, not the threads: Cameron, swamp, forest and Exkordon come early, Kelly has the last word on the plaque.

No clue yet: the fire and ice caves (their diaries already carry the gates and the seal), the towers, the Labyrinth, and Grimroot, which has no driver in this repository.

## The library of Exkordon

The bookcases show a random book at each look (src/exkordon.c, `bookcase()`). The titles are the original ones. Book 3 (alchemy) and the books that belong to the riddle of the coloured tiles are unchanged. Books 4, 5, 8 and 11 belong to the story, the others are only jokes on their titles.

**0. Tales of Two Towns by Karl Dicker**

> 'It was the best of towns, it was Exkordon.' The other town is Aston, and it comes off badly.

**1. The Art of Warfare by Hun Yu**

> Chapter one: know thine enemy. Chapter two: know thyself. Chapter three: if neither helped, know the way out.

**2. Chris Maas visits Carol by Karl Dicker**

> A miser is visited by three ghosts in one night and gives all his gold away. In Exkordon he would have hired a guard for the door.

**4. The rise and fall of the Seyan Empire by Takitus**

> The rise takes nine volumes. Every emperor, Takitus writes, signs the plaque before he is crowned. 'I asked what it is that he signs. Nobody could tell me.' The volume on the fall is empty.

**5. History of Ancient Astonia by Chiasmaphora**

> The ancients left us towers, tunnels and diaries. The diaries agree on one thing: the other side started it. Chiasmaphora has found none that was written after the year 103.

**6. Treatise on the Mastery of Mana by Mage Niuma**

> 'Never cast thy last spell. Thou wilt need it to get home.' The other four hundred pages say the same, with drawings.

**7. The Song of the Warrior by Sir Regis Le Voleir**

> Eighty verses about a sword and one about his wife. The one is better.

**8. The Book of Ishtar, Anonymous**

> He taught us to read, to build and to fight, and he answered all our questions. Only when we asked what he had done before he came to us, he said that it was late.

**9. Concessions to Fear by Kentindher**

> 'On the stairs to the crypt I remembered an errand in town.' An honest book.

**10. Poems of War and Homecoming by Melthold of Anten**

> There are forty poems of war. The page for the homecoming is blank.

**11. Memoires of a Lady-in-Waiting by Dame Sakanor**

> 'His Majesty went in to sign the plaque, came out as white as his collar and asked for wine. I waited.' She does a lot of waiting.

**12. Comprehension and Expression by Master Getsades**

> The author fears that few will understand him. He is right.

**13. Great Astonian Thinkers by Master Riotan**

> It is a very thin book.

**14. A Portrait of the Seyan'Du as A Young Mage by Esjamocey**

> The first sentence goes on for eleven pages. By then the young mage has nearly found his hat.

**15. Critique of Pure Courage by Imanel Dique**

> 'Courage without reason is blind. Reason without courage is still at home.'

**16. Collected Essays by Lindmar the Elder**

> On salt. On bridges. On the rudeness of merchants. On the rudeness of merchants, continued.

**17. The Reforming of Curves by Master Elyosod**

> Geometry, and quite dry. Someone who expected another sort of book has left disappointed notes in the margin.

**18. Advanced Agility in Forty-two Steps by Seyan'Du Bartoshi**

> 'Step one: put down this book.' Nobody seems to have read step two.

**19. The Oath by Sheney**

> The heroes swear an oath in the first chapter and spend nine hundred pages regretting it.

**20. The Strife for Light by Father Ignato**

> Father Ignato writes against torches, which make the faithful lazy. The later pages are hard to read. They seem to have been written in the dark.

**21. The Aston Years by Lord Ironborn**

> Lord Ironborn did not care for Aston. He stayed for thirty years and wrote down the price of every meal.

**22. Luctim - Superstition or Reality? by Mintu the Enlightened**

> Superstition, says the first half. The second half was written after a journey, and says nothing at all.

**23. I Have, Alas by Goytila**

> 'I have, alas, studied magic, law and alchemy, and am no wiser than before.' The bill from the academy is still in the book.

**24. A Midwinter Day's Wake by Pearshaks**

> Three couples lose their way in a snowed-in forest. In the end all of them are married, some of them to the right person.

**25. Fama Fraternitatis by Valentin Andreae**

> The pamphlet of a brotherhood so secret that it had to be printed twice.

Checked for the story books: no diary in src/book.c has a later date than day 177 of the year 103; "Ishtar was here to teach us" (Kelly, src/aston.c); the plaque has the signatures of all emperors (Kelly).

## Other lines

**Arkhata: the clerk in the fortress**, after "Thou hast failed me", so that the quest can be tried again (src/arkhata.c)

> But the next transport leaves in two days, and the notes for that one are gone as well.

**Swamp: the sign in the hut of Clara's camp**, where the Long Tunnel began (src/base.c, docs/long_tunnel.md)

> The Long Tunnel. Closed by order of the Imperial Army. The creepers dug too much, and the roof came down on them. There is nothing left to fight for down there. Clara

- Checked against: Clara commands the camp for the Governor (src/swamp.c), the tunnel's monsters were called Tunnel Creepers (retired/long_tunnel/tunnel.chr)

**Swamp: the shaft beside it** (src/base.c)

> A few steps down the shaft is choked with broken rock and wet clay. Nobody will get through here again.

**Cameron: Logain**, from level 8 until Seymour in Aston has been met (src/cameron.c)

> Hail thee, %s. A rider from Aston sat at this table. Seymour, Staff Sergeant of the Seyan'Du, is looking for strong arms, and thine are strong enough by now.

> Take the road through the woods north-west of town and follow it to its very end. Aston lies behind them. Ask for Seymour there, he has work for thee, and a rank.

- Checked against: Seymour's own lines in src/aston.c (Staff Sergeant, hires strong looking adventurers, offers rank), the path in zones/1/cameron.map that ends at the passage to Aston

## Hints for newcomers

In the help window of the client, each once in a character's life (src/hints.c). `#` opens the window, `$` starts a new line. Keys and names of buttons are those of our client; change them here when the client changes them.

**Hint**, at the first login

> #Welcome to Astonia 4, %s.$Click the ground to walk and a person to talk. James is close by and has work for you.$/hints off ends these hints, /hints on brings them back.

**Hint**, before the first two enemies close together in sight, up to level 12

> #Two of them, and two at once are more than twice the trouble. Let one see you, step back around a corner and fight him there. Or stand in a doorway, where only one can reach you.

**Hint**, in the dark, torch in the hand

> #It is dark here. Press I for the inventory and right-click the torch in your hand to light it.

**Hint**, in the dark, torch in the backpack

> #It is dark here, and you carry a torch. Press I for the inventory, click the torch, click the place for your left hand, then right-click it there to light it.

**Hint**, in the dark without a torch

> #In the dark without a torch? Here is one, in your left hand. Press I for the inventory and right-click it to light it. The merchants have more.

**Hint**, after the first kill

> #Your enemy is down. Click the body to see what is in it, then click what you want to keep.

**Hint**, in front of Lydia or Gwendylon with what she wants

> #You have what she asked for. Click her to talk, then choose to hand it over.

**Hint**, a minute in Cameron without a quest

> #An exclamation mark over somebody's head means work for you. Click him to hear what it is.

**Hint**, with the first open quest

> #Your quests stand below the small map, with what to do now. Click one to see the place on the large map. Click Line off there, and dots on the ground lead you to it.

**Hint**, leaving the village, fighters

> #Out here things may turn on you. Click an enemy to attack him, and press E for your Warcry: it slows all who stand around you.

**Hint**, leaving the village, mages

> #Out here things may turn on you. Before a fight hold SHIFT and press R for Bless, then E for Magic Shield. It takes the blows until it is used up.

**Hint**, leaving the village, mages

> #Lightning is your weapon. Press R for a Flash when enemies are close, and E to throw a ball at one who is still far off.

**Hint**, after that, everybody

> #Your skills are on Q, E, R and F, with more places while you hold SHIFT, ALT or both. Click a place on the bar at the bottom to put another skill there.

**Hint**, the first shop

> #In a shop a click buys. To sell, right-click your own things. Point at something to see what it is and what it costs.

**Hint**, beside a chest of the first quests

> #That chest may hold what you are looking for. Click it to open it. If it is locked, somebody in this place had the key: search the bodies.

**Hint**, something on the pointer for half a minute

> #You still hold something on the pointer. Press I and click a free place in the backpack to keep it, or click the ground to drop it.

**Hint**, experience for a main skill

> #You have experience to spend, and only what you spend makes you stronger. Press C and click the + beside a skill.

**Hint**, in Cameron from level 8, before he has spoken to Logain about it

> #A rider came from Aston with word for strong arms. Logain in the tavern of Cameron knows more.

**Hint**, after Gwendylon's four skulls

> #If a quest is still too hard, do an old one again for some experience. Press L for the quest log and click Do again beside it.

**Hint**, a quiet moment, with a potion

> #Keep an eye on the red orb: it is your life. When it runs low press 1, 2, 3 or 4, and you drink the first potion in that column of your backpack.

**Hint**, a quiet moment

> #In the inventory a click picks up and a right click uses or wears. Out in the world a right click only looks, and never does any harm.

**Hint**, a quiet moment, fighters, from level 2

> #A fighter does best when his weapon skill, Attack and Parry grow together. Then come Immunity, against spells, and Tactics.

**Hint**, a quiet moment, mages, from level 2

> #A mage does best with Lightning, Magic Shield and Immunity. Raise Dagger or Staff a little too, and he is hit less often.

**Hint**, a quiet moment, from level 2

> #Press ENTER, say something, and press ENTER again: those around you hear it. To speak with the whole world type /join 2 once, then /c2 before your words.

**Hint**, a quiet moment, from level 5

> #Want to buy or sell? The Market Keeper, in a small house on the eastern side of Cameron, knows what players everywhere offer. What you earn waits with him.

**Hint**, a quiet moment, from level 8

> #Jeremy in Aston sells the Orb of Enhancement. Take a piece of gear with a bonus on the pointer and right-click the orb: every bonus on it grows by one.

**Hint**, a quiet moment, from level 8

> #Stairs in Aston lead down to the Pentagrams. Touch one and demons come. When enough of them are lit, all who helped gain experience.

**Hint**, a quiet moment, from level 8

> #The demons of the Pentagrams leave gear with bonuses, and Earth, Fire and Ice Stones. Take a stone on the pointer and right-click your orb: it grows stronger.

**Hint**, a quiet moment, from level 8

> #Gear with bonuses wears out in use. Take it on the pointer and right-click silver to mend it, or gold to make it better than it was. Both lie in the mines north of Aston.
