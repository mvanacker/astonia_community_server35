"""What are Heal and Freeze worth in a party? (docs/classes.md)

    python tools/meta/support.py run --level 50 --seed 1 [--minutes 4] [--only NAME ...] [--jobs 8]    breeds the teams, writes out/support_*.json
    python tools/meta/support.py show tools/meta/out/support_*.json

Teams of 3 or 4 hunt together in dense pentagrams and fight the lord of a mission. Every comparison keeps the rest of the
team and changes one mage: two of the same damage picks against one of them plus one support. The team's builds, orders,
pentagram level, how many groups they take on at once and how long they rest are bred for the exp per hour of each member,
with what a death costs taken off. support.c has the fights, exprate.py the pentagrams, the pay and the breaks of players.
"""

import argparse
import ctypes
import glob
import hashlib
import json
import math
import os
import random
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ProcessPoolExecutor
from functools import lru_cache

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build as bld  # noqa: E402
import engine as e  # noqa: E402
import exprate as x  # noqa: E402
import character as c  # noqa: E402

V, dm, pm, k = bld.V, x.dm, x.pm, x.k
T = k.TICKS
MEMBER = ('hp', 'mana', 'endu', 'shield', 'rage', 'charge', 'plant', 'busy', 'given', 'healed', 'low')
ORDERS = ('mend', 'mendmana')  # heals a friend below so many percent of life and shield, with at least so much mana
KNOBS = dict(dodge=70, smash_ticks=42, smash_pause=144, level=0, lord_pause=int(x.LORD_PAUSE * T), windup=int(x.LORD_WINDUP * T), lord_hit=0, lord_spell=0,
             breath_hp=x.LORD_BREATH_HP, breath_mana=x.LORD_BREATH_MANA, hunted=0, harder=100)
RULES = dict(class_skills=1, hold=0, regen_wait=10 ** 7, limit=180 * T, size=21)
BACK = 300  # seconds until a dead member is with the others again, as in exprate.py
GEAR = {'max': (1.0, 1.2), 'typical': (0.7, 1.1)}  # builds.py GEAR: share of the highest mod the level may wear, effectivity
LIMIT_PULL = 24  # demons at once, MAXC of support.c less four


def _load():
    names = [os.path.join(e.HERE, n) for n in ('support.c', 'fight.c')] + [os.path.join(e.HERE, '..', '..', 'src', n) for n in ('classskill.c', 'classskill.h', 'balance.h')]
    out = os.path.join(tempfile.gettempdir(), 'astonia_support_' + hashlib.sha256(b''.join(open(n, 'rb').read() for n in names)).hexdigest()[:16] + ('.dll' if os.name == 'nt' else '.so'))
    if not os.path.exists(out):
        cc, tmp = e._compiler(), out + str(os.getpid())
        subprocess.run([cc, '-O2', '-Wall', '-Werror', '-shared', '-o', tmp, names[0]] + ([] if os.name == 'nt' else ['-fPIC']), check=True, env=dict(os.environ, PATH=os.path.dirname(cc) + os.pathsep + os.environ['PATH']))
        try: os.replace(tmp, out)
        except OSError: pass
    lib = ctypes.CDLL(out)
    lib.pull.restype = None
    return lib


LIB = _load()
RULE = e.rules(**RULES)


def wear(level, gear):
    """All builds made from here on have this gear"""
    share, eff = GEAR[gear]
    g = bld.Gear(level, level >= bld.ARCH_FROM)
    g.gives = {n: c.effective(v, eff) for n in (1, 2, 3) if (v := int(c.best_mod(level, n, level >= bld.ARCH_FROM, 20) * share))}
    bld._GEAR[level, level >= bld.ARCH_FROM] = g


