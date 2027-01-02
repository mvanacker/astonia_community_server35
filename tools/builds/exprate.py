#!/usr/bin/env python3
"""Modelled experience per hour of penting plus governor missions, solo. See README.md.

    python exprate.py run                 # simulate every level, class and style, writes exprate.json (minutes)
    python exprate.py show                # the tables from exprate.json
    python exprate.py one --class warrior --level 50 --style normal [--gear max] [--set walk=2 ...]
    python exprate.py sweep --level 50    # which assumption moves the result most
    python exprate.py missions            # exp and military points per hour by level and class, hours to 100, rank against level
    python exprate.py lords               # the demon lord after a mission: how long he takes and what he pays
    python exprate.py orbs                # hours of penting for an orb of one skill from the lords
    python exprate.py lordhits            # what his marked attacks cost against his blows, and the fight with and without them
    python exprate.py regen               # 3.5's regeneration, standing, against Astonia 4's, out of combat
    python exprate.py kinds               # 3.5's pentagrams against dense ones, the groups of src/demonkind.c

Everything here is a model. The rules are the server's (each function names its source), how a player behaves is
a guess, listed in ASSUME."""

import argparse
import json
import multiprocessing
import os
import random
import re
from functools import lru_cache

import character as c
import combat as k
import demons as dm
import pentmap as pm

HERE = os.path.dirname(os.path.abspath(__file__))
TICKS = k.TICKS
DAY = 7200  # seconds of a game day, date.c DAYLEN
MISSION_BELOW, MISSION_ABOVE, MISSION_MIN, MISSION_MAX = 10, 10, 7, 118  # mission.h
MISSION_POINTS_MIN, MISSION_POINTS_DIV, MISSION_EXP_WORTH = 8, 3, 13 if c.NO_LIMIT_FILE else 16  # mission.h, MISSION_EXP_WORTH_NOLIMIT without the limit
RANK_RULES = 24  # mission.h ARMY_RANK_RULES
DAY_POINTS = 10  # and per mission in 3.5, 7 to 13
RANKS = 46  # mission.h ARMY_RANKS, rank n takes n^3 points
REGEN_WAIT = k.REGEN_WAIT / TICKS  # seconds

ASSUME = {  # name: (value, low, high): what a player does, guesses
    'loot': (1.0, 0.3, 3.0),       # seconds per kill for picking the next target and looting
    'touch': (0.7, 0.4, 1.5),      # seconds to use a pentagram
    'walk': (1.15, 1.0, 1.5),      # real way / shortest way
    'trip': (300, 120, 600),       # seconds to the governor in Aston and back
    'active': (0.85, 0.7, 1.0),    # share of the hour really spent playing (chat, selling, repairs)
    'length': (400, 50, 400),      # demons per mission where the player picks the length ('linear')
    'potion': (40, 0, 64),         # hp of a healing potion, drunk below 40% hp by the normal and daring player
    'dodge': (0.7, 0.3, 0.95),     # heavy blows of a big demon he steps out of, whoever else strikes him (escape.c); none with one on each of his four sides
    'clear': (0.4, 0.2, 0.8),      # how often a caster has a clear line past the demons in front of him
    'online': (1, 1, 4),           # players in the area: more pentagrams per solve (pents.c set_pent_solve_cnt)
}
STYLES = {  # pull: guards within so many steps join; rest: hp, mana share before the next fight; potions: at most per hour
    'prudent': dict(pull=6, rest=0.9, potions=0, kinds=('safe-8', 'safe-4', 'safe', 'safe+4', 'tough', 'bolt safe-8', 'bolt tough')),
    'normal': dict(pull=8, rest=0.75, potions=15, kinds=('bold', 'safe-8', 'safe-4', 'safe', 'tough', 'bolt', 'bolt safe-8', 'bolt tough')),
    'daring': dict(pull=8, rest=0.9, potions=60, kinds=('bold', 'safe-8', 'safe-4', 'safe', 'tough', 'bolt', 'bolt safe-8', 'bolt tough')),
}


THROWS = os.environ.get('THROWS', 'passing')  # a mage runs from pentagram to pentagram and burns what comes at him with Flash, Fire Ring and Pulse. 'passing':
# one Fireball per group on the way in, no Lightning Balls. 'stand': throws whenever nobody is beside him, as if standing still cost nothing. 'one': as 'passing', and one Lightning Ball too
RUNS_ON = os.environ.get('RUNS_ON', '0') == '1'  # seconds in which nobody is in reach and he does nothing count as steps to the next pentagram
PULSE_WORTH = 0  # mana a player gives away to slay with Pulse at once; 0 waits until it pays, 6 brings mages up to a tenth more exp, 1000 casts as soon as it slays one, as /autopulse does since January 2027
PULSE_KINDS = [f'{p} {x}' for p in ('pulse-', 'pulse', 'pulse+') for x in ('safe-8', 'safe-4', 'safe', 'bold', 'tough')]  # exprate_builds.py


# ----- the rules -----
def level_value(level): return (level + 1) ** 4 - level ** 4  # tool.c level_value


def kill_exp(demon, level, cap=None):
    """death.c kill_score_level: the monster's level, nothing once you are more than 10 above it. No cap for
    monsters above you in 3.5; cap=5 tries the remembered 'own level + 5'."""
    if level > demon + 10: return 0
    return demon if cap is None else min(demon, level + cap)


def demon_levels(pent): return pent * 2 + 5, pent * 2 + 6  # pents.c pent_driver: penter(2n), penter(2n + 1)


def may_touch(level, pent): return level <= pent * 2 + 18  # pents.c pent_driver


def mission_demon(level, pent):
    """The demon level somebody hunting at this pentagram level asks the governor for, None if he offers neither. mission.c"""
    clamp = lambda x: max(MISSION_MIN, min(MISSION_MAX, x))
    return next((d for d in demon_levels(pent)[::-1] if clamp(level - MISSION_BELOW) <= d <= clamp(level + MISSION_ABOVE)), None)


def normal_rank(level):
    """The rank that goes with a level in Astonia 3, whose governor sent rank n against demons of level 5n + 5"""
    return max(0, min(RANK_RULES, (level - 5) / 5))


