"""tools/builds/exprate.py (exp per hour of penting): its rules against the text of the server code, the demons and
pentagrams it reads from zones/, and a few limits every simulated hour must keep. Usage: exprate_test.py"""

import os
import random
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
sys.path.insert(0, os.path.join(ROOT, 'tools', 'builds'))
import character as c
import demons as dm
import exprate as e
import minerate
import pentmap as pm

# the lines the model copies: when one changes, exprate.py has to follow
LINES = {
    'pents.c': ['if (!chosen && ch[cn].level > level * 2 + 6 + 12) {', 'value = level * 50 + nr;', 'if (didsolve) nppd->bonus += value * 2;',
                'nppd->pent_worth[n] = value / 5;', 'nppd->pent_worth[5] = value;', 'nppd->bonus += value / 2 + RANDOM(value);',
                'nppd->bonus += level;', 'solve = 12 + (cnt + 1) * 4 + RANDOM((cnt + 1) * 7);', 'if (solve > total - total / 4) solve = total - total / 4;',
                'min(level_value(ch[cn].level) / 6, exp)', 'if (!RANDOM(pents_dense_here() ? DENSE_REFILL : CLASSIC_REFILL)) cnt = 1;', 'ticker + RANDOM(TICKS * 5) + TICKS * 2',
                'ticker - lastsolve > TICKS * 60 || !RANDOM(10)', 'if (!RANDOM(50)) {', 'if (pents_dense_here()) {', 'group = chosen ? chosen : demonkind_pick(RANDOM(100));', 'nr = level * 2 + RANDOM(2);', '"penter%d", nr'],
    'mission.h': ['#define MISSION_LENGTHS {50, 100, 200, 400}', f'#define MISSION_BELOW {e.MISSION_BELOW} ', f'#define MISSION_ABOVE {e.MISSION_ABOVE} ',
                  f'#define MISSION_MIN_LEVEL {e.MISSION_MIN} ', f'#define MISSION_MAX_LEVEL {e.MISSION_MAX} ', '#define MISSION_EXP_PERCENT 100 ',
                  f'#define MISSION_EXP_WORTH{c.NO_LIMIT_FILE.upper()} {e.MISSION_EXP_WORTH} ', f'#define MISSION_POINTS_MIN {e.MISSION_POINTS_MIN} ', f'#define MISSION_POINTS_DIV {e.MISSION_POINTS_DIV} ', f'#define ARMY_RANKS {e.RANKS} ', f'#define ARMY_RANK_RULES {e.RANK_RULES} ',
                  f'#define LORD_HEALTH {e.LORD_HEALTH} ', f'#define LORD_HEALTH_DENSE {e.LORD_HEALTH_DENSE} ', f'#define LORD_EXP_DENSE {e.LORD_EXP_DENSE} ', f'#define LORD_SHARE {e.LORD_SHARE} ', f'#define LORD_SHARE_100 {e.LORD_SHARE_100} ',
                  f'#define LORD_SHARE_LEVEL {e.LORD_SHARE_LEVEL} ', f'#define LORD_POWER {round(e.LORD_POWER * 100)} ',
                  f'#define LORD_BREATH_HP {e.LORD_BREATH_HP} ', f'#define LORD_BREATH_MANA {e.LORD_BREATH_MANA} ',
                  '#define LORD_RAIN_BASE 4 ', '#define LORD_RAIN_LEVEL 4 '],
    'lordattack.h': [f'#define LORD_WINDUP {round(e.LORD_WINDUP * e.TICKS)} '],
    'missionlord.c': [f'#define LORD_PAUSE (TICKS * {round(e.LORD_PAUSE)}) '],
    'mission.c': ['fits = demon * 20 - 100;', 'n = rank + 500;', 'int points = demon / MISSION_POINTS_DIV;', 'm->done < m->count && demon == m->level;', '(rank + 1) * (rank + 1) * (rank + 1) <= points'],
    'death.c': ['if (cclev && cclev <= cnlev + 10) return cnlev;', 'if (!mission_kill(&ppd->mis, ch[co].level)) return;'],
    'mine.c': [f'if (!RANDOM({minerate.SILVER_ONE_IN})) {{', f'if (!RANDOM({minerate.MINER_ONE_IN})) {{', 'amount = RANDOM(it[in].drdata[0] * 2 + 1) + it[in].drdata[0];',
               f'if (it[in].drdata[3] == {minerate.DIGS}) {{', 'ch[cn].endurance -= POWERSCALE / 4'],
    'demonkind.c': ['return blow * (250 + level * 2) / 100;', 'return max(1, percent((level * per + 99) / 100, demonkind_rule[kind].worth));', '{95, 90, 85, 80, 75, 70, 65, 60, 40, 20}', 'value[V_HP] = max(3, percent(value[V_HP], r->hp));'],
    'hardcore.h': [f'#define HARDCORE_DEATH {e.HARDCORE_DEATH} ', f'#define HARDCORE_EXP {e.HARDCORE_EXP} ', f'#define HARDCORE_LEVEL {e.HARDCORE_LEVEL} '],
    'hardcore.c': ['death_loss(level, INT_MAX, 0) * HARDCORE_DEATH', 'return min(loss, exp - 1);'],
    'date.c': ['#define DAYLEN (60 * 60 * 2)'],
    'combat.c': ['loss = DEATH_FACTOR * min(level, 70) * min(level, 60);'],
    'tool.c': ['return pow(level + 1, 4) - pow(level, 4);'],
}


