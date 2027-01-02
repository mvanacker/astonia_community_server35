# Hardcore characters

For players who want more at stake, in the same world as everybody else: a death costs 25 times the normal loss, there are no saves, and all experience is 35% more and rare finds are 35% more likely. Decided by the user on 2027-01-01 ("can go with that for now, keep it on the radar"). How it is chosen and left, and everything under "Choices made here", is a proposal.

**Off by default.** `hardcore=1` in a config file or `AS35_HARDCORE=1` switches it on, the same for every area server. While it is off nobody can choose it, and a character who already has the mark is treated like everybody else and keeps it for later. A god can switch one area server until it stops: `/hardcore switch on`, `/hardcore switch off`.

Numbers and rules: `src/hardcore.h`, `src/hardcore.c`. Command and texts: `src/hardcore_hook.c`.

## Choosing and leaving (proposal)

| | |
|---|---|
| Who may choose | a character below level 5 who never was hardcore. A Seyan'Du starts over at level 1, but isn't new and can't choose it; who was hardcore before stays it |
| How he hears of it | one line at login until his first experience; `/hardcore` explains it |
| Choosing | `/hardcore join`, `/hardcore yes`, `/hardcore sure`. The first answer says what a death costs in hours at 25, 50, 75 and 100, and that nobody gives anything back. Saves he had are gone |
| Leaving | `/hardcore leave`, `/hardcore yes`, `/hardcore sure`, only out of combat and on a blue square. The bonus and the mark are gone, experience stays as it is, the next level brings a save |
| Coming back | never |

Leaving is never a way out of a fight. "Out of combat" is the rule for regeneration while moving (`regen_is_free()`, `src/regen.h`): a few seconds without a blow or spell, and nothing after him, whether it sees him or not; poison counts as combat too. It is checked at the first question and again at the last word, and he reads why it is refused.

Each question has its own word as the answer and waits 60 seconds, so sending the same line again never does it. Level 5 was taken instead of "the first quest": it is one number everybody sees, and the first quests are done within minutes.

## What a death costs

`hardcore_loss()`: the normal loss (`death_loss()` in `src/combat.c`, docs/economy.md, unchanged) times 25. The rest follows the normal rules:

- Nothing below level 10.
- Level and skills stay, as for everybody. 3.5 never takes a level back: when more is lost than was unspent, the character has spent more than he has, and must earn the difference before he can raise anything.
- While he is still behind, a death costs less, in the same steps as the normal loss: the second in a row costs 60% of the first.
- Never more than he has: one point of experience stays, which is level 1. That cap counts at levels 10 to 14, where 25 times the loss is more than all he has.

Normal player, typical gear, alone, dense pentagrams and missions, from `python tools/builds/exprate.py hardcore`:

| Level | Normal loss | Exp/h | One death | Hardcore loss | Of all exp | Exp/h with the bonus | One death | Pays off if he dies less than once in |
|---|---|---|---|---|---|---|---|---|
| 10 | 800 | 17,200 | 3 min | 9,999 | 100% | 23,200 | 26 min | 1.5 h |
| 25 | 5,000 | 39,400 | 8 min | 125,000 | 32% | 53,200 | 2.4 h | 9 h |
| 50 | 20,000 | 102,100 | 12 min | 500,000 | 8% | 137,800 | 3.6 h | 13 h |
| 75 | 33,600 | 217,600 | 9 min | 840,000 | 2.7% | 293,800 | 2.9 h | 11 h |
| 100 | 33,600 | 336,400 | 6 min | 840,000 | 0.8% | 454,200 | 1.8 h | 7 h |

- All modelled, nothing measured. 75 is the mean of 70 and 80.
- The decision was made with 4, 7, 9 and 21 hours for a death, before missions paid by rank (docs/missions.md). Now it is 2.5 to 5 hours without the bonus, which is what the game tells players, and 2 to 4 with it.
- The bonus is 35% at every level, also at 100, where most exp comes from missions. So every level takes 1/1.35 of the time: 26% fewer hours to any level.
- The last column leaves saves out: a normal character has up to three, so many of his deaths cost nothing.

### Which deaths

| Death | Everybody | Hardcore |
|---|---|---|
| A monster, trap, poison, drowning, in any area, the labyrinth, pentagrams and lords included | a save, or else the loss | 25 times the loss |
| Killed by a player | nothing, and no save is used | nothing |
| Arena tiles, also those in clan areas | nothing | nothing |
| After a lost connection | as with one: the character stays up to 5 minutes, lag control drinks and recalls for him | 25 times the loss |
| While a shutdown is announced | a save, or else the loss; he keeps his things | 25 times the loss; he keeps his things |
| The server crashes | everybody is back as he was at his last save, at most 2 minutes earlier | the same |
| Shrine of death in the random dungeon | saves gone, and the loss | 25 times the loss. The shrine of braveness pays about a whole level for it afterwards, which is still more from level 50 up |

