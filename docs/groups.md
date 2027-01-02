# Parties (real groups)

Players who choose to play together: invite, accept, share the exp of kills nearby, talk, see each other's health. Code: `src/party.h` (overview), `src/party_logic.c` (rules), `src/party.c` (database, areas, commands, client), `src/killshare.c` (exp). Players see the word "party", because `/group` is already the chat channel for finding partners, and `ch[].group` is the faction of NPCs.

## Commands

| Command | Who | What |
|---|---|---|
| `/invite <name>` | the leader, or anyone without a party | invitation, open for 60 seconds, also to other areas |
| `/accept [name]`, `/decline [name]` | the invited player | answers the newest invitation, or the one from that player |
| `/party` | members | lists the members |
| `/p <text>` | members | party chat, channel 14; `/leave 14` mutes it, `/join 14` brings it back |
| `/party leave` | members | |
| `/party kick <name>`, `/party leader <name>` | the leader | |
| `/party help` | everyone | |

`invite`, `accept` and `decline` also work after `/party`. None of these names was used in 3.5; `/leave` and `/join` were (chat channels), so leaving is `/party leave`.

## Rules

- At most `PARTY_MAX` (6) members. An invitation creates nothing; the party starts when the first one accepts, and the inviter leads.
- If the leader leaves, the longest member who is online leads. When one member is left the party is over.
- A member who disconnects stays a member for 10 minutes (`PARTY_AWAY_SECONDS`) and keeps the lead.
- Invitations work like tells: whoever ignores the inviter or has `/notells` on never sees them, and the inviter reads "is not listening". They are only text (and a message for new clients), so they are allowed in a fight and never interrupt one.
- Against spam: one database command per second and player, one open invitation per target, 5 open ones sent and 5 received, 5 minutes before asking again after a no.

## Across areas

Every area is its own process. Three things could carry a party between them: the character's save, the chat server, and the shared database.

- The save only travels with its own character, so members would disagree as soon as one of them is offline.
- The chat server reaches every area at once but remembers nothing: a restarted area would know no parties.
- The database outlives area changes, disconnects and restarts, and every area already uses it.

So the database is the truth (tables `party`, `party_member`, `party_invite`, created at start like the others) and the chat server is the doorbell. A change is made by the database thread of the area where the command was typed, under one named lock (`get_lock`), so two areas can't both fill the last place. Then `PARTY_CHAT_CHANGED` names the characters concerned, and the areas they are in read the party again. Members in different areas report hp, mana, level and area to each other over the chat server, on change at most every 2 seconds and at least every 10; 25 seconds of silence means offline. Once a minute each area writes down which members it sees, which also reads the party again, so a missed doorbell heals itself.

## Exp

A party counts as one fighter for each member who did at least 10% of the players' damage (or landed the last hit). If none did but together they reach 10%, the party counts as one fighter. Fighters and strangers divide the pool as before (`killshare_split()`). The party puts the shares of its fighters together, adds the usual 25% for each member who is near and only supports, and splits that evenly.

| Kill worth 100 | Each gets |
|---|---|
| fighter and healer | 62 |
| six members, whoever fights | 37 |
| stranger 50% and fighter 50%, with two healers in the fighter's party | stranger 62, members 37 |
| party taps for 5%, stranger does the rest | stranger 100, party 0 |

The total is what the same number of fighters would get, never more, and healers in a party never cost a stranger anything. There is nothing to gain from tapping.