def check(ok, what):
    if not ok: sys.exit(f'FAIL exp per hour: {what}')


for file, lines in LINES.items():
    text = open(f'{ROOT}/src/{file}').read()
    for line in lines: check(line in text, f'src/{file} no longer has: {line}')

d = dm.demons()
check(sorted(d) == list(range(2, 114)), 'demons penter2 to penter113')
check(all(x['level'] == x['comment'] == n + 5 for n, x in d.items()), 'demon levels as in the zone files')
check(pm.levels() == list(range(1, 57)) and all(len(pm.area(nr)[1]) == (8 if nr == 27 else 16) for nr in pm.AREAS), 'pentagram levels 1 to 56, 16 in each area and 8 in Hell')
check(all(x < pm.FAR / 2 for row in pm.distances(20) for x in row), 'every pentagram can be reached')

rules, groups, numbers = dm.kinds()
check(len(rules) == 6 and sum(w for w, _ in groups) == 100 and {k for _, g in groups for k in g} == {1, 2, 3}, f'the kinds of src/demonkind.c: {rules, groups}')
for n in range(2, 34):  # the earth demons, every level
    old, small, big, caster = (dm.demons(k)[n] for k in range(4))
    check(small['level'] == big['level'] == caster['level'] == old['level'], 'a kind keeps the level of its template')
    check(small['hp'] <= caster['hp'] < old['hp'] < big['hp'] and small['speed'] > old['speed'] + 100 > big['speed'] + 150, f'small, big and caster at {n + 5}')
    check(caster['fire'] == old['fire'] and not small.get('fire') and not big.get('fire'), 'only casters throw fire, as strong as before')
for n in (34, 65, 66, 97):  # fire and ice, too
    old, small, big, caster = (dm.demons(k)[n] for k in range(4))
    check(caster['kind'] == (3 if n < 66 else 4) and small['armor'] == big['armor'] == caster['armor'] == 0 < old['armor'], f'the kinds at {n + 5}')
check(caster['freeze'] == old['freeze'] and caster['mana'] == old['mana'], 'the caster of the ice keeps his spells')
for n in range(98, 114):  # Hell: fire and ice in one demon, and no step back from the last ones of the ice
    old, caster = dm.demons()[n], dm.demons(3)[n]
    check(caster['kind'] == 3 and caster['fire'] == old['fire'] and caster['freeze'] == old['freeze'] and caster['mana'] > old['mana'], f'the caster of Hell at {n + 5}')
    check(all(old[x] >= dm.demons()[n - 1][x] for x in ('hp', 'offense', 'defense', 'immunity', 'freeze', 'lightning')), f'a demon of {n + 5} is no weaker than one of {n + 4}')
check((numbers['DENSE_REFILL'], numbers['CLASSIC_REFILL']) == (25, 35), 'how often a pentagram calls')
check([dm.kill_exp(1, 50, x) for x in (45, 50, 55, 56)] == [50, 38, 10, 0] and dm.kill_exp(2, 50, 50) == 114, "Astonia 3's kill exp")
# what the user asked for: about 2 swings a demon until the ice, and 3.5's fights outside dense pents
for lv, pent, lo, hi in ((10, 3, 1, 2.5), (25, 11, 1, 2.8), (40, 18, 1, 3.2), (60, 27, 1, 3.6)):
    s = e.BUILDS[f'warrior {lv} typical safe-8']
    a, b = (e.simulate('warrior', s, lv, pent, 'normal', 4.0, None, moving='short', kinds=k) for k in (False, True))
    check(lo < b['acts'] / b['demons'] < hi and a['acts'] / a['demons'] > 7, f"swings per demon at {lv}: {b['acts'] / b['demons']:.1f}, 3.5's {a['acts'] / a['demons']:.1f}")
    check(1.5 < b['exp'] / a['exp'] < 4, f"exp per hour at {lv} against 3.5's pents: {b['exp'] / a['exp']:.1f}")

