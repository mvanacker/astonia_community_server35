"""Checks of the Islena model: her values, and that her fight runs like fight.c's. Run: python tools/meta/islena_test.py"""

import random
import sys

import build as bld
import engine as e
import islena as i

bad = 0


def check(name, ok, got=''):
    global bad
    if not ok: bad += 1
    print('ok  ' if ok else 'FAIL', name, got)


f = dict(zip(e.STATS, i.HER))
check('1000 hp and mana, raised 100 plus her boost of 900', f['hp'] == f['mana'] == 1000, (f['hp'], f['mana']))
check('no Magic Shield, Fire or Bless: what is not raised stays 0 under her rings', f['magicshield'] == f['fire'] == 0)
check('armor and weapon from her spells, strength adds weapon value', f['armor'] == 440 and f['weapon'] > 446, (f['armor'], f['weapon']))

i.wear(100, 'max')
b = bld.sketch('warrior', 100, ['attack', 'parry'], random.Random(1))
p = bld.usual(b)
x = i.fight(b.tab, p, 200, 3, i.rules(10), True)
check('the same seed gives the same fights', x == i.fight(b.tab, p, 200, 3, i.rules(10), True))
check('a fight ends one way or the other', 0 <= x['win'] + x['draw'] <= 1 and x['seconds'] > 5)
check('all potions are drunk before he dies', x['potions'] > 9.5, x['potions'])
y = i.fight(b.tab, p, 200, 3, i.rules(0), True)
check('potions make the fight longer', y['seconds'] < x['seconds'], (round(y['seconds']), round(x['seconds'])))
check('she attacks, freezes and uses Lightning, and never shields or casts Fire', all(x['she'][n] > 0 for n in ('swings', 'freezes', 'flashes')) and not any(x['she'][n] for n in ('shields', 'fireballs', 'rings')))
check('the fewer hitpoints she has the better he does', i.fight(b.tab, p, 200, 3, i.rules(35), she=i.frail(200))['win'] > i.fight(b.tab, p, 200, 3, i.rules(35))['win'])
q = e.policy(dist=1, swing=0)
check('she never starts: nobody is hurt as long as he does nothing', not sum(i.fight(b.tab, q, 20, 3, i.rules(0), True)['she'].values()))

sys.exit(bad > 0)