- The 10-level rule stays per player. For supporters it also goes by the strongest member who did the fighting: if he is more than 10 levels above the monster, supporters get nothing.
- A supporter gets exp as if the monster were at most 10 levels above him. Someone who does his 10% of the damage gets the full share, as before.
- Range for members is 20 tiles (`KILLSHARE_PARTY_RANGE`), for strangers 8 (`KILLSHARE_RANGE`); see "How near" below.
- Who only follows gets nothing: a supporter must have helped within the last 2 minutes (`PARTY_HELP_SECONDS`). Help is a blow at a monster, hit or miss, a hostile spell (warcry, freeze, a Pulse that slays one, everything that does damage) that reaches one, or a heal for a member. Walking, talking, spells for oneself and healing strangers are not. Arriving in an area counts as help once. When it wears off he reads why at the first kill he misses, and one act puts him back. The rule goes for exp, loot, quests and turns of missions alike, since all of them ask `party_near()`. It replaced "60 seconds without a step", which a healer standing still could fail and an alt taking a step a minute could not. No share either without a connection or dead. What it can't stop: an alt that really casts or strikes every 2 minutes; `/suspects` and `/party kick` are for that.
- The first kill bonus still goes to the killer alone, but for the guild master of the thieves (Reskin's quest asks for that first kill).

### How near

`killshare_party_near()` decides for everybody who only supports, and everything asks it: exp, military points and turns of missions, loot, quests, and the note that somebody hasn't helped. `char_dist()` counts a straight tile as 2 and a diagonal one as 3, so the range of 40 is 20 tiles straight and 13 diagonally, nearly a circle.

- Up to 8 tiles a member is near, walls or not, as before.
- From there to 20 tiles he must have a line of sight to the place of the kill (`los_can_see()`, walls and closed doors; light doesn't matter).
- A member who struck the monster himself counts from 20 tiles, in sight or not: he did his part and may have stepped round a corner. That goes against strangers too: a mage who does half the damage from 15 tiles gets his half if he is in a party. Without a party it stays 8 tiles.

Why 20: the 3D client shows about 10 tiles to either side and 14 ahead at its usual zoom, 17 and 24 with the camera far out. A fireball flies 24 tiles. A pentagram demon notices a player 10 tiles from its home and follows up to 20 (`startdist`, `stopdist` in `zones/4/pents.chr`; the same measure). So 20 is about what a player sees zoomed out, and a demon wherever it was led.

Why the line of sight: 20 tiles round a pentagram hold about 815 floor tiles instead of 140, but only 42% of them see the middle. Without it somebody could wait safely in the next corridor, or six could hunt in six rooms and share it all. Of the floor one can walk to in 20 steps 79% is in sight, so a party in one place loses little; whoever is round the corner is where he was with 8 tiles. In sight there are 3 to 5 pentagrams instead of 1 to 2, so a party can spread a bit and still share. An alt still has to help every 2 minutes, on top of it in the same area and within the 10 levels.

**More demons.** Pentagrams call more groups for a party, docs/pentagram_quest.md "More demons for a party".

**A group's last demon.** A group of dense pents counts for a mission and carries its loot once: the mission counts its last demon, the loot is on the first one called, whenever that falls. How often has a supporter no part in the last one? Modelled on the real maps of the three areas, walls counted, 20,000 groups in each; he stands anywhere up to so many steps from the pentagram, and how people really stand is a guess. The last column is how many of all groups a supporter misses though he was near another demon of it: what it would bring to credit everybody who was near any of them.

| Demons fall | Supporter within | 8 tiles (before) | 16 tiles | 20 tiles | 20 tiles, but near another |
|---|---|---|---|---|---|
| at their places | 10 steps | 28% | 1% | 1% | 1% |
| at their places | 15 steps | 49% | 13% | 7% | 3% |
| led up to 10 steps away | 10 steps | 41% | 6% | 3% | 3% |
| led up to 10 steps away | 15 steps | 53% | 16% | 10% | 8% |
| led up to 20 steps away | 15 steps | 67% | 33% | 24% | 20% |

## Quests that ask for a kill

They count for the killer and for every member who gets exp for the kill (`killshare_credit()`, called by the `CDT_DEAD` code of the areas), whoever lands the last hit. Each member's own quest must be at that point, and each counts for himself. A new quest of this kind should use the same call.

| Quest | Code |
|---|---|
| 30 sentinels (each goes on when he has his 30) | `brannington.c` |
| the head robber (Broklin) | `bran_forest.c` |
| the book eater (Tracy), Ramin's undead | `arkhata.c` |
| robbers for the thieves' guild | `exkordon.c` |
| the Commander's demon; if a soldier lands the last hit, only his leader's | `fdemon.c` |
| imps, the spider queen | `forest.c` |
| Clara's beast | `swamp.c` |
| Reskin's guild master | `death.c` |

Still the killer's alone: what is a test of one person (gatekeeper, Fiona's gladiators, the title for Islena), what sets a player back (killing the thief master, the werewolf at Shrike), the glow that turns a weapon into a quest item, and the bonus for clearing a section, which is exp and not a quest.

## Governor missions

In **dense pents** a group of demons counts for the mission of every member who fights, by as much as he gets of its exp: 25% more a member, split evenly. So each gets 5/8 of a demon in a party of 2, then 1/2, 7/16, 2/5 and 3/8 in a party of 6. Fractions are kept for each player, in 400ths of a demon (`MISSION_DEMON_PARTS`, `mission_party_parts()`), also for his next mission and after logging out. The mission shows whole demons.

- **Who fights**: the player who did most of the damage, and the members of his party who are near and have struck, cast at an enemy or healed a member within the last 30 seconds (`killshare_fighters()`). Their level makes no difference: kill exp falls off for somebody far above the demons, a mission never does.
- **Nobody gains by somebody without a mission**: a member who fights but has no mission for these demons still takes his part of the split, and it counts for nobody. Who only stands there isn't in the split at all.
- The rules of a mission stay: the exact level of the demon, within 10 of the player's own when he takes it. However many levels he gains after that, it goes on counting.

In **3.5's pents** (`/pents old`) a demon counts for one mission, in a party too, so six members don't finish six missions with the kills for one. If the player who did most of the damage is in a party, its members take turns: next is the one whose last turn is longest ago among those who had a part in the kill (struck it, or are near and helping), whatever their level, and whose mission still needs demons of that level. So healers finish missions too. If nobody's mission fits, or without a party, it stays with who did most of the damage. Silver missions are not shared: only the wall someone digs himself counts. Code: `killshare_mission()`. The demon lord at the end hunts and pays the player whose mission it was (`docs/pentagram_quest.md`).

## Fighting each other

3.5 knows no `/allow`: `can_attack()` decides by place. In arenas everybody can be hit, clan mates too; in arena tiles of clan areas not clan mates and allies; outside only clans in feud, within 3 levels. That stays.

`party_spares()` comes on top, for spells that hit an area (fireball, fire ring, lightning ball, flash, freeze, warcry): they skip members of the caster's party. In a plain arena only while someone from outside the party is there to fight; two members alone in it are having a duel, and everything hits. Swings, Surround hits included, are not changed, so a party is no shield in a clan war.

## Loot

Every member who gets exp for a kill finds loot of his own in the body and takes it himself: docs/looting.md, "Group loot". `party_id(cn)` is the party of a player, `party_near(ID, victim, who)` fills in the members near a kill who may share in it, with character numbers in this area. `killshare_award()` and `killshare_looters()` show their use.

## Tests

`tests/unit/party_test.c` (rules, messages), `tests/unit/killshare_test.c` (the split, the turns of missions, and that no mix of parties and strangers gets more than the pool), `tests/unit/lootshare_test.c` (group loot), `parties()` and `group_loot()` in `tests/smoke/smoke_test.py` (four characters, two areas).
