"""tools/builds/exprate.py (exp per hour of penting): its rules against the text of the server code, the demons and
pentagrams it reads from zones/, and a few limits every simulated hour must keep. Usage: exprate_test.py"""

import os
import random
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
sys.path.insert(0, os.path.join(ROOT, 'tools', 'builds'))
import demons as dm
import exprate as e
import minerate
import pentmap as pm

# the lines the model copies: when one changes, exprate.py has to follow
LINES = {
    'pents.c': ['if (ch[cn].level > level * 2 + 6 + 12) {', 'value = level * 50 + nr;', 'if (didsolve) nppd->bonus += value * 2;',
                'nppd->pent_worth[n] = value / 5;', 'nppd->pent_worth[5] = value;', 'nppd->bonus += value / 2 + RANDOM(value);',
                'nppd->bonus += level;', 'solve = 12 + (cnt + 1) * 4 + RANDOM((cnt + 1) * 7);', 'if (solve > total - total / 4) solve = total - total / 4;',
                'min(level_value(ch[cn].level) / 6, exp)', 'if (!RANDOM(35)) cnt = 1;', 'ticker + RANDOM(TICKS * 5) + TICKS * 2',
                'ticker - lastsolve > TICKS * 60 || !RANDOM(10)', 'if (!RANDOM(50)) {', 'areaID == 4 ? demonkind_pick(RANDOM(100)) : NULL;', 'nr = level * 2 + RANDOM(2);', '"penter%d", nr'],
    'mission.h': ['#define MISSION_LENGTHS {50, 100, 200, 400}', f'#define MISSION_BELOW {e.MISSION_BELOW} ', f'#define MISSION_ABOVE {e.MISSION_ABOVE} ',
                  f'#define MISSION_MIN_LEVEL {e.MISSION_MIN} ', f'#define MISSION_MAX_LEVEL {e.MISSION_MAX} ', '#define MISSION_EXP_PERCENT 100 ',
                  f'#define MISSION_POINTS {round(e.MISSION_POINTS * 100)} ', f'#define ARMY_RANKS {e.RANKS} '],
    'mission.c': ['m->done >= m->count || demon != m->level) return 0;', '(rank + 1) * (rank + 1) * (rank + 1) <= points'],
    'death.c': ['if (cclev && cclev <= cnlev + 10) return cnlev;', 'if (!mission_kill(&ppd->mis, ch[co].level)) return;'],
    'mine.c': [f'if (!RANDOM({minerate.SILVER_ONE_IN})) {{', f'if (!RANDOM({minerate.MINER_ONE_IN})) {{', 'amount = RANDOM(it[in].drdata[0] * 2 + 1) + it[in].drdata[0];',
               f'if (it[in].drdata[3] == {minerate.DIGS}) {{', 'ch[cn].endurance -= POWERSCALE / 4'],
    'demonkind.c': ['return blow * (250 + level * 2) / 100;', 'return max(1, percent(score, demonkind_rule[kind].worth));', 'value[V_HP] = max(3, percent(value[V_HP], r->hp));'],
    'date.c': ['#define DAYLEN (60 * 60 * 2)'],
    'combat.c': ['return total_exp / 25;'],
    'tool.c': ['return pow(level + 1, 4) - pow(level, 4);'],
}


def check(ok, what):
    if not ok: sys.exit(f'FAIL exp per hour: {what}')


for file, lines in LINES.items():
    text = open(f'{ROOT}/src/{file}').read()
    for line in lines: check(line in text, f'src/{file} no longer has: {line}')

d = dm.demons()
check(sorted(d) == list(range(2, 98)), 'demons penter2 to penter97')
check(all(x['level'] == x['comment'] == n + 5 for n, x in d.items()), 'demon levels as in the zone files')
check(pm.levels() == list(range(1, 49)) and all(len(pm.area(nr)[1]) == 16 for nr in pm.AREAS), 'pentagram levels 1 to 48, 16 in each area')
check(all(x < pm.FAR / 2 for row in pm.distances(20) for x in row), 'every pentagram can be reached')

rules, groups, _ = dm.kinds()
check(len(rules) == 4 and sum(w for w, _ in groups) == 100 and {k for _, g in groups for k in g} == {1, 2, 3}, f'the kinds of src/demonkind.c: {rules, groups}')
for n in range(2, 34):  # the earth demons, every level
    old, small, big, caster = (dm.demons(k)[n] for k in range(4))
    check(small['level'] == big['level'] == caster['level'] == old['level'], 'a kind keeps the level of its template')
    check(small['hp'] < caster['hp'] < old['hp'] < big['hp'] and small['speed'] > old['speed'] + 100 > big['speed'] + 150, f'small, big and caster at {n + 5}')
    check(caster['fire'] == old['fire'] and not small.get('fire') and not big.get('fire'), 'only casters throw fire, as strong as before')
s = e.BUILDS['warrior 25 typical safe-8']
a, b = (sum(e.simulate('warrior', s, 25, 8, 'normal', 4.0, None, x, moving='short', kinds=k)['exp'] for x in range(6)) for k in (False, True))
check(0.8 < b / a < 1.2, f'about the same exp per hour as with one demon each: {b / a:.2f}')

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
check(e.mission_demon(120, 48) == 102 and e.mission_demon(120, 47) is None, 'above the last demons only those of level 102')
c = e.simulate('mage', stats, 50, 18, 'normal', 4.0, 'linear')
check(c['exp_mission'] > a['exp_mission'] and abs(c['points'] - c['exp_mission'] / 42 * 0.08) < 1e-6, 'missions now: no limit, points per demon')
check(e.simulate('mage', stats, 50, 10, 'normal', 1.0, 'linear')['exp_mission'] == 0, 'no mission for demons far below')
check(a['kills'] < e.ceiling(50, 18)['kills'], 'no more kills than the area allows')
check(abs(a['exp'] - sum(v for n, v in a.items() if n.startswith('exp_'))) < 1e-6, 'the sources add up')
check(not e.simulate('mage', stats, 120, 48, 'normal', 1.0, None)['exp'], 'nothing but missions at 120')
for depth, walls, golems, deaths, silver, points, exp in minerate.rows():
    got = silver / minerate.mission_silver()[depth] * e.MISSION_POINTS
    check(0.75 < got / points < 1.25 and not deaths, f'an hour in the level {depth} Mine earns the points of an hour of demon missions: {got:.1f}, {points:.1f}')
c = e.Player('mage', stats, Never())
c.hp = c.mana = 10
c.calm = 0
c.moved(4)
check((c.hp, c.mana) == (10, 10), 'nothing comes back in the 4 s after a fight')
c.moved(2)
check(c.hp == 10 + 2 * e.k.regen_per_second(stats.get('regenerate', 0)) and c.mana == 10 + 2 * e.k.regen_per_second(stats['meditate']), 'then hp and mana on the move')
x, y = (e.simulate('mage', stats, 50, 18, 'normal', 8.0, moving=m) for m in (False, 'short'))
check(y['rest'] < x['rest'] and y['exp'] > x['exp'], 'a mage rests less and earns more')
print(f'exp per hour model: rules, zones and limits hold ({len(d)} demons)')