def mission_points(demon):
    """Military points per demon. mission.c mission_points_for"""
    return max(MISSION_POINTS_MIN, demon // MISSION_POINTS_DIV) / 100


def mission_exp(demon, rank=0):
    """Exp per demon for somebody of this rank (the cube root of his points, with its fraction). Astonia 3's (rank + 5)^4 / 16 for
    every point's worth of work; a rank above the one that goes with the demons doesn't count; never less than the demon's level. mission.c"""
    return max(demon, MISSION_EXP_WORTH / 100 * (min(rank, normal_rank(demon)) + 5) ** 4 / 16)


def solve_count(rng, online, total):
    """pents.c set_pent_solve_cnt"""
    return min(12 + (online + 1) * 4 + rng.randrange((online + 1) * 7), total - total // 4)


class Purse:
    """What one player has coming at the next solve. pents.c add_pent, solve_pents"""

    def __init__(self, rng): self.rng, self.top, self.sixth, self.bonus, self.solver, self.status = rng, [], None, 0, 0, 0

    def add(self, pent, nr, color, spot, last):
        value = pent * 50 + nr
        if last: self.solver += value * 2
        if all(v != value for v, _, _ in self.top):
            if not self.status:
                self.top = sorted(self.top + [(value, color, spot)], key=lambda x: -x[0])[:5]
                if len(self.top) == 5 and len({x[1] for x in self.top}) == 1: self.status = 1
            elif self.sixth is None or self.sixth < value: self.sixth = value
        if not self.rng.randrange(50): self.bonus += value // 2 + self.rng.randrange(value)
        self.bonus += pent

    def solve(self, level):
        """(exp without the solver's part, the solver's part) after the cap, and the uncapped sum"""
        own = sum(v // 5 for v, _, _ in self.top) + (self.sixth or 0) + self.bonus
        full = own + self.solver
        if not full: return 0, 0, 0
        paid = min(level_value(level) // 6, full)
        return paid * own / full, paid * self.solver / full, full


# ----- a fight -----
@lru_cache(None)
def ticks(speed, fast, base): return k.action_ticks(speed, 'fast' if fast else 'normal', base)


ICE_SMASHES = False  # the server's big demons of the ice strike their heavy blow; here only if this is set, as the tables made before Hell don't count it
PLAYS_WELL = False  # a mage who sets off his Flash in the group before he burns and pulses it, tools/meta/pentwatch.py


class Player:
    def __init__(self, cls, stats, rng):
        self.cls, self.s, self.rng = cls, stats, rng
        self.maxhp, self.maxmana, self.maxend = stats['hp'], stats.get('mana', 0), stats.get('endurance', 0)
        self.maxshield = stats.get('magicshield', 0) / 2
        self.hp, self.mana, self.end, self.shield = self.maxhp, self.maxmana, self.maxend, self.maxshield
        self.surround = k.surround_skill(stats['fight'], stats.get('surround', 0))
        self.fslow = self.wslow = (0, 0, 0)  # until, speed, attributes
        self.potion, self.drunk = 0, 0
        self.acts = self.pulsed = self.lead = 0
        self.calm = 99.0  # seconds since the last fight
        self.rage, self.bolt, self.well = 0.0, stats.get('lightning', 0) > stats.get('fire', 0), PLAYS_WELL

    def fast(self, cost=0.25):
        if self.end < 1: return False
        self.end -= cost
        return True

    def hurt(self, dam, per):
        a = min(dam * per / 100, self.shield)
        self.shield -= a
        self.hp -= dam - a

    def slow(self, now):
        f = self.fslow[1] if self.fslow[0] > now else 0
        w, att = self.wslow[1:] if self.wslow[0] > now else (0, 0)
        return min(f, w), att

    def moved(self, sec):
        """What comes back in seconds without a fight, whatever he does in them: regen.h. Mana that is full goes into the shield."""
        paid = max(0, self.calm + sec - REGEN_WAIT) - max(0, self.calm - REGEN_WAIT)
        self.calm += sec
        self.hp = min(self.maxhp, self.hp + paid * k.regen_per_second(self.s.get('regenerate', 0)))
        if self.maxmana:
            self.mana += paid * k.regen_per_second(self.s.get('meditate', 0))
            self.shield = min(self.maxshield, self.shield + max(0, self.mana - self.maxmana))
            self.mana = min(self.maxmana, self.mana)

    def rest(self, share, moving=False):
        """Seconds of standing still to be ready again. 3.5 (act.c act_idle): the wait of 4 s starts when he stops.
        moving (regen.h): it started when the fight ended; endurance still needs him to stop. 'short': he goes on as soon
        as he can, 'full': once he stops he stays for the endurance too."""
        want = lambda have, full: 0 if have >= full * share else full - have
        hp, mana = want(self.hp, self.maxhp), want(self.mana, self.maxmana)
        if self.maxshield and self.shield < self.maxshield * share: mana = self.maxmana - self.mana + self.maxshield - self.shield
        if not hp and not mana and self.end > self.maxend * 0.3: return 0
        body = max(hp / k.regen_per_second(self.s.get('regenerate', 0)), mana / k.regen_per_second(self.s.get('meditate', 0)))
        wind = (self.maxend - self.end) / k.endurance_per_second()
        if moving:
            t = max(0, REGEN_WAIT - self.calm) + body
            if self.end <= self.maxend * 0.3 or moving == 'full': t = max(t, REGEN_WAIT + wind)
            self.end = min(self.maxend, self.end + max(0, t - REGEN_WAIT) * k.endurance_per_second())
            return t  # moved() pays the rest
        t = REGEN_WAIT + max(body, wind)
        self.hp, self.mana, self.end, self.shield = self.maxhp, self.maxmana, self.maxend, self.maxshield
        return t


class Demon:
    def __init__(self, stats, near, level):
        self.s, self.level, self.kind = stats, level, stats.get('kind', 0)
        self.smash, self.dodged, self.steps = 0, False, near
        self.hp, self.mana = stats['hp'], stats['mana']
        self.near = near  # tick at which he stands beside the player
        self.next, self.act, self.block = 0, None, 0
        self.flash = self.heal = 0  # until
        self.rate = 0


@lru_cache(None)
def spells_on(imm, armor, fire, flash):
    """(raw fireball, fireball, ring, lightning per second) a demon does to the player"""
    raw = k.fireball_raw(fire, imm) if fire else 0
    return (raw, k.hurt_raw(raw, armor, 0, 'fireball')[0] / 1000, k.hurt_raw(raw, armor, 0, 'firering')[0] / 1000,
            k.lightning_dps(flash, imm, armor) if flash else 0)


@lru_cache(None)
def smash_hit(weapon, level, armor): return k.after_armor_raw(int(dm.smash_raw(weapon, level) * 1000), armor, 10, 75) / 1000


@lru_cache(None)
def hit(weapon, roll, armor): return k.melee_hit_raw(weapon, roll, armor) / 1000


def burn(fire, d, ring=False): return k.fireball_hit(fire, d.s['immunity'], d.s['armor'], ring, d.level if d.kind else 0)


def call(rng, pent, kinds=True):
    """The demons one pentagram calls. pents.c pent_driver"""
    nr, group = pent * 2 + rng.randrange(2), [0]
    if kinds: group = rng.choices([g for _, g in dm.kinds()[1]], [w for w, _ in dm.kinds()[1]])[0]
    return [dm.demons(kind)[nr] for kind in group]


def approach(foe, steps):
    """Ticks until he stands beside the player. Casters come last, see fight()."""
    return FAR if foe['kind'] == CASTER else int((5 + steps) * ticks(foe['speed'], False, 8) * 0.6)


SMALL, BIG, CASTER, LORD, FAR = 1, 2, 3, 5, 10 ** 9
ROLLS = {n: sum(a + b + c == n for a in range(1, 7) for b in range(1, 7) for c in range(1, 7)) for n in range(3, 19)}  # 3d6


def pulse_reach(s, cast, foes, now, weak, sure):
    """Whom a Pulse of this strength kills: within 2 tiles, at most this share of his life left."""
    return [d for d in foes if d.kind and d.near <= now + 6 and 0.5 <= d.hp <= d.s['hp'] * weak
            and k.pulse_power(s.get('pulse', 0), cast, d.s['immunity']) * sure >= d.hp]


def fight(p, foes, rng, dodge=0.7, clear=0.4, limit=1e9, stand=False):
    """Seconds until all are dead or limit is over; p.hp below 0.5: he died. Demons do what drvlib.c fight_driver_attack_enemy ranks
    highest: Freeze and Warcry, Heal below half, then fire or lightning while the mana lasts, then blows.
    stand: nobody to run on to (a demon lord), so a mage throws all he has."""
    s, now, pnext, pact, pblock, last, flash, sip = p.s, 0, 0, None, 0, 0, 0, 0
    armor = s['armor']
    balls = []  # Lightning Balls on their way: when thrown, at whom
    roll = lambda: rng.randint(1, 6) + rng.randint(1, 6) + rng.randint(1, 6)
    foes = list(foes)
    aim, balls_left = None, 999 if stand or THROWS == 'stand' else 0 if p.bolt and THROWS != 'one' else 1
    walk = ticks(s['speed'], p.end > 5, 8)
    smash_ticks, pause = dm.kinds()[2]['SMASH_TICKS'], dm.kinds()[2]['SMASH_PAUSE']
    while foes:
        now = min([pnext] + [d.next for d in foes])
        if now >= limit * TICKS: return limit
        slow, att = p.slow(now)
        rage = int(p.rage / 4)  # balance.h RAGEMOD: on offense, defense and Immunity
        skill, imm = int(att * 1.8) + rage, s.get('immunity', 0) + rage  # a point off every attribute is 0.6 off each skill
        lit = [d for d in foes if d.near <= now + TICKS] if flash > last else []
        for d in lit: d.hp -= k.lightning_dps(s['lightning'], d.s['immunity'], d.s['armor'], len(lit)) * (min(now, flash) - last) / TICKS
        for b in balls:  # they fly through demons: 1.5 s in reach of who stands beside him, 2.3 s of the others, 6 strikes a second
            there = [d for d in b[1] if d.hp >= 0.5]
            for d in there:
                end = b[0] + int(k.ball_seconds_in_range(1 if d.near <= b[0] else 4) * TICKS)
                if last < end: d.hp -= k.lightning_dps(s['lightning'], d.s['immunity'], d.s['armor'], len(there)) * (min(now, end) - max(last, b[0])) / TICKS
        balls = [b for b in balls if b[0] + 3 * TICKS > now]
        if sip > last: p.hp = min(p.maxhp, p.hp + p.potion * 31 / 32 * (min(now, sip) - last) / k.HEAL_TICKS)
        for d in foes:  # what runs: lightning on him, heal on them
            if d.flash > last:
                p.hurt(spells_on(imm, armor, 0, d.s['lightning'])[3] * (min(now, d.flash) - last) / TICKS, 85)
            if d.heal > last: d.hp = min(d.s['hp'], d.hp + d.rate * (min(now, d.heal) - last))
        last = now
        for d in foes:
            if d.next > now: continue
            raw, ball, ring, _ = spells_on(imm, armor, d.s.get('fire', 0), 0)
            if d.act == 'hit':
                diff = k.melee_difference(d.s['offense'], s['defense'] + skill)
                if rng.randrange(100) < k.hit_percent(diff): p.hurt(hit(d.s['weapon'], roll(), armor), 90)
            elif d.act == 'smash':
                if not d.dodged: p.hurt(smash_hit(d.s['weapon'], d.level, armor), 90)
            elif d.act == 'ball': p.hurt(ball, 85)
            elif d.act == 'ring': p.hurt(ring, 80)
            elif d.act == 'freeze': p.fslow = (now + k.FREEZE_TICKS, k.freeze_slow(d.s['freeze'], imm), 0)
            elif d.act == 'warcry':
                p.wslow = (now + k.WARCRY_TICKS,) + k.warcry_slow(d.s['warcry'], imm)
                p.hp -= k.warcry_damage(d.s['warcry'], imm)
            elif d.act == 'flash': d.flash = now + k.FLASH_TICKS
            elif d.act == 'heal': d.heal, d.act = now + k.HEAL_TICKS, None
            sp, beside = d.s['speed'], d.near <= now
            if beside and d.kind and sum(x.near <= now for x in foes[:foes.index(d)]) >= 4: beside = False  # no room, only 4 can hit
            t12, d.act = ticks(sp, False, 12), None
            if d.kind == BIG and beside and d.smash <= now and (not d.s.get('warcry') or ICE_SMASHES):  # demonkind.h; he steps out and comes back
                d.act, d.smash = 'smash', now + pause
                d.dodged = rng.random() < dodge and sum(x.near <= now for x in foes) < 4
                if d.dodged: pnext, pact = max(pnext, now + 4 * walk), None
            elif d.s.get('freeze') and d.near <= now + 2 * TICKS:
                if d.mana >= 6 and p.fslow[0] <= now and k.freeze_slow(d.s['freeze'], imm): d.act, d.mana = 'freeze', d.mana - 6
                elif d.s.get('warcry') and d.s['endurance'] >= 12 and p.wslow[0] <= now and k.warcry_slow(d.s['warcry'], imm)[0]: d.act = 'warcry'
                elif d.mana >= 2 and d.s.get('heal') and d.hp < d.s['hp'] / 2 and d.heal <= now:
                    m = min(d.s['heal'], d.mana)
                    d.act, d.mana, d.rate = 'heal', d.mana - m, m / 2 / k.HEAL_TICKS
                elif d.mana >= 6 and d.s.get('lightning') and d.flash <= now: d.act, d.mana = 'flash', d.mana - 6
            if d.act: pass
            elif d.s.get('lightning') and d.near <= now + 2 * TICKS and d.mana >= 6 and d.flash <= now: d.act, d.mana = 'flash', d.mana - 6  # the elites of the dungeons
            elif d.kind == CASTER and not beside and d.mana >= 6 and d.block <= now and raw >= 1000 and any(x.kind != CASTER for x in foes) and rng.random() > clear:
                d.block = now + TICKS  # his friends stand in the way
            elif d.kind == CASTER and not beside and d.mana < 6: d.near = min(d.near, now + 7 * ticks(sp, False, 8))  # spent, comes closer
            elif d.s.get('fire') and d.mana >= 6 and d.block <= now and raw >= (100 if beside else 1000):
                d.act, d.mana, d.block = 'ring' if beside else 'ball', d.mana - 6, now + t12 // (1 if beside else 2) + TICKS
                if not beside: d.near += t12
            if not d.act and beside: d.act = 'hit'
            d.next = now + (smash_ticks if d.act == 'smash' else t12 if d.act else max(1, min(6, d.near - now)))
        foes = [d for d in foes if d.hp >= 0.5 or d is aim and pnext <= now]
        if p.hp < 0.5 or not foes: break
        if p.potion and p.hp < p.maxhp * 0.4 and sip <= now:  # costs no time, base.c potion_driver
            sip = now + k.HEAL_TICKS
            p.drunk += 1
        if pnext > now: continue
        # the player: what he just finished, then the next thing
        close = [d for d in foes if d.near <= now]
        dead = []
        if pact == 'hit' and aim in close:
            for n, d in enumerate([aim] + [x for x in close if x is not aim][:3]):
                off = (s['offense'] if not n else p.surround) + skill
                if n and not s.get('surround'): break
                if rng.randrange(100) < k.hit_percent(k.melee_difference(off, d.s['defense'])): d.hp -= hit(k.weapon_against(s, d.s), roll(), d.s['armor'])
        elif pact == 'ring':
            for d in close: d.hp -= burn(s['fire'], d, True)
            pblock = now + TICKS
        elif pact == 'ball':  # 3x3 at the impact: half of the others stand in it
            dam = [d for n, d in enumerate(foes) if d is aim or rng.random() < 0.5]
            for d in dam: d.hp -= burn(s['fire'], d)
            pblock = now + TICKS - 6
        elif pact == 'light':  # a Lightning Ball: casters stand further back, half of them out of its way
            balls.append((now, [d for d in foes if d.near < FAR or d is aim or rng.random() < 0.5]))
            pblock = now + TICKS - 6
        elif pact == 'pulse':
            for d in pulse_reach(s, cast, foes, now, 0.75, 1):
                p.mana = min(p.maxmana, p.mana + d.hp)
                d.hp = 0
                p.pulsed += 1
        elif pact == 'flash': flash = now + int(k.flash_seconds(s.get('duration', 0)) * TICKS)
        elif pact == 'shield':
            m = min(p.mana, p.maxshield - p.shield)
            p.mana -= m
            p.shield += m
        if pact == 'hit': p.rage += (s.get('rage', 0) - p.rage) / 20  # act.c increase_rage
        foes = [d for d in foes if d.hp >= 0.5]
        close = [d for d in close if d.hp >= 0.5]
        speed, pact, base = s['speed'] + slow, None, 6
        if p.cls == 'mage':
            cast = k.pulse_strength(s.get('pulse', 0), p.mana)
            gain = sum(d.hp for d in pulse_reach(s, cast, foes, now, 0.72, 0.95)) if p.mana > 1 else 0
            if gain and gain * 0.95 + PULSE_WORTH > k.pulse_cost(cast):  # with 0 it is drvlib.c fight_driver_pulse_value
                pact, base = 'pulse', 12
                p.mana -= k.pulse_cost(cast)
            elif p.shield < p.maxshield * 0.4 and p.mana >= 8 and (p.shield < 6 or p.mana >= 14): pact, base = 'shield', 12
            elif p.well:
                here = [d for d in foes if d.near <= now + TICKS]
                spare = p.mana - (0 if p.shield > p.maxshield * 0.6 else 6)  # enough left for the shield
                if spare >= 6 and flash <= now and sum(d.hp for d in here) > 12: pact, base = 'flash', 12
                elif spare >= 6 and pblock <= now and foes and not p.bolt and (close or balls_left): pact, base, aim = 'ring' if close else 'ball', 12, foes[0]
                elif spare >= 6 and balls_left and pblock <= now and foes and p.bolt and sum(d.hp for d in foes) > 12: pact, base, aim = 'light', 12, foes[0]
                if pact: p.mana -= 6
            elif p.bolt:
                if p.mana >= 6 and flash <= now and any(d.near <= now + TICKS for d in foes):
                    pact, base = 'flash', 12
                    p.mana -= 6
                elif p.mana >= 6 and balls_left and pblock <= now and foes:
                    pact, base, aim = 'light', 12, foes[0]
                    p.mana -= 6
            elif p.mana >= 6 and pblock <= now and foes and (close or balls_left):
                pact, base = ('ring' if close else 'ball'), 12
                p.mana -= 6
                aim = foes[0]
            if pact in ('ball', 'light'): balls_left -= 1
        if not pact and foes and not close and all(d.near >= FAR for d in foes) and not (p.cls == 'mage' and not p.bolt and p.mana >= 6 and balls_left):
            foes[0].near = now + 7 * walk + dm.kinds()[2]['CASTER_BACKOFF'] * 2 // 3  # nobody else left: runs the caster down
        if not pact and close:
            pact, base = 'hit', 12
            aim = aim if aim in close else close[0]
        p.acts += pact is not None
        if not pact and not close: p.lead += 3 / TICKS
        pnext = now + (ticks(speed, p.fast(0.5 if pact == 'hit' else 0.25), base) if pact else 3)
    return now / TICKS


# ----- the demon lord at the end of a mission: mission.h, lordattack.c, missionlord.c -----
LORD_HEALTH, LORD_HEALTH_DENSE = 3, 8  # health of so many of 3.5's demons per 100 of the mission, in 3.5's pentagrams and in dense ones
LORD_EXP_DENSE = 250  # he pays at least his share of this percent of the demons' level in dense pents, 100 in 3.5's; his share of the mission's exp if that is more
LORD_SHARE, LORD_SHARE_100, LORD_SHARE_LEVEL = 50, 25, 15  # permille of the mission's pay: base, per 100 demons, per level he is above you
LORD_PAUSE, LORD_WINDUP = 7.0, 2.0  # seconds between two marked attacks, and from the marks to the hit
LORD_POWER = 1.5  # his attacks are cast with so many times a demon's skill
LORD_BREATH_HP, LORD_BREATH_MANA = 15, 60  # percent back for every attack that misses
LORD_DODGE = {'prudent': 0.9, 'normal': 0.85, 'daring': 0.75}  # share of his attacks the player steps out of: a guess


def lord_share(count, demon, level):
    """What he pays, as a share of what the mission paid. mission.c mission_lord_share"""
    return (LORD_SHARE + LORD_SHARE_100 * count // 100 + LORD_SHARE_LEVEL * max(0, demon - level)) / 1000


def lord_exp(count, demon, level, dense=True, rank=0):
    """mission.c mission_lord_pay"""
    return count * lord_share(count, demon, level) * max(demon * (LORD_EXP_DENSE if dense else 100) / 100, mission_exp(demon, rank))


def lord_hit(p, demon):
    """Life one marked attack costs when it hits (missionlord.c): a fireball's or, from the earth lord, 2 s in his rain."""
    s, d = p.s, dm.of_level(demon)
    if d['level'] <= 38:  # zones/4: rain, effect.c ef_earthrain: 1 tick in 10
        power = 4 + demon // 4
        return 2 * 2.4 * k.hurt_raw(power * 150, s['armor'], 0, 'fireball')[0] / 1000
    return k.fireball_hit(int((d.get('fire') or d['lightning']) * LORD_POWER), s.get('immunity', 0) + s.get('rage', 0) // 4, s['armor'])


def lord_fight(p, count, demon, rng, dodge, dense=False, marks=True):
    """Seconds, and whether the player won. The lord has a demon's skills without the spells; every LORD_PAUSE he stands
    still for LORD_WINDUP and marks the ground, the player steps out and back and neither hits the other meanwhile."""
    s = {n: v for n, v in dm.of_level(demon, LORD if dense else 0).items() if n not in ('fire', 'freeze', 'warcry', 'heal', 'lightning')}
    lord = Demon(dict(s, hp=s['hp'] * (LORD_HEALTH_DENSE if dense else LORD_HEALTH) * count / 100, lightning=0), 12, demon)
    sec = 0.0
    while sec < 3600:
        if marks: sec += LORD_WINDUP + 0.5
        if not marks or rng.random() < dodge:  # lord_attacks=0: he never stands still, the breath comes as often
            p.hp = min(p.maxhp, p.hp + p.maxhp * LORD_BREATH_HP / 100)
            p.mana = min(p.maxmana, p.mana + p.maxmana * LORD_BREATH_MANA / 100)
        else: p.hurt(lord_hit(p, demon), 85)
        if p.hp >= 0.5: sec += fight(p, [lord], rng, limit=LORD_PAUSE + (0 if marks else LORD_WINDUP), stand=True)
        if p.hp < 0.5: return sec, False
        if lord.hp < 0.5: return sec, True
        lord.next, lord.near, lord.act = 0, 6, None
    return sec, False


# ----- a stretch of penting -----
def simulate(cls, stats, level, pent, style, hours=8.0, missions='day', seed=1, assume=None, cap=None, mission_level=None, moving=False, kinds=False, rank=None, size=1, more=0):
    """One player alone in the area of one pentagram level. missions: 'day' (3.5: one per game day of 2 h, 75 to
    200 demons of any level), 'free' (the same without that limit), 'linear' (what the server does now, mission.c: no
    limit, he picks the length and a demon level near his own, and is paid by rank: that of his level if it isn't given) or None. moving: hp and mana also
    come back on the move (regen.h), 'short' or 'full' as in Player.rest, False is 3.5.
    kinds: dense pents, the groups and rules of demonkind.c, what the server does unless it is switched off; False: one demon each as in 3.5. 
    size: one of so many members of a party, all alike, who stay together and share every fight evenly (partymore.py); more: groups a
    pentagram calls for them on top of its one when they touch it, 0.5 is one every other time. Returns totals and the exp per hour of each source."""
    a = {n: v[0] for n, v in ASSUME.items()}
    stats = {'speed': 0, 'offense': 0, **stats}
    a['online'] = size
    a.update(assume or {})
    st, rng = STYLES[style], random.Random(seed * 1000 + level)
    p, dist = Player(cls, stats, rng), pm.distances(pent)
    p.potion = a['potion'] if st['potions'] else 0
    refill = 1 - 1 / dm.kinds()[2]['DENSE_REFILL' if kinds else 'CLASSIC_REFILL']
    n, total = len(dist), sum(len(x) for x in pm.area(pm.area_of(pent))[1].values())
    touch = may_touch(level, pent)
    guard, state, color = [call(rng, pent, kinds) for _ in range(n)], [0] * n, [rng.randint(1, 3) for _ in range(n)]  # state 1 active, 2 waits for reset
    purse, want, active, done = Purse(rng), solve_count(rng, a['online'], total), 0, 0
    t, solved_at, area_at, at, end = 0.0, -999, -999, 0, hours * 3600
    r = dict(pulses=0, kills=0, demons=0, acts=0, solves=0, deaths=0, missions=0, exp_kill=0, exp_pent=0, exp_solve=0, exp_mission=0, rest=0.0, fight=0.0,
             walk=0.0, wait=0.0, trip=0.0, idle=0.0, uncapped=0)
    low, mission, count, day_solved, trip_due = [], None, 0, -1, True
    if missions == 'linear' and not mission_level:
        mission_level = mission_demon(level, pent)
        if not mission_level: missions = None

    def advance(dt):  # what the timers of the pentagrams did, every 2 to 7 s: pents.c pent_driver
        nonlocal t
        if moving: p.moved(dt)  # the breaks of 'active' are not counted
        dt /= a['active']
        t += dt
        calls = dt / 4.5
        for i in range(n):
            if state[i] == 2:
                if t - solved_at > 60 or t - area_at > 60 > t - solved_at or rng.random() > 0.9 ** calls:
                    state[i] = 0
                    guard[i] = guard[i] or call(rng, pent, kinds)
            elif not state[i] and not guard[i] and rng.random() > refill ** calls: guard[i] = call(rng, pent, kinds)

    def breathe():
        sec = p.rest(st['rest'], moving)
        r['rest'] += sec
        p.rage *= 0.96 ** (sec / 2)  # act.c reduce_rage: 1/25 per step and per idle action
        advance(sec)

    def part(group):  # his part of a group: some of the demons, or some of the blows at one
        n = len(group) / size
        if n < 1: return [dict(d, hp=max(1, round(d['hp'] * n))) for d in rng.sample(group, 1)]
        return rng.sample(group, int(n) + (rng.random() < n % 1))

    def battle(groups):  # [(demons, steps away)]
        nonlocal mission
        mine, pays = groups, (1 + 0.25 * (size - 1)) / size  # killshare.h KILLSHARE_BONUS
        if size > 1: mine = [(part(g), steps) for g, steps in groups]
        foes = [Demon(x, approach(x, steps) if steps is not None else FAR if x['kind'] == CASTER else 12, x['level']) for g, steps in mine for x in g]
        foes.sort(key=lambda d: d.near)
        sec = fight(p, foes, rng, a['dodge'], a['clear']) + a['loot'] * (len(groups) + 0.3 * (len(foes) - len(groups)))
        r['fight'] += sec
        r['acts'] += p.acts  # swings, spells and shields
        r['pulses'] += p.pulsed  # demons slain by them
        p.acts = p.pulsed = 0
        p.calm = -1e9  # nothing during the fight
        advance(sec)
        p.calm = a['loot']  # the last one is looted in peace
        low.append(max(0, p.hp) / p.maxhp)
        if p.hp < 0.5:
            r['deaths'] += 1
            p.hp = 0
            return
        for g, _ in groups:
            r['exp_kill'] += pays * sum(dm.kill_exp(d['kind'], d['level'], level) if d['kind'] else kill_exp(d['level'], level, cap) for d in g)
            r['kills'] += 1  # a group counts as one
            r['demons'] += len(g)
            if mission and g[0]['level'] == mission[1]:  # death.c check_military_solve: that exact level, whatever your own is
                mission[0] -= 1 / size  # one member's, they take turns

    while t < end:
        if missions and trip_due and (missions != 'day' or int(t // DAY) != day_solved):
            r['trip'] += a['trip']
            advance(a['trip'])
            p.rest(1)
            demons = a['length'] if missions == 'linear' else 75 + rng.randrange(126)  # military.c generate_demon_mission
            lv = mission_level or demon_levels(pent)[1]
            mission, trip_due, taken = [demons, lv, demons * (lv if missions != 'linear' else mission_exp(lv, normal_rank(level) if rank is None else rank))], False, int(t // DAY)
            count = demons
        if not moving: breathe()
        goals = [i for i in range(n) if (not state[i] if touch else guard[i])]
        if not goals:
            r['wait'] += 3
            advance(3)
            continue
        goal = min(goals, key=lambda i: dist[at][i])
        steps = dist[at][goal] * a['walk']
        sec = steps * ticks(stats['speed'], p.end > 5, 8) / TICKS
        if RUNS_ON: sec -= min(sec, p.lead)
        r['idle'] += p.lead
        p.lead = 0
        p.end = max(0, p.end - steps / 4)
        p.rage *= 0.96 ** steps
        r['walk'] += sec
        advance(sec)
        if moving: breathe()  # at the next one: what the way there didn't give him
        at = goal
        foes = [i for i in range(n) if guard[i] and dist[goal][i] <= st['pull']][:4]
        foes.sort(key=lambda i: dist[goal][i])
        if foes:
            battle([(guard[i], dist[goal][i]) for i in foes])
            if p.hp:
                for i in foes: guard[i] = None
        if p.hp and touch and not state[goal]:
            breathe()  # touching calls the next one
            r['wait'] += a['touch']
            advance(a['touch'])
            state[goal], active, done = 1, active + 1, done + 1
            if done >= n:  # the whole level is lit: it alone starts over
                state, done, area_at = [2 if x == 1 else x for x in state], 0, t
            if rng.randrange(size) == 0: purse.add(pent, goal + 1, color[goal], goal, active >= want)  # whoever touched it
            if active >= want:
                own, solver, full = purse.solve(level)
                r['solves'] += 1
                r['exp_pent'] += own
                r['exp_solve'] += solver
                r['uncapped'] += full
                if purse.status:
                    for _, _, i in purse.top: color[i] = rng.randint(1, 3)
                state, active, done, solved_at = [2 if x else 0 for x in state], 0, 0, t
                purse, want = Purse(rng), solve_count(rng, a['online'], total)
            elif not guard[goal]:  # touching calls one demon
                left = 1 + int(more) + (rng.random() < more % 1)
                while left > 0 and p.hp:  # demonkind.h MORE_AT_ONCE, the others come when there is room
                    if left < 1 + int(more):
                        advance(2.5)
                        r['wait'] += 2.5
                        breathe()
                    battle([(call(rng, pent, kinds), None) for _ in range(min(size * 3 // 2, left))])
                    left -= size * 3 // 2
        if mission and mission[0] <= 0 and not trip_due: 
            trip_due, day_solved = True, taken
            r['missions'] += 1  # handed in on the next trip
            r['exp_mission'] += mission[2]
        if not p.hp:  # dead: 5 minutes to be back
            p.rest(1)
            advance(300)
    if mission and not trip_due:  # the part of the last one that is done
        part = min(1, 1 - mission[0] / count)
        r['missions'] += part
        r['exp_mission'] += mission[2] * part
    low.sort()
    h = t / 3600
    r['points'] = r['missions'] * a['length'] * mission_points(mission[1]) if missions == 'linear' else r['missions'] * DAY_POINTS
    r['potions'] = p.drunk
    r = {x: v / h if x != 'uncapped' else v / max(1, r['solves']) for x, v in r.items()}
    r['exp'] = sum(v for x, v in r.items() if x.startswith('exp_'))
    r['low'] = low[len(low) // 100] if low else 1
    r.update(pent=pent, demon=demon_levels(pent)[1])
    return r


# ----- the best place for a style -----
BUILDS = json.load(open(f'{HERE}/pent_builds{c.NO_LIMIT_FILE}.json')) if os.path.exists(f'{HERE}/pent_builds{c.NO_LIMIT_FILE}.json') else {}


def allowed(style, r):
    """prudent: never under half his hp; normal: never dies, 1 fight in 100 goes under 25%; daring: at most one death in 4 hours"""
    if style == 'prudent': return not r['deaths'] and r['low'] >= 0.5
    if r['potions'] > STYLES[style]['potions']: return False
    if style == 'normal': return not r['deaths'] and r['low'] >= 0.25
    return r['deaths'] <= 0.25


def best(cls, level, style, gear='typical', missions='day', hours=8.0, assume=None, cap=None, moving=False, kinds=False, several=None, rank=None):
    """The build and pentagram level that pay most within the style; daring: the highest level he survives.
    several: only these kinds of builds, and all four that were looked at closely."""
    quick = []
    for kind in several or STYLES[style]['kinds']:
        stats = BUILDS.get(f'{cls} {level} {gear} {kind}')
        if not stats: continue
        fails = 0
        for pent in pm.levels():
            d = demon_levels(pent)[0]
            if level < 90 and d + 10 < level: continue
            if level >= 90 and (pent < 25 or pent % 2 and not several): continue  # where kills no longer pay, missions still do
            if style == 'prudent' and stats.get('immunity', 0) < dm.need_immunity(d + 1): continue
            r = simulate(cls, stats, level, pent, style, 1.0, None, 7, assume, cap, moving=moving, kinds=kinds)
            if not allowed(style, r):
                fails += 1
                if fails > 2: break
                continue
            worth = r['exp']
            if missions != 'linear' or mission_demon(level, pent): worth += r['kills'] / 2 * mission_exp(d + 1, normal_rank(level) if rank is None else rank) if missions == 'linear' else r['kills'] * (d + 1) / 4  # and what missions may add
            quick.append(((pent, worth) if style == 'daring' else (worth,), kind, stats, pent))
    full = []
    for _, kind, stats, pent in sorted(quick, key=lambda x: x[0], reverse=True):
        r = simulate(cls, stats, level, pent, style, hours, missions, 1, assume, cap, moving=moving, kinds=kinds, rank=rank)
        if allowed(style, r): full.append(dict(r, kind=kind))
        if len(full) == (1 if style == 'daring' else 4): break
    return full if several else max(full, key=lambda r: r['exp'], default=None)


def ceiling(level, pent, missions='linear'):
    """Kills and exp per hour of somebody who kills everything with one blow and never needs rest: what walking,
    touching and respawns allow."""
    s = dict(hp=9999, mana=0, endurance=9999, offense=9999, defense=9999, weapon=99999, held=0, armor=9999, speed=200, surround=9999, fight=9999, immunity=9999)
    return simulate('warrior', s, level, pent, 'normal', 8.0, missions, 1, dict(loot=0.3, active=1.0))


# ----- tables -----
LEVELS = (10, 20, 25, 30, 40, 50, 60, 70, 80, 90, 100, 110, 120)
MINUTES = (15, 45, 60, 120)


def run_one(level, cls, style, gear):
    r = best(cls, level, style, gear)
    if r:
        stats = BUILDS[f'{cls} {level} {gear} {r["kind"]}']
        more = lambda **kw: simulate(cls, stats, level, r['pent'], style, **dict(dict(hours=8.0, seed=1), **kw))
        r['free'], r['linear'] = more(missions='free'), more(missions='linear')
        if not mission_demon(level, r['pent']):  # no mission for these demons now: he goes where it pays most
            r['linear'] = best(cls, level, style, gear, 'linear') or r['linear']
        r['cap5'] = more(missions='day', cap=5)['exp']
        r['build'] = stats
        r['dense'] = best(cls, level, style, gear, 'linear', moving='short', kinds=True)  # the server as it is now
        r['bare'] = best(cls, level, style, gear, None, moving='short', kinds=True)  # the same without missions
        r['novice'] = best(cls, level, style, gear, 'linear', moving='short', kinds=True, rank=1)  # and with the lowest rank
    print(cls, level, style, gear, r and [round(x['exp']) if x else None for x in (r, r['free'], r['linear'], r['dense'], r['bare'], r['novice'])], flush=True)
    return dict(cls=cls, level=level, style=style, gear=gear, r=r)


def run(levels, out, jobs=5):
    todo = [(level, cls, style, gear) for level in levels for cls in ('warrior', 'mage', 'seyan')
            for style, gear in [(s, 'typical') for s in STYLES] + [('normal', 'max'), ('daring', 'max')] if cls != 'seyan' or (style, gear) == ('normal', 'typical')]
    with multiprocessing.Pool(jobs) as pool: data = pool.starmap(run_one, todo, 1)
    json.dump(data, open(out, 'w'))
    return data


def hours_to(data, style, gear, key, marks=(25, 50, 100), start=10):
    """Hours from level 10, exp per hour between the simulated levels interpolated, warrior and mage averaged."""
    pts = [(lv, mean(data, lv, style, gear, lambda r: r['exp'] if key == 'day' else r[key]['exp'])) for lv in LEVELS]
    pts = [x for x in pts if x[1]]
    out, total = {}, 0.0
    for level in range(start, max(marks)):
        lo = max([x for x in pts if x[0] <= level], default=pts[0])
        hi = min([x for x in pts if x[0] >= level], default=pts[-1])
        e = lo[1] if hi[0] == lo[0] else lo[1] + (hi[1] - lo[1]) * (level - lo[0]) / (hi[0] - lo[0])
        total += level_value(level) / e
        if level + 1 in marks: out[level + 1] = total
    return out


def rank_hours(data, style='normal', gear='typical', key='linear', start=10):
    """Hours until each rank for somebody who starts at a level with no points and does nothing else, levelling as he goes.
    Above the last level at which he earns points alone, the rate of that level goes on."""
    get = (lambda r: r) if key == 'day' else (lambda r: r[key])
    at = lambda what: [(lv, mean(data, lv, style, gear, lambda r: get(r)[what])) for lv in LEVELS]
    curve = {what: [x for x in at(what) if x[1]] for what in ('exp', 'points')}

    def rate(what, level):
        lo = max([x for x in curve[what] if x[0] <= level], default=curve[what][0])
        hi = min([x for x in curve[what] if x[0] >= level], default=curve[what][-1])
        return lo[1] if hi[0] == lo[0] else lo[1] + (hi[1] - lo[1]) * (level - lo[0]) / (hi[0] - lo[0])
    out, level, exp, points, hours = {}, start, float(start ** 4), 0.0, 0.0
    while len(out) < RANKS:
        e, p = rate('exp', level), rate('points', level)
        dt = min(((level + 1) ** 4 - exp) / e, ((len(out) + 1) ** 3 - points) / p)
        hours, exp, points = hours + dt, exp + e * dt, points + p * dt
        if points >= (len(out) + 1) ** 3 - 1e-6: out[len(out) + 1] = (hours, level)
        if exp >= (level + 1) ** 4 - 1e-6: level += 1
    return out


def table(head, rows):
    rows = [head] + [[str(x) for x in r] for r in rows]
    width = [max(len(r[n]) for r in rows) for n in range(len(head))]
    print('\n'.join('| ' + ' | '.join(x.rjust(w) for x, w in zip(r, width)) + ' |' for r in rows[:1] + [['-' * w for w in width]] + rows[1:]) + '\n')


def mean(data, level, style, gear, get):
    """Average of warrior and mage; from 80 on the warrior alone, the model's mage doesn't kite and dies in the ice."""
    v = [get(x['r']) for x in data if x['cls'] != 'seyan' and (level < 80 or x['cls'] == 'warrior') and (x['level'], x['style'], x['gear']) == (level, style, gear) and x['r']]
    return sum(v) / len(v) if v else None


def show(data):
    n = lambda v: '-' if v is None else f'{v:,.0f}'
    f = lambda v, d=2: '-' if v is None else f'{v:.{d}f}'
    for style, gear in [(s, 'typical') for s in STYLES] + [('normal', 'max'), ('daring', 'max')]:
        for cls in ('warrior', 'mage'):
            print(f'{style}, {gear} gear, {cls}: per hour, one mission per game day (2 h). hours: per level')
            rows = []
            for x in data:
                r = x['r']
                if (x['cls'], x['style'], x['gear']) != (cls, style, gear): continue
                if not r:
                    rows.append([x['level']] + ['-'] * 14)
                    continue
                lv = level_value(x['level'])
                rows.append([x['level'], r['demon'], r['kind'], n(r['kills']), n(r['exp_kill']), n(r['exp_pent']), n(r['exp_solve']), n(r['exp_mission']), n(r['exp']),
                             n(r['cap5']), n(r['free']['exp']), f(r['free']['missions'], 1), n(r['linear']['exp']), f(lv / r['exp'], 1) if r['exp'] else '-', f(r['low'])])
            table('level|demon|build|kills|kill exp|pents|solver|missions|exp/h|cap +5|no limit|mis/h|linear|hours|low hp'.split('|'), rows)
    levels = sorted({x['level'] for x in data})
    for key, name in (('day', "3.5's daily mission"), ('linear', 'missions now, unlimited and linear'), ('dense', 'dense pents, the server as it is now')):
        get = (lambda r: r['exp']) if key == 'day' else (lambda r: r[key]['exp'] if r[key] else 0)
        for style in STYLES:
            print(f'Death loss, {style}, warrior and mage averaged (from 80 on warrior), {name}: % of all exp | % of the level that cost so many minutes')
            rows = []
            for level in levels:
                e = mean(data, level, style, 'typical', get)
                if not e: continue
                rows.append([level, n(e), n(level ** 4 / 25 / e * 60), n(k.death_loss(level, level ** 4) / e * 60)] + [f(e * m / 60 / level ** 4 * 100, 3) for m in MINUTES]
                            + [f(e * m / 60 / level_value(level) * 100) for m in MINUTES] + [f(e / level, 0)])
            table(['level', 'exp/h', "3.5's 4%, min", 'now, min'] + [f'all {m}m' for m in MINUTES] + [f'lvl {m}m' for m in MINUTES] + ['exp/h / level'], rows)
    print('Solves: exp of one solve as % of a level and of its cap (a sixth of a level)')
    rows = []
    for level in levels:
        u = mean(data, level, 'normal', 'typical', lambda r: r['uncapped'])
        if u: rows.append([level, n(u), f(u / level_value(level) * 100), f(u / (level_value(level) // 6) * 100, 1)])
    table(['level', 'solve', '% of level', '% of cap'], rows)
    print('Hours of penting from level 10 to a level, no quests')
    rows = []
    for style, gear in (('prudent', 'typical'), ('normal', 'typical'), ('normal', 'max'), ('daring', 'max')):
        for key in ('day', 'free', 'linear'):
            h = hours_to(data, style, gear, key)
            rows.append([style, gear, key] + [n(h[x]) for x in (25, 50, 100)])
    table(['style', 'gear', 'missions', 'to 25', 'to 50', 'to 100'], rows)
    print('Hours to an army rank from level 10 without points, nothing but penting and missions, normal, typical gear.\nAbove level 90 at the points per hour of level 90, alone he earns none there')
    now, old = rank_hours(data), rank_hours(data, key='day')
    table(['rank', 'points', "3.5's daily mission", 'now', 'level then'], [[n, f'{n ** 3:,}', f'{old[n][0]:,.0f}', f'{now[n][0]:,.0f}', now[n][1] if now[n][1] < 100 else '100+'] for n in now if n in (1, 3, 5, 8, 10, 12, 15, 18, 20, 24, 25, 30, 35, 40, 46)])
    ceilings()


HARDCORE_DEATH, HARDCORE_EXP, HARDCORE_LEVEL = 25, 35, 5  # hardcore.h


def hardcore_loss(level, exp):
    """hardcore.c hardcore_loss without debt: the multiple of the normal loss, but one point of exp stays"""
    return max(0, min(HARDCORE_DEATH * k.death_loss(level, 10 ** 9), exp - 1))


def hardcore(data, levels=(10, 25, 50, 75, 100)):
    """What a death costs, docs/hardcore.md: dense pents and missions, normal, typical gear, warrior and mage averaged"""
    t = lambda h: f'{h * 60:.0f} min' if h < 1 else f'{h:.1f} h'
    rows = []
    for level in levels:
        get = lambda at, x: mean(data, at, 'normal', 'typical', lambda r: r['dense'][x] if r['dense'] else 0)
        near = [level] if get(level, 'exp') is not None else [level - 5, level + 5]  # 75 isn't simulated
        e = sum(get(at, 'exp') for at in near) / len(near)
        bonus = e * HARDCORE_EXP / 100
        loss, hard = k.death_loss(level, level ** 4), hardcore_loss(level, level ** 4)
        rows.append([level, f'{loss:,}', f'{e:,.0f}', t(loss / e), f'{hard:,}', f'{hard / level ** 4 * 100:.1f}%', f'{e + bonus:,.0f}', t(hard / (e + bonus)), f'{bonus / e * 100:.0f}%', t((hard - loss) / bonus) if bonus else 'never'])
    table(['level', 'loss', 'exp/h', 'one death', 'hardcore loss', 'of all exp', 'exp/h', 'one death', 'faster', 'pays if he dies less than once in'], rows)


PENT_TIME = 0.5  # share of the playing time in the pentagrams, for pace(); quests and dungeons pay as much exp in the other half, and no points
LORD_TIME, TUNNELS = 150, (1, 0.8, 0.6, 0.5)  # seconds for the lord after 400 demons (lords), and what a section of the Long Tunnel paid each time


def pace(data, rank_pays=True, points=mission_points, share=PENT_TIME, tunnels=False, top=125):
    """{level: (hours since level 10, rank, exp per hour in the pentagrams there, points per hour there)} of a normal player in typical gear who always
    has a mission of 400, lords included. rank_pays: the rule of mission.h, False: the demon's level for everybody, as before 2027."""
    get = lambda level: (lambda v: dict(other=v('exp_kill') + v('exp_pent') + v('exp_solve'), demons=v('missions') * 400, demon=v('demon')))(
        lambda what: mean(data, level, 'normal', 'typical', lambda r: r['dense'][what]))
    at = {level: get(level) for level in LEVELS if level <= 100}
    out, hours, have = {}, 0.0, 1.0
    for level in range(10, top + 1):
        lo, hi = max(x for x in at if x <= level), min([x for x in at if x >= level], default=100)  # above 100 as at 100: alone nobody of the model survives demons that still count there
        mix = {n: at[lo][n] + (at[hi][n] - at[lo][n]) * (level - lo) / max(1, hi - lo) for n in at[lo]}
        demon, rank = round(mix['demon']), have ** (1 / 3)
        gain = mission_exp(demon, rank if rank_pays else 0)
        bonus = lord_share(400, demon, level)
        slow = 1 + mix['demons'] / 400 * LORD_TIME / 3600
        exp = (mix['other'] + mix['demons'] * (gain + bonus * max(gain, demon * LORD_EXP_DENSE / 100))) / slow
        pts = mix['demons'] * points(demon) * (1 + bonus) / slow
        out[level] = hours, rank, exp, pts
        hours += level_value(level) / exp
        have += level_value(level) / exp * pts * share + (50 * sum(TUNNELS) if tunnels and level >= 20 else 0)
    return out


def missions(data):
    n = lambda v: '-' if v is None else f'{v:,.0f}'
    rows = []
    for x in data:
        if (x['style'], x['gear']) != ('normal', 'typical') or x['level'] > 100: continue
        r = x['r'] or {}
        if not r.get('dense') or not r['dense']['missions']:
            rows.append([x['level'], x['cls']] + ['-'] * 10)
            continue
        d, low, bare = r['dense'], r['novice'], r['bare']
        demons, lv = d['missions'] * 400, mission_demon(x['level'], d['pent'])
        was = d['exp'] - d['exp_mission'] + demons * lv
        rows.append([x['level'], x['cls'], lv, n(demons), n(bare['exp'] if bare else None), n(was), n(low['exp'] if low else None), n(d['exp']), f"{d['exp'] / was:.1f}",
                     f"{d['exp_mission'] / d['exp'] * 100:.0f}%", f'{demons * 0.08:.0f}', f"{d['points']:.0f}"])
    print('Dense pentagrams, normal player, typical gear, alone, per hour, lords left out. Before: the demon\'s level and 8 points per 100 for everybody')
    table('level|class|demon|mission demons|no mission|before|now, rank 1|now, normal rank|times|from missions|points before|points now'.split('|'), rows)
    ways = (('before', dict(rank_pays=False, points=lambda d: 0.08)), ('before, all four tunnels at every level', dict(rank_pays=False, points=lambda d: 0.08, tunnels=True)), ('now', {}), ('now, always in the pentagrams', dict(share=1)), ('now, a quarter of the time', dict(share=0.25)))
    for name, kw in ways:
        p = pace(data, **kw)
        print(f'{name}: ' + ('the other half of the time pays as much exp and no points' if 'time' not in name and 'always' not in name else ''))
        table(['level', 'hours from 10', 'rank', 'normal', 'exp/h', 'points/h'], [[lv, n(p[lv][0]), f'{p[lv][1]:.1f}', f'{normal_rank(lv):.0f}', n(p[lv][2]), f'{p[lv][3]:.1f}'] for lv in (10, 15, 20, 30, 40, 50, 60, 70, 80, 90, 100, 110, 120, 125)])
    print('A mission of 100 demons by rank: exp per demon')
    table(['demon'] + [f'rank {x}' for x in (1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 24)], [[d] + [n(mission_exp(d, x)) for x in (1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 24)] for d in (10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 110, 118)])


def ceilings():
    print('What the areas allow: one blow each, no rest, Speed 200, 0.3 s per kill for looting')
    rows = []
    for level, pent in ((20, 7), (50, 22), (70, 32), (90, 42), (110, 48), (120, 48)):
        r = ceiling(level, pent)
        rows.append([level, r['demon'], f"{r['kills']:,.0f}", f"{r['solves']:.1f}", f"{r['kills'] / 2 / 137.5:.1f}", f"{r['exp']:,.0f}"])
    table(['level', 'demon', 'kills/h', 'solves/h', "3.5 missions' worth/h", 'exp/h, linear missions'], rows)


def compare(levels, style, gear):
    """Exp per hour with 3.5's regeneration (standing) and out of combat on the move (regen.h). Both may use every place
    best() finds under either rule; the average of 24 stretches of 8 hours decides, so chance doesn't look like a gain."""
    n = lambda v: f'{v:,.0f}'
    rows = []
    for level in levels:
        for cls in ('warrior', 'mage'):
            places = {(r['kind'], r['pent']) for r in (best(cls, level, style, gear, moving=m) for m in (False, 'short', 'full')) if r}
            if not places:
                rows.append([level, cls] + ['-'] * 7)
                continue

            def top(ways):
                runs = [[simulate(cls, BUILDS[f'{cls} {level} {gear} {kind}'], level, pent, style, seed=x, moving=m) for x in range(1, 25)]
                        for kind, pent in places for m in ways]
                return max(({x: sum(r[x] for r in v) / len(v) for x in ('exp', 'rest', 'demon', 'deaths')} for v in runs), key=lambda r: r['exp'])
            old, new = top((False,)), top(('short', 'full'))
            rows.append([level, cls, round(old['demon']), n(old['exp']), round(new['demon']), n(new['exp']), f"{(new['exp'] / old['exp'] - 1) * 100:+.0f}%",
                         f"{old['rest'] / 36:.0f}%", f"{new['rest'] / 36:.0f}%"])
    table('level|class|demon|standing|demon|moving|gain|resting|then'.split('|'), rows)


def lords(data, style, gear, runs=8):
    """Warrior and mage at each level against the lord of every mission length, in 3.5's pentagrams and in dense ones: seconds, fights
    won, what he pays and that per hour of fighting him, as a multiple of the exp per hour of penting there with missions."""
    for dense in (False, True):
        rows = []
        for x in data:
            if x['gear'] != gear or x['style'] != style or not x['r']: continue
            r, own = x['r']['dense' if dense else 'linear'], x['level']
            if not r or not r['exp']: continue
            build = BUILDS[f"{x['cls']} {own} {gear} {r['kind']}"] if dense else x['r']['build']
            for demon in sorted({max(MISSION_MIN, min(MISSION_MAX, own + d)) for d in (-10, 0, 5, 10)}):
                row = [own, x['cls'], demon]
                for count in (50, 100, 200, 400):
                    sec = won = 0
                    for seed in range(runs):
                        rng = random.Random(seed)
                        p = Player(x['cls'], dict({'offense': 0, 'speed': 0}, **build), rng)
                        p.potion = ASSUME['potion'][0]
                        t, w = lord_fight(p, count, demon, rng, LORD_DODGE[style], dense)
                        sec, won = sec + t, won + w
                    pay = lord_exp(count, demon, own, dense, normal_rank(own))
                    pay += dm.kill_exp(LORD, demon, own) if dense else kill_exp(own, demon)
                    row.append(f"{sec / runs:.0f} s, {pay:,.0f}, x{pay * won / (sec / 3600) / r['exp']:.1f}" + (f' ({won}/{runs} won)' if won < runs else ''))
                rows.append(row)
        print('Dense pents' if dense else "3.5's pentagrams")
        table(['level', 'class', 'demons', '50', '100', '200', '400'], rows)


ORB_BASE, ORB_LEVEL, ORB_BELOW, ORB_PARTS = 1800, 9, 2, 10000000  # mission.h LORD_ORB_*


def orb_chance(count, demon, level):
    """mission.c mission_lord_orb"""
    return count * (ORB_BASE + ORB_LEVEL * demon) * max(0, 100 - max(0, level - demon) * ORB_BELOW) / 100 / ORB_PARTS


def orbs(data, runs=8):
    """Hours of penting in dense pents with missions of 400 for one orb of one skill (skillorb.c), the lords' time included: where the
    players of exprate.json go, and somebody in the best gear who hunts 10 levels below himself, which would be farming."""
    def hours(cls, level, style, gear, kind, pent):
        build = BUILDS[f'{cls} {level} {gear} {kind}']
        v = [simulate(cls, build, level, pent, style, missions='linear', seed=x, moving='short', kinds=True) for x in range(1, runs + 1)]
        mis, demon, sec = sum(r['missions'] for r in v) / runs, mission_demon(level, pent), 0
        if not mis: return None
        for seed in range(runs):
            rng = random.Random(seed)
            p = Player(cls, dict({'offense': 0, 'speed': 0}, **build), rng)
            p.potion = ASSUME['potion'][0]
            sec += lord_fight(p, 400, demon, rng, LORD_DODGE[style], True)[0] / runs
        return demon, mis * 400, sec, (1 + mis * sec / 3600) / (mis * orb_chance(400, demon, level))

    rows, mean = [], {}
    for x in data:
        r = x['r'] and x['r']['dense']
        if x['gear'] != 'typical' or not r or x['level'] not in (10, 20, 40, 60, 80, 100): continue
        h = hours(x['cls'], x['level'], x['style'], 'typical', r['kind'], r['pent'])
        if not h: continue  # he hunts where the governor has no missions for him
        mean.setdefault(x['level'], []).append(h[3])
        low, farm = [p for p in pm.levels() if mission_demon(x['level'], p) and demon_levels(p)[1] <= max(x['level'] - 9, 12)], []
        for kind in STYLES[x['style']]['kinds']:
            if low and BUILDS.get(f"{x['cls']} {x['level']} max {kind}"): farm.append(hours(x['cls'], x['level'], x['style'], 'max', kind, low[-1]))
        best_farm = min(filter(None, farm), key=lambda f: f[3], default=None)
        rows.append([x['level'], x['cls'], x['style'], h[0], f'{h[1]:.0f}', f'{h[2]:.0f} s', f'1 in {1 / orb_chance(400, h[0], x["level"]):.0f}', f'{h[3]:.0f}'] +
                    ([best_farm[0], f'{best_farm[1]:.0f}', f'{best_farm[3]:.0f}'] if best_farm else ['-'] * 3))
    table('level|class|style|demon|mission demons/h|lord after 400|has an orb|hours per orb|farming: demon|per h|hours'.split('|'), rows)
    print('Average of the players above: ' + ', '.join(f'level {n}: {sum(v) / len(v):.0f} h' for n, v in mean.items()))


def lord_hits(style, gear, runs=40):
    """Dense pents, a lord of your own level and one 5 above: what his blows cost a second, what one marked attack costs, as a share of
    your life (hp and Magic Shield), then the fight after 100 and 400 demons without (lord_attacks=0) and with marked attacks."""
    rows, kinds = [], STYLES[style]['kinds']
    for level in LEVELS[:-2]:
        for cls in ('warrior', 'mage'):
            for up in (0, 5):
                demon = max(MISSION_MIN, min(MISSION_MAX, level + up))
                found = []
                for kind in kinds:
                    build = BUILDS.get(f'{cls} {level} {gear} {kind}')
                    if not build: continue
                    build = dict({'offense': 0, 'speed': 0}, **build)
                    def tries(count, marks, dodge=LORD_DODGE[style]):
                        out = []
                        for seed in range(runs):
                            p = Player(cls, build, random.Random(seed))
                            p.potion = ASSUME['potion'][0]
                            out.append(lord_fight(p, count, demon, p.rng, dodge, True, marks))
                        return sum(t for t, _ in out) / runs, sum(w for _, w in out) * 100 // runs
                    found.append((tries(100, True), build, tries))
                if not found: continue
                _, build, tries = max(found, key=lambda f: (f[0][1], -f[0][0]))
                p, d = Player(cls, build, random.Random(1)), dm.of_level(demon, LORD)
                life = p.maxhp + p.maxshield
                blow = sum(hit(d['weapon'], r, build['armor']) for r in range(3, 19) for _ in range(ROLLS[r])) / 216
                blows = blow * max(0, k.hit_percent(k.melee_difference(d['offense'], build['defense']))) / 100 * TICKS / ticks(d['speed'], False, 12)
                one, earth = lord_hit(p, demon), dm.of_level(demon)['level'] <= 38
                all_ = one * 2  # earth: 4 s in the rain instead of 2; fire and ice: two waves
                row = [level, cls, demon, round(life), f'{blows:.1f}', f'{one:.0f} ({one / life * 100:.0f}%)', f'{all_:.0f} ({all_ / life * 100:.0f}%)']
                row.append('-' if blows < 0.05 else f'{one / blows:.0f} s')
                for count in (100, 400):
                    for marks in (False, True):
                        t, w = tries(count, marks)
                        row.append(f'{t:.0f} s {w}%')
                rows.append(row)
    table('level|class|lord|life|blows/s|one hit|staying in|worth blows|100 without|100 with|400 without|400 with'.split('|'), rows)


def compare_pulse(levels, style, gear, runs=16):
    """Exp per hour in dense pents of a warrior, a mage without Pulse and one with it, each with the build and place that pay him most,
    averaged over stretches of 8 hours; then the lord after 100 demons of his own level."""
    rows = []
    for level in levels:
        row, base = [level], None
        for cls, kinds in (('warrior', STYLES[style]['kinds']), ('mage', STYLES[style]['kinds']), ('mage', PULSE_KINDS)):
            found = []
            for r in best(cls, level, style, gear, 'linear', moving='short', kinds=True, several=kinds):
                v = [simulate(cls, BUILDS[f'{cls} {level} {gear} {r["kind"]}'], level, r['pent'], style, missions='linear', seed=x, moving='short', kinds=True) for x in range(1, runs + 1)]
                found.append(dict({n: sum(x[n] for x in v) / runs for n in ('exp', 'demon', 'deaths', 'demons', 'rest', 'fight', 'pulses')}, kind=r['kind']))
            r = max(found, key=lambda r: r['exp'], default=None)
            if not r:
                row += ['-'] * 4
                continue
            build, sec, won = BUILDS[f'{cls} {level} {gear} {r["kind"]}'], 0, 0
            for seed in range(40):
                rng = random.Random(seed)
                p = Player(cls, dict({'offense': 0, 'speed': 0}, **build), rng)
                p.potion = ASSUME['potion'][0]
                t, w = lord_fight(p, 100, max(MISSION_MIN, min(MISSION_MAX, level)), rng, LORD_DODGE[style], True)
                sec, won = sec + t, won + w
            base = base or r['exp']
            row += [r['kind'] + (f" ({build['pulse']})" if r['kind'] in PULSE_KINDS else ''), round(r['demon']), f"{r['exp']:,.0f} ({r['exp'] / base * 100:.0f}%)", f'{sec / 40:.0f} s' + (f' {won * 100 // 40}%' if won < 40 else '')]
            print('#', level, cls, r, flush=True)
        rows.append(row)
    table('level|warrior|demon|exp/h|lord|mage|demon|exp/h|lord|with Pulse|demon|exp/h|lord'.split('|'), rows)


def compare_kinds(levels, style, gear):
    """Exp per hour with 3.5's one demon per pentagram and with dense pents, both with Astonia 4's regeneration and missions. Both may use every place best() finds under
    either rule; the average of 24 stretches of 8 hours decides, so chance doesn't look like a change. Then one group each."""
    n = lambda v: f'{v:,.0f}'
    rows, fights = [], []
    for level in levels:
        for cls in ('warrior', 'mage'):
            places = {(r['kind'], r['pent']) for r in (best(cls, level, style, gear, 'linear', moving='short', kinds=m) for m in (False, True)) if r}

            def top(m):
                runs = []
                for kind, pent in places:
                    v = [simulate(cls, BUILDS[f'{cls} {level} {gear} {kind}'], level, pent, style, missions='linear', seed=x, moving='short', kinds=m) for x in range(1, 25)]
                    runs.append(dict({x: sum(r[x] for r in v) / len(v) for x in ('exp', 'demon', 'deaths', 'kills', 'demons', 'acts', 'points')}, build=kind))
                return max(runs, key=lambda r: r['exp'])
            old, new = (top(m) if places else None for m in (False, True))
            if not places:
                rows.append([level, cls] + ['-'] * 13)
                continue
            rows.append([level, cls, round(old['demon']), n(old['exp']), round(new['demon']), n(new['exp']), f"{(new['exp'] / old['exp'] - 1) * 100:+.0f}%",
                         f"{old['kills']:.0f}", f"{new['kills']:.0f}", f"{new['demons']:.0f}", f"{old['acts'] / old['demons']:.1f}", f"{new['acts'] / new['demons']:.1f}",
                         f"{old['points']:.0f}", f"{new['points']:.0f}", f"{old['deaths']:.2f}", f"{new['deaths']:.2f}"])
            stats, nr = {'speed': 0, 'offense': 0, **BUILDS[f'{cls} {level} {gear} {old["build"]}']}, min(level, 102) - 5
            for g in [[0]] + [x for _, x in dm.kinds()[1]]:
                sec, lost, exp = [], [], sum(dm.kill_exp(x, nr + 5, level) if x else nr + 5 for x in g)
                for seed in range(400):
                    rng = random.Random(seed)
                    p, foes = Player(cls, stats, rng), [dm.demons(x)[nr] for x in g]
                    sec.append(fight(p, sorted((Demon(x, approach(x, 6), nr + 5) for x in foes), key=lambda d: d.near), rng))
                    lost.append(p.maxhp - p.hp + p.maxshield - p.shield)
                t = sum(sec) / len(sec)
                fights.append([level, cls, nr + 5, '+'.join(('old', 'small', 'big', 'caster', 'caster')[x] for x in g), f'{t:.1f}', f'{sum(lost) / len(lost):.1f}', f'{p.maxhp + p.maxshield:.0f}', exp, f'{exp / t:.2f}'])
    table('level|class|demon|3.5|demon|dense|change|kills/h|groups/h|demons/h|acts per demon|then|points/h|then|deaths/h|then'.split('|'), rows)
    print('One group, from 6 steps away, full hp and mana, nobody else near')
    table('level|class|demon|group|seconds|hp lost|of|exp|exp/s'.split('|'), fights)


def stone_chance():
    """What the demons of the four areas carry, from their templates: {demon level: (stone, chance)}, create.c create_char()"""
    out = {}
    for path, stone in (('4/pents', 'earth'), ('7/fire_pents', 'fire'), ('9/ice_pents', 'ice'), ('27/hell_pents', 'hell')):
        for part in re.split(r'^penter(?=\d+:)', open(f'{HERE}/../../zones/{path}.chr', encoding='latin-1').read(), flags=re.M)[1:]:
            out[int(re.match(r'\d+', part)[0]) + 5] = stone, int(re.search(r'^rprob=(\d+)\s*\nritem=alc_stone', part, re.M)[1]) / 10000
    return out


def stones(data, style, gear):
    """Stones per hour with 3.5's pentagrams and with dense ones, each where the exp is best, and the chance per group that would keep 3.5's number."""
    chance, rows, needed = stone_chance(), [], {}
    for r in data:
        if r['style'] != style or r['gear'] != gear or not r['r'] or not r['r'].get('dense'): continue
        old, new = r['r']['linear'], r['r']['dense']
        (s1, c1), (s2, c2) = chance[old['demon']], chance[new['demon']]
        keep = old['kills'] * c1 / new['kills']
        needed.setdefault(s2, []).append(keep)
        rows.append([r['level'], r['cls'], old['demon'], f"{old['kills']:.0f}", f"{old['kills'] * c1:.1f} {s1}", new['demon'], f"{new['kills']:.0f}", f"{new['kills'] * c2:.1f} {s2}",
                     f"{(new['kills'] * c2 / old['kills'] / c1 - 1) * 100:+.0f}%", f'{c2 * 100:.0f}%', f'{keep * 100:.1f}%'])
    table("level|class|demon|kills/h|stones/h|demon|groups/h|stones/h|change|chance now|chance that keeps 3.5's".split('|'), rows)
    for s, v in needed.items(): print(f"{s}: {sum(v) / len(v) * 100:.1f}% on average ({min(v) * 100:.1f} to {max(v) * 100:.1f}), {len(v)} rows")


def one(a):
    r = best(a.cls, a.level, a.style, a.gear, a.missions, assume=dict((x.split('=')[0], float(x.split('=')[1])) for x in a.set), cap=a.cap, moving=a.regen != 'standing' and a.regen)
    print(json.dumps(r, indent=1))


def sweep(a):
    """Every assumption at its low and high end, the rest as given; the place stays the same."""
    r = best(a.cls, a.level, a.style, a.gear)
    stats = BUILDS[f'{a.cls} {a.level} {a.gear} {r["kind"]}']
    print(f'{a.cls} {a.level} {a.style}: {r["exp"]:,.0f} exp/h')
    rows = []
    for name, (_, lo, hi) in ASSUME.items():
        v = [simulate(a.cls, stats, a.level, r['pent'], a.style, hours=8, assume={name: x}, missions='linear' if name == 'length' else 'day')['exp'] for x in (lo, hi)]
        rows.append([name, lo, hi] + [f'{(x / r["exp"] - 1) * 100:+.0f}%' for x in v])
    table(['assumption', 'low', 'high', 'exp/h at low', 'at high'], rows)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('cmd', choices=('run', 'show', 'missions', 'one', 'sweep', 'regen', 'kinds', 'lords', 'orbs', 'lordhits', 'pulse', 'stones', 'hardcore'))
    ap.add_argument('--class', dest='cls', choices=('warrior', 'mage', 'seyan'), default='warrior')
    ap.add_argument('--level', type=int, choices=(8,) + LEVELS)
    ap.add_argument('--style', choices=list(STYLES), default='normal')
    ap.add_argument('--gear', choices=('typical', 'max'), default='typical')
    ap.add_argument('--missions', choices=('day', 'free', 'linear'), default='day')
    ap.add_argument('--cap', type=int, help='kill exp at most your own level + this (not in 3.5)')
    ap.add_argument('--regen', choices=('standing', 'short', 'full'), default='standing', help="for one: 3.5's rule or Astonia 4's (src/regen.h)")
    ap.add_argument('--set', action='append', default=[], metavar='NAME=N', help='another value for one of ' + ', '.join(ASSUME))
    ap.add_argument('--file', default=f'{HERE}/exprate{c.NO_LIMIT_FILE}.json')
    a = ap.parse_args()
    if a.cmd == 'run': run([a.level] if a.level else LEVELS, a.file)
    elif a.cmd == 'show': show(json.load(open(a.file)))
    elif a.cmd == 'missions': missions(json.load(open(a.file)))
    elif a.cmd == 'hardcore': hardcore(json.load(open(a.file)))
    elif a.cmd == 'lords': lords(json.load(open(a.file)), a.style, a.gear)
    elif a.cmd == 'orbs': orbs(json.load(open(a.file)))
    elif a.cmd == 'lordhits': lord_hits(a.style, a.gear)
    elif a.cmd == 'regen': compare([a.level] if a.level else (10, 25, 50, 70, 90), a.style, a.gear)
    elif a.cmd == 'pulse': compare_pulse([a.level] if a.level else (8,) + LEVELS[:-2], a.style, a.gear)
    elif a.cmd == 'kinds': compare_kinds([a.level] if a.level else LEVELS[:-3], a.style, a.gear)
    elif a.cmd == 'stones': stones(json.load(open(a.file)), a.style, a.gear)
    elif not a.level: ap.error('--level is needed')
    else: (one if a.cmd == 'one' else sweep)(a)


if __name__ == '__main__': main()