# ----- who fights -----
@lru_cache(None)
def demon(kind, nr, lord_hp=0):
    """(finals for every point Warcry takes off, policy, what demons.py says) of a demon; lord_hp: percent of 3.5's life"""
    d = dm.demons(kind)[nr]
    f = {s: d.get(s, 0) for s in e.STATS}
    if lord_hp: f.update(dict.fromkeys(('fire', 'freeze', 'warcry', 'heal', 'lightning'), 0), hp=f['hp'] * lord_hp // 100)
    tab = [int(f[s] - (1.8 * n if s in ('offense', 'defense') else 0.6 * n if s in ('fire', 'freeze', 'warcry', 'heal', 'lightning', 'immunity', 'magicshield') and f[s] else 0)) for n in range(e.ROWS) for s in e.STATS]
    ice = d['kind'] == dm.ICE
    return bytes(e.ints(tab)), bytes(e.ints(e.policy(hold=0, fast=0, freeze=int(ice), warcry=int(ice), flash=int(ice), heal=50 if ice else 0))), d


class Member:
    """A build with its orders, ready for the pentagrams, where weapons count in full"""

    def __init__(self, b, policy, orders=(0, 0)):
        self.b, self.policy, self.orders = b, tuple(policy), tuple(orders)
        self.tab = list(e.table(b.cls, b.r, b.g, b.level, b.weapon, b.fixed, True))
        self.f = dict(zip(e.STATS, self.tab))

    def data(self): return dict(build=self.b.data(), policy=list(self.policy), orders=list(self.orders))


def member(d): return Member(bld.load(d['build']), d['policy'], d['orders'])


class Party:
    def __init__(self, team, rng):
        self.team, self.rng, self.n = team, rng, len(team)
        self.tab, self.pol = e.ints(v for m in team for v in m.tab), e.ints(v for m in team for v in m.policy)
        self.orders = e.ints(v for m in team for v in m.orders)
        self.s = [dict.fromkeys(MEMBER, 0.0) for _ in team]
        self.back, self.calm = [0.0] * self.n, 99.0
        for m, s in zip(team, self.s): self.fresh(m, s)
        self.steps = [k.action_ticks(m.f['speed'], 'fast', 8) for m in team]

    def fresh(self, m, s): s.update(hp=m.f['hp'], mana=m.f['mana'], endu=m.f['endurance'], shield=m.f['magicshield'] / 2, rage=0)

    def alive(self): return [i for i in range(self.n) if self.s[i]['hp'] > 0]

    def pull(self, foes, dist, rule=RULE, **knobs):
        """Fights demons [(tab, policy, finals)] so many tiles away; (seconds, demons left, their life, marked attacks, hits of them), counters of the team"""
        state = (ctypes.c_double * (self.n * len(MEMBER)))(*(s[q] for s in self.s for q in MEMBER))
        out, did = (ctypes.c_double * 5)(), (ctypes.c_double * (2 * len(e.DONE)))()
        LIB.pull(self.n, self.tab, self.pol, self.orders, state, len(foes), b''.join(f[0] for f in foes), b''.join(f[1] for f in foes),
                 e.ints(f[2]['kind'] for f in foes), e.ints(dist), rule, e.ints({**KNOBS, **knobs}.values()), ctypes.c_uint64(self.rng.getrandbits(60)), out, did)
        for i, s in enumerate(self.s): s.update(zip(MEMBER, state[i * len(MEMBER):]))
        self.calm = 0
        return list(out), dict(zip(e.DONE, did))

    def pass_time(self, sec, still):
        """Between two fights: regen.h, 4 s after the last blow; endurance only for who stands"""
        paid = max(0, self.calm + sec - x.REGEN_WAIT) - max(0, self.calm - x.REGEN_WAIT)
        self.calm += sec
        for i in self.alive():
            m, s = self.team[i], self.s[i]
            s['hp'] = min(m.f['hp'], s['hp'] + paid * k.regen_per_second(m.f['regenerate']))
            if m.f['mana']:
                s['mana'] += paid * k.regen_per_second(m.f['meditate'])
                s['shield'] = min(m.f['magicshield'] / 2, s['shield'] + max(0, s['mana'] - m.f['mana']))
                s['mana'] = min(m.f['mana'], s['mana'])
            if still: s['endu'] = min(m.f['endurance'], s['endu'] + paid * k.endurance_per_second())
            s['rage'] *= 0.96 ** (sec / 2)
            for q in ('charge', 'plant'): s[q] = max(0, s[q] - sec * T)

    def heal_up(self, share):
        """Out of a fight healers heal those who lack more than the rest of the break would give, if they have mana over: seconds it takes"""
        sec = 0
        for h in self.alive():
            m = self.team[h]
            if not m.f['heal'] or not m.orders[0]: continue
            for i in sorted(self.alive(), key=lambda i: self.s[i]['hp'] / self.team[i].f['hp']):
                s, f = self.s[i], self.team[i].f
                miss = f['hp'] - s['hp']
                if s['hp'] >= f['hp'] * share or i == h or self.s[h]['mana'] < 0.3 * m.f['mana']: continue
                got = min(m.f['heal'] / 2, self.s[h]['mana'], miss)
                self.s[h]['mana'] -= min(m.f['heal'] / 2, self.s[h]['mana'])
                s['hp'] += got
                s['healed'] += got
                self.s[h]['given'] += got
                sec = max(sec, 1)
        return sec

    def rest(self, share):
        """Seconds until everybody has so much of his life and mana (and Magic Shield)"""
        t = 0
        for i in self.alive():
            f, s = self.team[i].f, self.s[i]
            if s['hp'] < f['hp'] * share: t = max(t, (f['hp'] * share - s['hp']) / k.regen_per_second(f['regenerate']))
            lack = max(0, f['mana'] * share - s['mana'])
            if s['shield'] < f['magicshield'] / 2 * min(share, 0.8): lack = f['mana'] - s['mana'] + f['magicshield'] / 2 * share - s['shield']
            if lack: t = max(t, lack / k.regen_per_second(f['meditate']))
            if s['endu'] < f['endurance'] * 0.3: t = max(t, (f['endurance'] - s['endu']) / k.endurance_per_second())
        return t + max(0, x.REGEN_WAIT - self.calm) if t else 0


# ----- an hour in the pentagrams -----
def hunt(team, level, plan, hours, seed):
    """The party stays together at one pentagram level. plan: pent, groups (most it takes on at once), rest (share of life and mana before the next)"""
    rng = random.Random(seed)
    p, n, pent = Party(team, rng), len(team), plan['pent']
    dist, total = pm.distances(pent), sum(len(t) for t in pm.area(pm.area_of(pent))[1].values())
    a = {q: v[0] for q, v in x.ASSUME.items()}
    spots, refill = len(dist), 1 - 1 / dm.kinds()[2]['DENSE_REFILL']
    touch, mission = x.may_touch(level, pent), x.mission_demon(level, pent)
    guard, state, color = [x.call(rng, pent) for _ in range(spots)], [0] * spots, [rng.randint(1, 3) for _ in range(spots)]
    purses, want, active, done = [x.Purse(rng) for _ in team], x.solve_count(rng, n, total), 0, 0
    t, solved_at, area_at, at, whose, end = 0.0, -999.0, -999.0, 0, 0, hours * 3600
    r = dict(exp_kill=0.0, exp_mission=0.0, exp_pent=0.0, kills=0, groups=0, deaths=0, wipes=0, fight=0.0, walk=0.0, rest=0.0, solves=0, given=0.0)
    died, per = [0] * n, dict.fromkeys(e.DONE, 0.0)

    def advance(dt, still=False, calm=True):
        nonlocal t
        t += dt
        if calm: p.pass_time(dt, still)
        for i in range(n):
            if not p.s[i]['hp'] and t >= p.back[i]: p.fresh(team[i], p.s[i])
        calls = dt / 4.5
        for i in range(spots):
            if state[i] == 2:
                if t - solved_at > 60 or t - area_at > 60 > t - solved_at or rng.random() > 0.9 ** calls:
                    state[i] = 0
                    guard[i] = guard[i] or x.call(rng, pent)
            elif not state[i] and not guard[i] and rng.random() > refill ** calls: guard[i] = x.call(rng, pent)

    def breathe():
        got = p.heal_up(plan['rest'])
        r['given'] += sum(s['given'] for s in p.s) if got else 0
        for s in p.s: s['given'] = 0
        sec = got + p.rest(plan['rest'])
        r['rest'] += sec
        if sec: advance(sec, True)

    def battle(groups):
        """[(demons, steps away)]; False when all are dead"""
        foes = [(demon(d['kind'], pent * 2 + (d['level'] - low), 0), steps) for g, steps in groups for d in g][:LIMIT_PULL]
        out, did = p.pull([f for f, _ in foes], [min(12, max(1, int(s))) for _, s in foes], level=low, dodge=int(100 * a['dodge']))
        for q, v in did.items(): per[q] += v
        r['given'] += sum(s['given'] for s in p.s)
        for s in p.s: s['given'] = 0
        r['fight'] += out[0]
        advance(out[0] + a['loot'] * (len(groups) + 0.3 * (len(foes) - len(groups))), calm=False)
        p.calm = a['loot']
        up = p.alive()
        for i in range(n):
            if i not in up and p.back[i] <= t - out[0] - 60:
                p.back[i] = t + BACK
                died[i] += 1
        if out[1] or not up:  # whoever is left runs
            r['wipes'] += 1
            for i in up:
                p.back[i], p.s[i]['hp'] = t + BACK, 0
                died[i] += 1
            advance(BACK + 1)
            return False
        share = (100 + 25 * (len(up) - 1)) / 100 / len(up)  # combat.c killshare_split, for each of those near
        for f, _ in foes: r['exp_kill'] += dm.kill_exp(f[2]['kind'], f[2]['level'], level) * share * len(up)
        for g, _ in groups:
            r['groups'] += 1
            r['kills'] += len(g)
            if mission and g[0]['level'] == mission: r['exp_mission'] += x.mission_exp(mission, x.normal_rank(level))  # one member's: killshare_mission
        return True

    low = dm.demons(1)[pent * 2]['level']
    while t < end:
        if not p.alive():
            advance(5)
            continue
        goals = [i for i in range(spots) if (not state[i] if touch else guard[i])]
        if not goals:
            advance(3, True)
            continue
        goal = min(goals, key=lambda i: dist[at][i])
        steps = dist[at][goal] * a['walk']
        sec = steps * max(p.steps[i] for i in p.alive()) / T
        for i in p.alive(): p.s[i]['endu'] = max(0, p.s[i]['endu'] - steps / 4)
        r['walk'] += sec
        advance(sec)
        breathe()
        at = goal
        near = sorted((i for i in range(spots) if guard[i] and dist[goal][i] <= plan['pull']), key=lambda i: dist[goal][i])[:plan['groups']]
        if near:
            if not battle([(guard[i], 3 + dist[goal][i]) for i in near]): continue
            for i in near: guard[i] = None
        if touch and not state[goal]:
            breathe()
            advance(a['touch'])
            state[goal], active, done = 1, active + 1, done + 1
            if done >= spots: state, done, area_at = [2 if q == 1 else q for q in state], 0, t
            whose = (whose + 1) % n  # they take turns, everybody's five best count for himself
            purses[whose].add(pent, goal + 1, color[goal], goal, active >= want)
            if active >= want:
                r['solves'] += 1
                for q in purses:
                    if q.top: r['exp_pent'] += sum(q.solve(level)[:2])
                    if q.status:
                        for _, _, i in q.top: color[i] = rng.randint(1, 3)
                state, active, done, solved_at = [2 if q else 0 for q in state], 0, 0, t
                purses, want = [x.Purse(rng) for _ in team], x.solve_count(rng, n, total)
            elif not guard[goal]: battle([(x.call(rng, pent), 2)])
    if mission: t += r['groups'] / a['length'] / n * a['trip']  # each takes a mission of 400, they go to the governor together
    h = t / 3600 / a['active']  # the breaks everybody makes
    r['deaths'] = sum(died)
    r = {q: v / h / (n if q.startswith('exp') or q == 'deaths' else 1) for q, v in r.items()}
    r.update(per={q: v / h for q, v in per.items()}, died=[v / h for v in died])
    r['exp'] = r['exp_kill'] + r['exp_mission'] + r['exp_pent']
    return r


def loss(level): return 0 if level < 10 else 8 * min(level, 70) * min(level, 60)  # combat.c death_loss


def worth(r, level): return r['exp'] - r['deaths'] * loss(level)


# ----- the lord of a mission -----
def lord(team, level, demon_level, count, seed, n=20):
    """How a party does against the lord after a mission, everybody hunted in turn: share won, seconds, deaths a fight"""
    rng, res = random.Random(seed), dict(won=0, seconds=0.0, deaths=0, given=0.0, misses=0.0)
    nr = next(q for q, d in dm.demons(5).items() if d['level'] == demon_level)
    tab, pol, d = demon(5, nr, x.LORD_HEALTH_DENSE * count)
    plain = dm.of_level(demon_level)
    knobs = dict(lord_hit=(4 + demon_level // 4) * 150 * 24 // 25 * 1) if demon_level <= 38 else dict(lord_spell=int((plain.get('fire') or plain['lightning']) * x.LORD_POWER))
    for i in range(n):
        p = Party(team, rng)
        out, _ = p.pull([(tab, pol, dict(d, kind=5))], [8], LORDRULE, hunted=i % len(team), dodge=int(100 * x.LORD_DODGE['normal']), level=demon_level, **knobs)
        res['won'] += not out[1]
        res['seconds'] += out[0]
        res['deaths'] += len(team) - len(p.alive())
        res['given'] += sum(s['given'] for s in p.s)
        res['misses'] += out[4]
    return {q: v / n for q, v in res.items()}


LORDRULE = e.rules(**dict(RULES, limit=900 * T))


# ----- breeding a team -----
def usual(b):
    """A start: how a build hunts"""
    f = dict(b.f)
    has = lambda s: int(f[s] > 5)
    p = dict(shield=40 if f['magicshield'] else 0, hold=0, swing=1, dist=1 if b.cls == 'warrior' else 5, warcry=has('warcry'), whirl=2 if f['whirlwind'] else 0, charge=has('charge'),
             banner=has('banner'), flash=has('lightning'), ball=has('lightning'), fire=has('fire'), ring=has('fire'), freeze=has('freeze'), heal=40 if has('heal') else 0, frost=int(has('freeze') and not has('fire')))
    return e.policy(**p), (60 if has('heal') else 0, 5 if has('heal') else 0)


CHOICES = dict(shield=(0, 20, 40, 60, 80), dist=(1, 2, 3, 5, 7), whirl=(0, 1, 2, 3), charge=(0, 1, 2), reserve=(0, 25, 50), heal=(0, 30, 50, 70), ring=(0, 1, 2),
               **dict.fromkeys(('freeze', 'warcry', 'flash', 'fire', 'ball', 'swing', 'frost', 'banner'), (0, 1)))
NEEDS = dict(shield='magicshield', whirl='whirlwind', charge='charge', reserve='magicshield', heal='heal', ring='fire', freeze='freeze', warcry='warcry', flash='lightning', fire='fire',
             ball='lightning', frost='freeze', banner='banner')


def change(m, rng):
    """One member a little different: his build (mostly) or his orders"""
    q = rng.random()
    if q < 0.65: return Member(bld.nudges(m.b, rng, 1)[0], m.policy, m.orders)
    if m.f['heal'] and q < 0.8:
        return Member(m.b, m.policy, (rng.choice((0, 30, 45, 60, 75, 90)), rng.choice((1, 5, 15, 30))))
    name = rng.choice([s for s in CHOICES if s not in NEEDS or m.f[NEEDS[s]]])
    i = e.POLICY.index(name)
    return Member(m.b, m.policy[:i] + (rng.choice(CHOICES[name]),) + m.policy[i + 1:], m.orders)


def pents(level):
    return [q for q in pm.levels() if -8 <= x.demon_levels(q)[1] - level <= 16]


def replan(plan, level, rng):
    p, q = dict(plan), rng.random()
    if q < 0.45:
        near = pents(level)
        p['pent'] = near[max(0, min(len(near) - 1, near.index(p['pent']) + rng.choice((-2, -1, 1, 2))))]
    elif q < 0.65: p['groups'] = rng.choice((1, 2, 3, 4, 5))
    elif q < 0.8: p['pull'] = rng.choice((5, 8, 12, 16))
    else: p['rest'] = rng.choice((0.3, 0.45, 0.6, 0.75, 0.9))
    return p


def sketch(picks, level, rng):
    cls = 'warrior' if picks[0] in bld.POOL['warrior'] else 'mage'
    main = list(picks) + (['attack', 'parry'] if cls == 'warrior' else ['magicshield', 'immunity'])
    b = bld.sketch(cls, level, main, rng, exp=c.exp_for(level), picks=tuple(picks))
    return Member(b, *usual(b))


def lords_of(level):
    """A mission's demons at the own level, and the strongest the governor offers"""
    have = sorted(d['level'] for d in dm.demons(5).values())
    return [max(q for q in have if q <= level + n) for n in (0, x.MISSION_ABOVE)]


def pain(r): return r['seconds'] + r['deaths'] * BACK + (1 - r['won']) * 900  # what a lord costs, in seconds


def breed(names, level, seed, minutes, goal='hunt', start=()):
    rng, begin = random.Random(f'{names} {seed}'), time.time()

    def score(team, plan, s, hours=1.0):
        if goal == 'lord': return -sum(pain(lord(team, level, q, 400, s, 24)) for q in lords_of(level))
        return sum(worth(hunt(team, level, plan, hours, s + i), level) for i in range(2)) / 2
    best = None
    near = pents(level)
    for team, plan in start:
        v = sum(score(team, plan, 5000 + 7 * i) for i in range(3)) / 3
        if not best or v > best[0]: best = (v, team, plan)
    for _ in range(0 if start else 40):
        team = [sketch(q, level, rng) for q in names]
        for i in range(3 if goal == 'hunt' else 1):
            plan = dict(pent=rng.choice(near[:max(1, len(near) * 2 // 3)]), groups=rng.choice((1, 2, 3)), pull=8, rest=0.75)
            v = score(team, plan, 1, 0.5)
            if not best or v > best[0]: best = (v, team, plan)
    top, team, plan = best
    turn, s = 0, 1000
    top = score(team, plan, s)
    while time.time() - begin < minutes * 60:
        turn += 1
        if turn % 60 == 0:  # other hours, so that nothing stays by luck
            s += 10
            top = score(team, plan, s)
        t2, p2 = list(team), plan
        q = rng.random()
        if q < 0.25 and goal == 'hunt': p2 = replan(plan, level, rng)
        else:
            for i in rng.sample(range(len(team)), 1 if q < 0.9 else 2): t2[i] = change(t2[i], rng)
            if q > 0.97 and goal == 'hunt': p2 = replan(plan, level, rng)
        v = score(t2, p2, s)
        if v > top: top, team, plan = v, t2, p2
    return turn, team, plan


def measure(team, level, plan, hours=4.0, n=8):
    r = [hunt(team, level, plan, hours, 777000 + i) for i in range(n)]
    out = {q: sum(v[q] for v in r) / n for q in r[0] if not isinstance(r[0][q], (dict, list))}
    out['per'] = {q: sum(v['per'][q] for v in r) / n for q in r[0]['per']}
    out['died'] = [sum(v['died'][i] for v in r) / n for i in range(len(team))]
    out['worth'] = worth(out, level)
    out['error'] = (sum((worth(v, level) - out['worth']) ** 2 for v in r) / (n - 1) / n) ** 0.5
    return out


WAR, WAR2 = ('whirlwind', 'charge'), ('whirlwind', 'banner')
LF, LH, LI, FH, FI, IH = ('lightning', 'fire'), ('lightning', 'heal'), ('lightning', 'freeze'), ('fire', 'heal'), ('fire', 'freeze'), ('freeze', 'heal')
CORES = {'w': [WAR], 'ww': [WAR, WAR2], 'wm': [WAR, LF], 'm': [LF]}
PAIRS = {'2x Lightning+Fire': [LF, LF], '+ Lightning+Heal': [LF, LH], '+ Fire+Heal': [LF, FH], '+ Lightning+Freeze': [LF, LI], '+ Fire+Freeze': [LF, FI], '+ Freeze+Heal': [LF, IH]}


def teams(): return {f'{core} {pair}': a + b for core, a in CORES.items() for pair, b in PAIRS.items()}


def job(a):
    name, level, seed, minutes, goal, gear, KNOBS['harder'], start = a
    wear(level, gear)
    turn, team, plan = breed(teams()[name], level, seed, minutes, goal, [([member(m) for m in t], q) for t, q in start])
    d = dict(name=name, level=level, seed=seed, goal=goal, gear=gear, harder=KNOBS['harder'], turns=turn, plan=plan, team=[m.data() for m in team])
    if goal == 'hunt': d['hunt'] = measure(team, level, plan)
    else: d['lords'] = {str(q): lord(team, level, q, 400, 5, 400) for q in lords_of(level)}
    return d


def mixed(name, found):
    """Where a second search starts: what earlier ones found for this team, and what they found for the same members in the other teams"""
    mine = [d for d in found if d['name'] == name]
    core = name.split()[0]
    last = [d['team'][-1] for d in mine]
    return [(d['team'], d['plan']) for d in mine] + [(d['team'][:-1] + [m], d['plan']) for d in found if d['name'].split()[0] == core and d['name'] != name for m in last]


def show(files):
    rows = {}
    for f in files:
        for d in json.load(open(f)): rows.setdefault((d['level'], d['gear'], d.get('harder', 100), d['name'], d['goal']), []).append(d)
    for level, gear, hard in sorted({q[:3] for q in rows}):
        print(f'\nlevel {level}, {gear} gear, {hard}% damage taken. Per member and hour: exp less what the deaths cost (in brackets the worst search of {max(len(v) for v in rows.values())}), deaths, level of the demons, '
              'share of the hour in fights, healed by others; then the lord of 400 demons, own level | strongest: seconds, won, deaths of a fight')
        for core in CORES:
            for name in PAIRS:
                h, l = (rows.get((level, gear, hard, f'{core} {name}', q)) for q in ('hunt', 'lord'))
                line = f'{core + " " + name:28s}'
                if h:
                    h.sort(key=lambda d: -d['hunt']['worth'])
                    v = h[0]['hunt']
                    line += f'{v["worth"]:8,.0f} ({h[-1]["hunt"]["worth"]:7,.0f}){v["deaths"]:6.2f}{x.demon_levels(h[0]["plan"]["pent"])[1]:5d}{v["fight"] / 3600:6.0%}{v["given"]:7.0f}'
                if l:
                    best = min(l, key=lambda d: sum(pain(q) for q in d['lords'].values()))['lords']
                    line += ''.join(f'  | {q["seconds"]:4.0f}{q["won"]:5.0%}{q["deaths"]:5.2f}' for q in best.values())
                if h or l: print(line)


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('what', choices=('run', 'polish', 'show'), help='polish: goes on from the results of all seeds, the teams learn from each other')
    ap.add_argument('files', nargs='*')
    ap.add_argument('--level', type=int, default=50)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--minutes', type=float, default=4)
    ap.add_argument('--jobs', type=int, default=6)
    ap.add_argument('--only', nargs='*')
    ap.add_argument('--goal', choices=('hunt', 'lord'), default='hunt')
    ap.add_argument('--harder', type=int, default=100, help='percent of the damage the party takes, to see from where on support pays')
    ap.add_argument('--gear', choices=GEAR, default='typical')
    a = ap.parse_args()
    if a.what == 'show': sys.exit(show([f for q in a.files for f in glob.glob(q)]))
    names = [n for n in teams() if not a.only or any(q in n for q in a.only)]
    found = []
    if a.what == 'polish':
        found = [d for f in glob.glob(os.path.join(e.HERE, 'out', f'support_{a.goal}_{a.gear}_{a.level}_*.json')) for d in json.load(open(f)) if d.get('harder', 100) == a.harder]
        a.seed += 100
    out = os.path.join(e.HERE, 'out', f'support_{a.goal}_{a.gear}_{a.level}_{a.seed}' + (f'_x{a.harder}' if a.harder != 100 else '') + '.json')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with ProcessPoolExecutor(a.jobs) as pool: res = list(pool.map(job, [(n, a.level, a.seed, a.minutes, a.goal, a.gear, a.harder, mixed(n, found)) for n in names]))
    json.dump(res, open(out, 'w'))
    show([out])