The backpack goes into the body as for everybody.

## No saves

Nobody gives him one, and he is told: "Hardcore characters get no saves." A new level, the security potion (he keeps it, to sell), the holy relic in Brannington, the sphere in Rodney's world, the shrine of security, and `/saves` for gods. The shrine of living on the edge pays for saves, so it has nothing for him. Saves left over from a time with the switch off don't help. A new way to get a save must ask `hardcore_no_save()` first.

Two NPCs give lost experience back: a statue for Kir's nomad half of what is missing, the Buddha in Arkhata up to 0.5% of everything spent, once a day. Hardcore they give a tenth and 0.2%, as in Astonia 3; else one statue would undo half a death.

## More exp, from everything

35% more on every kind of experience (the user, 2027-01-01): kills, quests, missions and the demon lord, pentagrams and their solves, sections, shrines, exploring. One place: `give_exp()` (`src/tool.c`) asks `player_exp()`. Whatever gives exp goes through it, so nobody has to think of hardcore when he adds something new. Messages that name an amount show what he really gets (`player_exp()` again).

- Shared kill exp is shared first, as if nobody were hardcore. So his own part is 35% more, and nobody else gains or loses by it, neither party nor strangers.
- **No bonus on exp he had before**: what a statue or the Buddha gives back after a death, and the god command `/exp`, go through `give_exp_back()`. Whoever adds something that returns exp must use that.
- Exp taken away is not 35% more either.

## Better luck with rare finds

35% better chance (the user, 2027-01-01) on everything `rare_roll()` decides: magic items of a tier, armor pieces, templates with rare things, orbs of one skill (docs/fair-randomness.md), and on the essence of his own demon lords. Its own number, `HARDCORE_LOOT`. A chance of 1 in 1,000 becomes 1 in 741.

Not on ordinary loot: magic stones, gold, potions, the demon lord's stones. They are traded by the hundred, and 35% more of them would make the hardcore alt the best farmer of an account.

## What can't be abused

- **A hardcore member in a normal group** brings nobody anything: everybody rolls for himself, with his own luck, and the exp is shared before the bonus. So there is no reason to take one along, or to let him open or end something.
- **A hardcore alt that farms for normal mains** finds 35% more rare things and can trade what isn't bound. That is what the risk is worth: with 25 times the loss it is a poor way to farm where anything can kill him, and a fair one where not. If it gets out of hand, the smallest step is to bind rare finds of hardcore characters to the account (docs/binding.md). Not built.
- **Leaving** keeps the exp but ends the bonus for good, and there is no way back in.

## The mark

- Looking at him: "He is a hardcore character." How often he died only he and staff see, as for everybody.
- `/who`: `Name (W45, hardcore)`.

**For the Unreal client** (nothing is built): `SV_NAME` (docs/protocol.md) has a byte that is always 0, number 11 of the message, between the clan and the length of the name. Setting it to 128 for hardcore in `src/player.c` is enough; the name is sent again when somebody joins or leaves (`reset_name()`). The Unreal client reads names in `AstoniaConnection.cpp` and skips that byte, so it can come before the client shows anything. The community client reads it as the old "PK" status and draws signs like ++ behind the name for 1 to 5 only, so 128 changes nothing there. The client can then show a small mark beside the name, in the look window and the party list. For a button to choose it, `/hardcore` and its answers are plain text; two questions in a window would need an extension message.

## Telemetry

`hardcore` when somebody joins or leaves, and `hardcore=1` in `deathloss` and `levelup` (docs/telemetry.md): deaths, their cost and the speed of levelling can be compared with everybody else's.

## Saves of the character

The mark is bit 53 of the character's flags, as in Astonia 3 (`CF_HARDCORE`), unused in 3.5. When he joined and left is a new block, `DRD_HARDCORE_PPD`. No new save version is needed; an older server ignores both.

## Choices made here

- Level 5, a command instead of an NPC, and the Seyan'Du rule.
- The cheaper second death is scaled with the hardcore loss. Measured with the normal loss it would cost a tenth of the first.
- One point of exp as the floor. Hardcore at 10 to 14 loses everything he has, which is half an hour there.

## Open

The lead's defaults, until the user says otherwise:

- Choosing stays a typed command below level 5. James in Cameron, who offered it in Astonia 3, can do so later.
- A death after a shutdown was announced costs the full 25 times: there is time to log out.
- Losing all experience at levels 10 to 14 is fine.
- No +7 on skill limits, which Astonia 3 gave.
