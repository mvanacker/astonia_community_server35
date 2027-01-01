# Hardcore characters

For players who want more at stake, in the same world as everybody else: a death costs 25 times the normal loss, there are no saves, and kills give 35% more experience. Decided by the user on 2027-01-01 ("can go with that for now, keep it on the radar"). How it is chosen and left, and everything under "Choices made here", is a proposal.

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

| Level | Normal loss | Exp/h | One death | Hardcore loss | Of all exp | Exp/h with the bonus | One death | Faster by | Pays off if he dies less than once in |
|---|---|---|---|---|---|---|---|---|---|
| 10 | 800 | 16,800 | 3 min | 9,999 | 100% | 20,700 | 29 min | 23% | 2.4 h |
| 25 | 5,000 | 41,900 | 7 min | 125,000 | 32% | 49,500 | 2.5 h | 18% | 16 h |
| 50 | 20,000 | 105,900 | 11 min | 500,000 | 8% | 120,700 | 4.1 h | 14% | 33 h |
| 75 | 33,600 | 233,500 | 9 min | 840,000 | 2.7% | 250,100 | 3.4 h | 7% | 49 h |
| 100 | 33,600 | 258,000 | 8 min | 840,000 | 0.8% | 258,000 | 3.3 h | 0% | never |

- All modelled, nothing measured. 75 is the mean of 70 and 80.
- The decision was made with 4, 7, 9 and 21 hours for a death, before missions paid by rank (docs/missions.md). Now it is 3 to 5 hours, and that is what the game tells players, without the bonus.
- At 100 the model's best way alone is missions with demons too low to give kill exp, so the bonus is worth nothing there. In a party, or wherever he kills demons within 10 levels, it is.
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

## More exp for kills

`player_kill_exp()`, called in `killshare_award()` after everything is shared as if nobody were hardcore. So his own part is 35% more, and nobody else gains or loses by it, neither party nor strangers.

Not included, as in Astonia 3: the bonus for the first kill of a kind, clearing a section, quests, missions and the demon lord's reward, pentagrams and their solves, shrines.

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
