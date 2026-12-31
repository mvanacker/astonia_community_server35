"""Compare tools/builds/character.py with the reference values the server's
own code printed (builds_test.c). Usage: builds_test.py <file>"""

import os
import re
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'builds'))
import character as c

seen, bad = {}, 0


def check(what, got, want):
    global bad
    seen[what] = seen.get(what, 0) + 1
    if got != want:
        bad += 1
        if bad <= 20: print(f'FAIL {what}: python {got}, server {want}')


combos = []
for line in open(sys.argv[1]):
    w = line.split()
    if w[0] in 'SXICH': n = [int(x) for x in w[1:]]
    if w[0] == 'S':
        if n[0] not in c.SKILL:
            check('skill known', n[0], None)
            continue
        bases, cost, start = c.SKILL[n[0]]
        check(f'skill table', (bases or (-1, -1, -1), cost, start), (tuple(n[1:4]), n[4], n[5]))
    elif w[0] == 'X': check('raise cost', c.raise_cost(n[0], n[1]), n[2])
    elif w[0] == 'H': check('fists', c.held_weapon('hand', 1, n[0]), n[1])
    elif w[0] == 'C': combos.append(tuple(sorted(x for x in n if x >= 0)))
    elif w[0] == 'I':
        mods = [x for x in n[:3] if x]
        check('item level', c.item_min_level(mods), n[3])
        check('item arch only', int(max(mods) >= 10), n[4])
        check('item strength', c.item_complexity(mods), n[5])
    elif w[0] == 'T':
        cls, level, weapon = w[1], int(w[3]), c.NAME[int(w[4])]
        i = w.index('R') + 1
        r = {k: int(x) for k, x in enumerate(w[i:i + c.V_MAX]) if int(x)}
        i += c.V_MAX
        gear, fixed = {}, {}
        while w[i] == 'M':
            k, v, q, cx = (int(x) for x in w[i + 1:i + 5])
            i += 5
            if k in (7, 8, 9, 10, 12): fixed[k] = fixed.get(k, 0) + v
            else: gear[k] = gear.get(k, 0) + c.effective(v, c.effectivity(q, cx))
        bless = int(w[i + 1])
        want = [int(x) for x in w[i + 3:]]
        if cls == 'mage': check('bless', c.bless_of(cls, r, gear), bless)
        f = c.finals(cls, r, gear, bless, level, weapon, fixed)
        for k in c.SKILL:
            if k not in (11, 36, 39): check('final ' + c.NAME[k], f[k], want[k])
# the weapons the calculator hands out are the mithril ones the raised skill allows
text = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'zones', 'generic', 'weapons.itm')).read()
for kind, name in (('dagger', 'dagger'), ('staff', 'staff'), ('sword', 'sword'), ('twohand', 'twohanded')):
    table = [tuple(int(x) for x in re.search(rf'\n{name}{t}q3: *\n.*?mod_index=V_WEAPON *\nmod_value=(\d+).*?req_index=V_{kind.upper()} *\nreq_value=(\d+)', '\n' + text, re.S).groups()) for t in range(1, 11)]
    for raised in range(1, 111): check('best weapon', c.held_weapon(kind, raised), max(w for w, need in table if need <= raised))
check('item combinations', sorted(c.COMBOS), sorted(set(combos)))

print(f'{sum(seen.values())} values compared with the server code, {bad} differ')
if '-v' in sys.argv: print(seen)
sys.exit(bad != 0)