# the extra fire damage (src/pentfire.h): only on the kinds of dense pents, growing in with their level
text = open(f'{ROOT}/src/pentfire.h').read()
for name in ('PENTFIRE_PERCENT', 'PENTFIRE_FROM', 'PENTFIRE_FULL'): check(f'#define {name} {getattr(e.k, name)} ' in text, f'src/pentfire.h and tools/builds/combat.py disagree on {name}')
for lv, kind, more in ((75, 1, 1), (95, 0, 1), (80, 1, 1.15), (95, 1, 1.8), (95, 5, 1.8)):
    foe = e.Demon(dm.of_level(lv, kind), 0, lv)
    got = e.burn(foe.s['immunity'], foe) / e.k.fireball_hit(foe.s['immunity'], foe.s['immunity'], foe.s['armor'])
    check(got == 1 if more == 1 else got > more, f'extra fire damage on kind {kind} at {lv}: x{got:.2f}')

check([e.kill_exp(50, x) for x in (30, 60, 61)] == [50, 50, 0], 'kill exp stops more than 10 levels above')
check(e.kill_exp(50, 30, cap=5) == 35, 'the +5 cap that 3.5 does not have')
check(e.may_touch(114, 48) and not e.may_touch(115, 48), 'the last pentagram closes at 115')


class Never(random.Random):
    def randrange(self, *a): return 1  # no lucky pentagram


p = e.Purse(Never())
for nr in range(1, 7): p.add(10, nr, 1, nr, nr == 6)  # five of one color, a sixth, and the solve
own, solver, full = p.solve(50)
check((round(own), round(solver), full) == (sum((500 + n) // 5 for n in range(1, 6)) + 506 + 60, 1012, 1012 + 501 + 60 + 506 + 0), f'a solve by hand: {own, solver, full}')
own, solver, _ = p.solve(3)
check(round(own + solver) == e.level_value(3) // 6, 'the cap of a sixth of a level')

stats = e.BUILDS['mage 50 typical safe']
a, b = (e.simulate('mage', stats, 50, 18, 'normal', 4.0, m) for m in ('day', None))
check(a == e.simulate('mage', stats, 50, 18, 'normal', 4.0, 'day'), 'the same seed gives the same hour')
check(0 < a['missions'] <= 0.5 and not b['exp_mission'], 'at most one mission per game day')
check([e.mission_demon(50, p) for p in (17, 18, 27, 28)] == [40, 42, 60, None], 'mission demons within 10 levels')
check(e.mission_demon(112, 48) == 102 and e.mission_demon(120, 48) is None and [e.mission_demon(120, p) for p in (52, 56)] == [110, 118] and e.mission_demon(140, 56) == 118, 'above the last demons only those of level 118')
c = e.simulate('mage', stats, 50, 18, 'normal', 4.0, 'linear')
check(c['exp_mission'] > a['exp_mission'] and abs(c['points'] - c['exp_mission'] / e.mission_exp(42, e.normal_rank(50)) * 0.14) < 1e-6, 'missions now: no limit, points per demon')
check([round(e.mission_exp(d, r)) for d, r in ((50, 0), (50, 9), (30, 20), (100, 19))] == ([50, 384, 100, 3318] if e.MISSION_EXP_WORTH == 16 else [50, 312, 81, 2696]), 'exp per demon by rank')
low = e.simulate('mage', stats, 50, 18, 'normal', 4.0, 'linear', rank=0)
check(low['points'] == c['points'] and round(low['exp_mission'] / low['points'] * 0.14) == 42, 'the lowest rank gets the level of the demon, and as many points')
check(e.simulate('mage', stats, 50, 10, 'normal', 1.0, 'linear')['exp_mission'] == 0, 'no mission for demons far below')
check(a['kills'] < e.ceiling(50, 18)['kills'], 'no more kills than the area allows')
check(abs(a['exp'] - sum(v for n, v in a.items() if n.startswith('exp_'))) < 1e-6, 'the sources add up')
check(not e.simulate('mage', stats, 120, 48, 'normal', 1.0, None)['exp'], 'nothing but missions at 120')
share = [e.lord_share(n, 50, 50) for n in (50, 100, 200, 400)]
check(share == sorted(set(share)) and e.lord_share(50, 55, 50) > share[0] and e.lord_share(50, 45, 50) == share[0], 'longer and harder missions have the better paying lord')
rng = random.Random(1)
fights = [e.lord_fight(e.Player('mage', dict({'offense': 0, 'speed': 0}, **stats), rng), n, 50, rng, 0.85) for n in (50, 400)]
check(fights[0][1] and fights[0][0] < fights[1][0], 'a mage beats the lord of a short mission, that of a long one takes longer')
for depth, walls, golems, deaths, silver, points, exp, demons in minerate.rows():
    got = silver / minerate.mission_silver()[depth] * e.mission_points(depth)
    check(0.7 < got / points < 1.5 and not deaths, f'an hour in the level {depth} Mine earns the points of an hour of demon missions: {got:.1f}, {points:.1f}')
def thrown(kind, name, **how):
    """How often a mage's throw lands on one demon who stands far off for a minute"""
    seen, real = [0], getattr(e, name)
    setattr(e, name, lambda *a: (seen.__setitem__(0, seen[0] + (len(a) < 3 or not a[2])), real(*a))[1])
    far = e.Demon(dict(e.dm.of_level(50), hp=1e6, kind=0), 60 * e.TICKS, 50)
    e.fight(e.Player('mage', dict({'offense': 0, 'speed': 0}, **e.BUILDS[f'mage 50 typical {kind}']), random.Random(1)), [far], random.Random(1), limit=40, **how)
    setattr(e, name, real)
    return seen[0]


check(thrown('safe', 'burn') == 1 and thrown('safe', 'burn', stand=True) > 5, 'in pentagrams one Fireball in passing, nobody stands and throws')
real_reach = e.k.ball_seconds_in_range
balls = [0, 0]
for i, stand in enumerate((False, True)):
    def reach(*a, i=i): balls[i] += 1; return real_reach(*a)
    e.k.ball_seconds_in_range = reach
    e.fight(e.Player('mage', dict({'offense': 0, 'speed': 0}, **e.BUILDS['mage 50 typical bolt safe-8']), random.Random(1)), [e.Demon(dict(e.dm.of_level(50), kind=0), 120, 50)], random.Random(1), limit=40, stand=stand)
e.k.ball_seconds_in_range = real_reach
check(not balls[0] and balls[1], 'and no Lightning Balls')
c = e.Player('mage', stats, Never())
c.hp = c.mana = 10
c.calm = 0
c.moved(4)
check((c.hp, c.mana) == (10, 10), 'nothing comes back in the 4 s after a fight')
c.moved(2)
check(c.hp == 10 + 2 * e.k.regen_per_second(stats.get('regenerate', 0)) and c.mana == 10 + 2 * e.k.regen_per_second(stats['meditate']), 'then hp and mana on the move')
x, y = (e.simulate('mage', stats, 50, 18, 'normal', 8.0, moving=m) for m in (False, 'short'))
check(y['rest'] < x['rest'] and y['exp'] > x['exp'], 'a mage rests less and earns more')
# parties: the numbers are the server's, sharing costs exp, and more demons bring some of it back
import partymore as pmore
check(len(pmore.server_numbers()) == 5 and '#define MORE_AT_ONCE 150 ' in open(f'{ROOT}/src/demonkind.h').read(), 'PARTY_MORE and MORE_AT_ONCE in src/demonkind.h')
check('#define KILLSHARE_BONUS 25 ' in open(f'{ROOT}/src/killshare.h').read(), '25% more a member')
s = e.BUILDS['warrior 50 typical safe']
alone, two, more = (e.simulate('warrior', s, 50, 24, 'normal', 8.0, 'linear', moving='short', kinds=True, size=n, more=m) for n, m in ((1, 0), (2, 0), (2, 2)))
check(two['exp'] < more['exp'] and two['exp'] < alone['exp'] * 0.9 and two['kills'] < more['kills'], f"exp of one of two: {two['exp'] / alone['exp']:.2f} of alone, with more demons {more['exp'] / alone['exp']:.2f}")
print(f'exp per hour model: rules, zones and limits hold ({len(d)} demons)')
