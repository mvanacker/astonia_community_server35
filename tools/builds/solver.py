"""Best spread of experience and item mods for a goal, by branch and bound.

The trick: once the final attributes (and the few other values several goals
share) are fixed, everything else splits into one question per stat: "how much
must I raise to end at F with M mods on it?". So the search runs over boxes of
those shared values. A box is judged by its best corner's help (high
attributes) at its worst corner's price (low ones), with the item slots
divided freely; if even that can't beat the best build found, the whole box is
gone.

Packing the wanted mods into items that exist (character.COMBOS) is tried with
greedy swaps first, then with every set of items up to a step limit. A point
where that limit was hit is kept as "maybe", and the answer says how much
better the best maybe could be: gap 0 means optimal.
"""

import time
from bisect import bisect_left, bisect_right
from functools import lru_cache

import character as c

V = c.V
ATT = (V['wis'], V['int'], V['agi'], V['str'])
INF = float('inf')
PACK_TRIES = 2000
MODS = 60 if c.SKILL_LIMIT <= 120 else 264  # the most mods on one stat that can count: half of the raised value, 11 items of 24
RANGE = 0.05  # how much a wide but straight cost range counts beside a bent one, for splitting

_COST = {}
for _v in c.SKILL:
    if c.SKILL[_v][1]:
        _s, _t = c.SKILL[_v][2], [0]
        for _n in range(_s, max(101, c.SKILL_LIMIT + 1)): _t.append(_t[-1] + c.raise_cost(_v, _n))
        _COST[_v] = [0] * _s + _t


def raised_cost(v, r): return _COST[v][r]


@lru_cache(None)
def need_raised(kind, need, base, m, b, start, cap):
    """Smallest raised value with final >= need, None if out of reach.
    kind: 'skill', or 'own' for attributes and powers (bless b has its own cap)."""
    lo, hi = start, cap

    def final(r):
        if kind == 'skill': return r + min(r // 2, m) + min(base, max(15, 2 * r))
        return r + min(r // 2, m) + min(r // 2, b)
    if final(hi) < need: return None
    while lo < hi:
        mid = (lo + hi) // 2
        if final(mid) >= need: hi = mid
        else: lo = mid + 1
    return lo


class Hull:
    """A cost curve over finals n = first, first + 1, ... and its lower convex
    envelope: line(x) is a line under the curve everywhere, touching near x."""

    def __init__(self, first, costs):
        pts = []
        for i, y in enumerate(costs):
            x = first + i
            while len(pts) > 1 and (pts[-1][1] - pts[-2][1]) * (x - pts[-2][0]) >= (y - pts[-2][1]) * (pts[-1][0] - pts[-2][0]):
                pts.pop()
            pts.append((x, y))
        self.x = [p[0] for p in pts]
        self.y = [p[1] for p in pts]
        self.k = [(self.y[i + 1] - self.y[i]) / (self.x[i + 1] - self.x[i]) for i in range(len(pts) - 1)]
        self.last = pts[-1][0]

    def line(self, x):
        """(height at 0, slope)"""
        if x <= self.x[0] or not self.k: return self.y[0], 0.0
        i = min(bisect_left(self.x, x), len(self.k)) - 1
        return self.y[i] - self.k[i] * self.x[i], self.k[i]

    def lowest(self, slope, lo, hi):
        """x in lo..hi where curve + slope * x is lowest, and that value."""
        if hi <= self.x[0]: return (lo, self.y[0] + slope * lo) if slope >= 0 else (hi, self.y[0] + slope * hi)
        i = bisect_left(self.k, -slope)
        x = min(hi, max(lo, self.x[i])) if slope <= 0 else lo
        return x, self.at(x) + slope * x

    def at(self, x):
        if x <= self.x[0]: return self.y[0]
        if x >= self.last: return self.y[-1]
        i = bisect_left(self.x, x)
        return self.y[i - 1] + self.k[i - 1] * (x - self.x[i - 1])


class Gear:
    """The gear budget: how many slots carry mods, how strong the items are.
    Default: maxed for the level."""

    def __init__(self, level, arch, slots=11, strength=1.0, eff=1.2, most_mods=3, vmax=None, any_combo=False):
        self.slots, self.eff, self.any_combo = slots, eff, any_combo
        self.raw, self.gives = {}, {}
        for k in range(1, most_mods + 1):
            v = int(c.best_mod(level, k, arch, vmax) * strength + 1e-9)
            if v and slots: self.raw[k], self.gives[k] = v, c.effective(v, eff)
        self.units = 6 * slots
        # fewest sixths of an item for a stat to get m or more, any split
        best = {0: 0}
        p = [(6 // k, g) for k, g in self.gives.items()]
        todo = [(0, 0, 0)]
        seen = set(todo)
        while todo:
            u, m, n = todo.pop()
            if n == slots: continue
            for du, g in p:
                s = (u + du, min(m + g, MODS), n + 1)
                if s in seen or s[0] > self.units: continue
                seen.add(s)
                todo.append(s)
                if s[0] < best.get(s[1], INF): best[s[1]] = s[0]
        self.options, low = [], INF  # (units, mods), only the ones worth it
        for m in sorted(best, reverse=True):
            if best[m] < low:
                low = best[m]
                self.options.append((low, m))
        self.options.reverse()

    def types(self, stats):
        """Items that exist, seen through the stats that matter: [(stats, gives, count, combo)]"""
        out = {}
        stats = set(stats)
        combos = c.COMBOS
        if self.any_combo:
            from itertools import combinations
            combos = [x for k in self.gives for x in combinations(sorted(stats), k)]
        for combo in combos:
            k = len(combo)
            if k not in self.gives: continue
            hit = frozenset(combo) & stats
            if hit and self.gives[k] > out.get(hit, (0,))[0]: out[hit] = (self.gives[k], k, combo)
        return [(h, *t) for h, t in out.items()
                if not any(h < h2 and t[0] <= t2[0] for h2, t2 in out.items())]


class Term:
    """weights over final values + const; a goal, or a floor when at_least is given."""

    def __init__(self, weights, const=0, at_least=None, label=''):
        self.w, self.const, self.at_least, self.label = dict(weights), const, at_least, label

    def value(self, f): return sum(w * f[s] for s, w in self.w.items()) + self.const


class Problem:
    def __init__(self, cls, level, arch, goals, floors=(), exp=None, gear=None, weapon=None,
                 min_hp=None, fixed=None, raised=None, speed=None, bless=True):
        """goals: Terms, the smallest of them is maximized. floors: Terms with
        at_least. min_hp(immunity, magicshield) -> hp. raised: {stat: least raised}."""
        self.cls, self.level, self.arch = cls, level, arch
        self.exp = c.exp_for(level) if exp is None else exp
        self.gear = gear or Gear(level, arch)
        self.weapon, self.fixed = weapon, dict(fixed or {})
        self.start = c.class_start(cls, arch)
        for s, r in (raised or {}).items():
            if s not in self.start: raise ValueError(f'a {cls} has no {c.NAME[s]}')
            self.start[s] = max(self.start[s], r)
        self.cap = {s: c.raise_cap(s, arch) for s in self.start}
        if c.SKILL_LIMIT > 120:  # the exp is the limit then: what all of it buys in one stat
            self.cap = {s: max(self.start[s], min(x, bisect_right(_COST[s], self.exp) - 1)) if s in _COST else x for s, x in self.cap.items()}
        self.goals, self.floors = list(goals), list(floors)
        self.min_hp, self.speed = min_hp and lru_cache(None)(min_hp), speed
        self.speed_mod = self.fixed.get(V['speed'], 0)
        for t in self.goals + self.floors:
            for s in t.w:
                if s not in self.start: raise ValueError(f'a {cls} has no {c.NAME[s]}')
        self.mage = cls == 'mage'

        # which values must be search dimensions?
        count = {}
        for t in self.goals + self.floors:
            if len(t.w) == 1 and t.at_least is not None: continue
            for s in t.w: count[s] = count.get(s, 0) + 1
        shared = {s for s, n in count.items() if n > 1}
        if min_hp: shared |= {V[s] for s in ('immunity', 'magicshield') if V[s] in self.start}
        for t in self.goals + self.floors:
            local = [s for s in t.w if s not in shared and s not in ATT]
            local.sort(key=lambda s: -t.w[s])
            shared |= set(local[1:])  # all but one: the last one's need follows from the others
        used = set(shared) | {s for t in self.goals + self.floors for s in t.w}
        tactics = V['tactics'] in self.start and any(
            c.tactical(s) for s in used)
        if speed is not None and V['speedskill'] in self.start: used.add(V['speedskill'])
        if tactics: used.add(V['tactics'])
        if self.mage and bless: used.add(V['bless'])
        atts = {a for s in used if c.SKILL[s][0] for a in c.SKILL[s][0]} | {s for s in used if s in ATT}
        if speed is not None: atts |= {V['agi'], V['str']}
        self.dims = [('att', a) for a in ATT if a in atts]
        if tactics: self.dims.append(('tactics', V['tactics']))
        if self.mage and bless: self.dims.append(('bless', V['bless']))
        self.dims += [('stat', s) for s in sorted(shared) if s not in ATT]
        self.pos = {d: i for i, d in enumerate(self.dims)}
        self.used, self.count, self.hulls = used, 0, {}
        self.prices = [0.0]

    # ----- judging a box -----
    def _hi_stat(self, s, hi):
        i = self.pos.get(('att', s))
        if i is None: i = self.pos.get(('stat', s))
        return None if i is None else hi[i]

    def _help(self, hi):
        """What a corner gives: attributes, tactics bonus, bless."""
        a = {s: hi[self.pos[('att', s)]] if ('att', s) in self.pos else 10 for s in ATT}
        i = self.pos.get(('tactics', V['tactics']))
        j = self.pos.get(('bless', V['bless']))
        return a, hi[i] if i is not None else 0, hi[j] if j is not None else 0

    def _base(self, s, a):
        b = c.SKILL[s][0]
        return (a[b[0]] + a[b[1]] + a[b[2]]) // 5 if b else 0

    def demands(self, lo, hi, goal):
        """{stat: (kind, need, base, bless)} the box needs at least, or None if it can't."""
        self.count += 1
        a, t, b = self._help(hi)
        needs = {}
        for (kind, s), x in zip(self.dims, lo):
            if kind == 'tactics': x = -(-100 * x // 15)
            elif kind == 'bless': x *= 4
            if x: needs[s] = x
        for term in self.goals + self.floors:
            want = goal if term.at_least is None else term.at_least
            rest, local = want - term.const, None
            for s, w in term.w.items():
                h = self._hi_stat(s, hi)
                if h is None: local = s
                else: rest -= w * h
            if local is None:
                if rest > 0: return None
                if len(term.w) == 1:  # the corner is good enough, but the build must get there too
                    (s, w), = term.w.items()
                    needs[s] = max(needs.get(s, 0), -(-(want - term.const) // w))
            else: needs[local] = max(needs.get(local, 0), -(-rest // term.w[local]))
        if self.min_hp:
            n = self.min_hp(self._hi_stat(V['immunity'], hi) or 0, self._hi_stat(V['magicshield'], hi) or 0)
            needs[0] = max(needs.get(0, 0), n)
        if self.speed is not None:
            short = self.speed - self.speed_mod - self._base(V['speed'], a)
            if short > 0:
                if V['speedskill'] not in self.start: return None
                needs[V['speedskill']] = max(needs.get(V['speedskill'], 0), 2 * short)
        out = {}
        for s, n in needs.items():
            if s <= V['str']:
                out[s] = ('own', n, 0, b if s in ATT else 0)
                continue
            base = self._base(s, a)
            if s == V['bless']:
                # the old bless is gone while casting; where its cap binds the loss is smaller
                j = self.pos.get(('bless', s))
                low = lo[j] if j is not None else 0
                u = dict(a)
                for s2 in ATT:
                    i = self.pos.get(('att', s2))
                    if i is None or not low: continue
                    r = need_raised('own', lo[i], 0, MODS, b, self.start[s2], self.cap[s2])
                    u[s2] -= min(low, (self.cap[s2] if r is None else r) // 2)
                base = self._base(s, u)
            if c.tactical(s): n -= t
            out[s] = ('skill', n, base, 0)
        return out

    def curve(self, s, d):
        """[(units, mods, cost)] for one demand, cheaper with more mods; [] if out of reach."""
        out, last = [], INF
        kind, need, base, b = d
        for u, m in self.gear.options:
            r = need_raised(kind, need, base, m, b, self.start[s], self.cap[s])
            if r is None: continue
            cost = _COST[s][r]
            if cost < last:
                out.append((u, m, cost))
                last = cost
            if r == self.start[s]: break
        return out

    def feasible(self, lo, hi, goal):
        """Could any build in the box reach the goal? Slots divided freely."""
        d = self.demands(lo, hi, goal)
        if d is None: return None
        budget = self.exp - sum(_COST[s][r] for s, r in self.start.items() if s not in d)
        curves, low, units = [], 0, 0
        for s, x in d.items():
            cv = self.curve(s, x)
            if not cv: return None
            curves.append(cv)
            low += cv[-1][2]
            units += cv[-1][0]
        if low > budget: return None
        if units > self.gear.units:
            U = self.gear.units
            dp = [0] * (U + 1)
            for cv in curves:
                new = [INF] * (U + 1)
                for u, _, cost in cv:
                    for i in range(u, U + 1):
                        x = dp[i - u] + cost
                        if x < new[i]: new[i] = x
                dp = new
            if dp[U] > budget: return None
        return d, budget

    # ----- a sharper judgement: raising an attribute costs here and saves there -----
    def _hull(self, s, price, b=0):
        """Exp to reach each final of s, plus price for every sixth of an item its mods take."""
        key = (s, price, b)
        h = self.hulls.get(key)
        if h: return h
        kind = 'own' if s <= V['str'] else 'skill'
        costs, n = [], self.start[s]
        while True:
            low = INF
            for u, m in self.gear.options:
                r = need_raised(kind, n, 0, m, b, self.start[s], self.cap[s])
                if r is not None: low = min(low, _COST[s][r] + price * u)
            if low == INF: break
            costs.append(low)
            n += 1
        h = self.hulls[key] = Hull(self.start[s], costs)
        return h

    def too_dear(self, lo, hi, goal):
        """True if every build in the box costs more than there is."""
        return any(self._excess(lo, hi, goal, price) > 0 for price in self.prices)

    def _set_price(self, lo, hi):
        """What a sixth of an item is worth in exp: whatever judges the best build's surroundings hardest."""
        b = self.best
        if not b or not self.gear.units: return
        near = []
        for (kind, s), l, h in zip(self.dims, lo, hi):
            x = c.tactics_bonus(b.f[s]) if kind == 'tactics' else b.bless if kind == 'bless' else b.f[s]
            near.append((max(l, x - 6), min(h, x + 6)))
        l, h = tuple(x[0] for x in near), tuple(x[1] for x in near)
        if any(x > y for x, y in near): return
        grid = [0.0] + [self.exp * 10 ** (-4 + k / 5) for k in range(13)]
        best = max(grid, key=lambda q: self._excess(l, h, b.goal + 1, q, 12))
        self.prices = [best] if best == 0 else [best, 0.0]

    def _skills(self, lo, hi, goal, price):
        """([(cost curve, needed points, [(search value, weight)])], exp left for them)"""
        dims, at = self.dims, self.pos
        jb = at.get(('bless', V['bless']))
        jt = at.get(('tactics', V['tactics']))
        b_hi = hi[jb] if jb is not None else 0
        shift, fixed, first = [], 0, set()  # skills: (stat, constant, {dim: weight}) = what must come from raise + mods
        for i, (kind, s) in enumerate(dims):
            if kind == 'att': continue
            if kind == 'tactics': need, w = 0, {i: 100 / 15}
            elif kind == 'bless': need, w = 0, {i: 4.0}
            else: need, w = 0, {i: 1.0}
            shift.append((s, need, w))
            first.add(s)
        for term in self.goals + self.floors:
            want = (goal if term.at_least is None else term.at_least) - term.const
            local, w = None, {}
            for s, x in term.w.items():
                i = at.get(('att', s))
                if i is None: i = at.get(('stat', s))
                if i is None: local = (s, x)
                else: w[i] = -x
            if local and local[0] not in first:
                s, x = local
                first.add(s)
                shift.append((s, want / x, {i: v / x for i, v in w.items()}))
        free = self.exp - sum(_COST[s][r] for s, r in self.start.items() if s not in first and ('att', s) not in at)
        free += price * self.gear.units
        if self.min_hp:
            n = max(self.min_hp(self._hi_stat(V['immunity'], hi) or 0, self._hi_stat(V['magicshield'], hi) or 0),
                    max((t.at_least - t.const for t in self.floors if list(t.w) == [0]), default=0))
            shift = [x for x in shift if x[0]] + [(0, n, {})]
            if 0 not in first: free += _COST[0][self.start[0]]
        full = []
        for s, need, w in shift:
            if s > V['str']:
                w = dict(w)
                if c.tactical(s) and jt is not None:
                    w[jt] = w.get(jt, 0) - 1.0
                for a in c.SKILL[s][0] or ():
                    i = at.get(('att', a))
                    if i is None: need -= 2.0
                    else:
                        w[i] = w.get(i, 0) - 0.2
                        if s == V['bless']:  # cast without the old bless
                            r = need_raised('own', lo[i], 0, MODS, b_hi, self.start[a], self.cap[a])
                            r = (self.cap[a] if r is None else r) // 2
                            if r >= b_hi: w[jb] = w.get(jb, 0) + 0.2
                            else: need += 0.2 * min(lo[jb], r)
            h = self._hull(s, price)
            full.append((h, need, list(w.items())))
        return full, free

    def _excess(self, lo, hi, goal, price, turns=5):
        """At least how much more than the exp every build in the box costs (0 or less: unknown). Each skill's
        cost curve is replaced by a line under it (the curve's own convex
        envelope at a guessed optimum), which splits the total into one small
        minimum per search value; item slots are paid for at the given price.
        Any guess and any price is valid, good ones are sharp."""
        full, free = self._skills(lo, hi, goal, price)
        dims, b_hi = self.dims, self._help(hi)[2]
        x = [(l + h) / 2 for l, h in zip(lo, hi)]
        worst = -INF
        for turn in range(turns):
            total, slope = 0.0, [0.0] * len(dims)
            for h, need, w in full:
                p = need + sum(v * x[i] for i, v in w)
                y, k = h.line(p)
                total += y + k * need
                if k:
                    for i, v in w: slope[i] += k * v
            new = []
            for i, (kind, s) in enumerate(dims):
                if kind == 'att': q, v = self._hull(s, price, b_hi).lowest(slope[i], lo[i], hi[i])
                else:
                    q = lo[i] if slope[i] >= 0 else hi[i]
                    v = slope[i] * q
                new.append(q)
                total += v
            worst = max(worst, total - free)
            if worst > 0 and turns < 9: break
            f = 1.0 / (turn + 2)
            x = [(1 - f) * p + f * q for p, q in zip(x, new)]
        self.spot = x
        return worst

    # ----- packing the mods into items -----
    def pack(self, d, budget, quick=False):
        """Items for the demands within the exp budget, or None. self.sure says
        whether None is proven (every set of items ruled out) or only not found."""
        self.sure = True
        table = {}
        for s, (kind, need, base, b) in d.items():
            row = []
            for m in range(0, MODS + 1):
                r = need_raised(kind, need, base, m, b, self.start[s], self.cap[s])
                row.append(1e10 * (MODS + 1 - m) if r is None else _COST[s][r])  # out of reach: any mod helps
                if r == self.start[s]: break
            table[s] = row + [row[-1]] * (420 - len(row))
        stats = [s for s in d if table[s][0] > table[s][-1]]
        m = dict.fromkeys(stats, 0)
        total = sum(row[0] for row in table.values())
        if total <= budget: return []
        types = self.gear.types(stats)
        if not types: return None
        items = []

        def gain(t): return sum(table[s][m[s]] - table[s][m[s] + t[1]] for s in t[0])

        def add(t, sign=1):
            nonlocal total
            for s in t[0]:
                total -= table[s][m[s]]
                m[s] += sign * t[1]
                total += table[s][m[s]]

        def best_type(): return max((gain(t), i) for i, t in enumerate(types))

        def fill():
            while len(items) < self.gear.slots:
                g, i = best_type()
                if g <= 0: break
                add(types[i])
                items.append(types[i])
        fill()
        while total > budget and items:
            before, best = total, None
            outs = [(i,) for i in range(len(items))]
            if not quick: outs += [(i, j) for i in range(len(items)) for j in range(i)]
            for out in outs:
                taken, put = [items[i] for i in out], []
                for t in taken: add(t, -1)
                for _ in out:
                    g, i = best_type()
                    if g <= 0: break
                    add(types[i])
                    put.append(types[i])
                if total < before and (best is None or total < best[0]): best = (total, out, put)
                for t in put: add(t, -1)
                for t in taken: add(t)
            if best is None: break
            _, out, put = best
            for i in sorted(out, reverse=True): add(items.pop(i), -1)
            for t in put:
                add(t)
                items.append(t)
            fill()
        if total <= budget: return items
        if quick: return None

        # try every set of items, as long as it takes no more than PACK_TRIES steps
        while items: add(items.pop(), -1)
        types.sort(key=lambda t: -gain(t))
        after = [{} for _ in range(len(types) + 1)]  # the most one item can give each stat from type i on
        for i in range(len(types) - 1, -1, -1):
            after[i] = dict(after[i + 1])
            for s in types[i][0]: after[i][s] = max(after[i].get(s, 0), types[i][1])
        done = sum(table[s][0] for s in table if s not in m)
        tries = 0

        def go(i, left):
            nonlocal tries
            if total <= budget: return True
            if not left or i == len(types): return False
            tries += 1
            if tries > PACK_TRIES: return False
            low = done
            for s in stats:
                low += table[s][min(m[s] + left * after[i].get(s, 0), len(table[s]) - 1)]
            if low > budget: return False
            for j in range(i, len(types)):
                t = types[j]
                if all(table[s][m[s]] == table[s][-1] for s in t[0]): continue
                add(t)
                items.append(t)
                if go(j, left - 1): return True
                items.pop()
                add(t, -1)
                if tries > PACK_TRIES: return False
            return False
        if go(0, self.gear.slots): return items
        self.sure = tries <= PACK_TRIES
        return None

    def build(self, point, goal, quick=False):
        """A real build for a point, checked with the full rules, or None."""
        self.sure = True
        got = self.feasible(point, point, goal)
        if not got: return None
        d, budget = got
        items = self.pack(d, budget, quick)
        if items is None: return None
        g = {}
        for t in items:
            for s in t[3]: g[s] = g.get(s, 0) + t[1]
        r = dict(self.start)
        for s, (kind, need, base, b) in d.items():
            r[s] = need_raised(kind, need, base, min(g.get(s, 0), MODS), b, self.start[s], self.cap[s])
        sol = Build(self, r, g, items)
        if sol.goal >= goal and sol.ok(): return sol
        self.sure = False
        return None

    # ----- the search -----
    def _top(self, lo, hi, start):
        """Highest goal the box might reach; start must be feasible."""
        lo_g, hi_g = start, start + 4
        while self.feasible(lo, hi, hi_g): lo_g, hi_g = hi_g, hi_g + 2 * (hi_g - lo_g)
        while hi_g - lo_g > 1:
            mid = (lo_g + hi_g) // 2
            if self.feasible(lo, hi, mid): lo_g = mid
            else: hi_g = mid
        return lo_g

    def solve(self, seconds=20):
        begin = time.time()
        lo, hi = [], []
        base = max(self.cap[a] for a in ATT) * 6 // 5  # the highest base there can be, and the highest tactics bonus
        tactics = (self.cap.get(V['tactics'], 0) * 3 // 2 + base) * 15 // 100
        for kind, s in self.dims:
            cap = self.cap[s]
            top = cap + cap // 2
            if kind == 'att':
                lo.append(self.start[s])
                hi.append(top + (cap // 2 if self.mage else 0))
            else:
                top += base + tactics
                lo.append(0)
                hi.append(top * 15 // 100 if kind == 'tactics' else top // 4 if kind == 'bless' else top)
        lo, hi = tuple(lo), tuple(hi)
        floor = 0
        while self.feasible(lo, hi, floor) is None:
            floor -= 25
            if floor < -200: return None  # not even the freest reading of the rules allows it
        self.best, self.maybe = None, floor - 1
        self._climb(lo, hi, floor, begin + seconds * 0.4)
        goal = self.best.goal if self.best else floor - 1
        self._set_price(lo, hi)
        stack, late = [(lo, hi)], False
        while stack:
            if time.time() - begin > seconds:
                late = True
                break
            lo, hi = stack.pop()
            if not self.feasible(lo, hi, goal + 1) or self.too_dear(lo, hi, goal + 1): continue
            if self._same_help(lo, hi): hi = lo
            if lo == hi:
                while True:
                    b = self.build(lo, goal + 1)
                    if not b: break
                    self.best, goal = b, b.goal
                if not self.sure and self.feasible(lo, lo, goal + 1): self.maybe = max(self.maybe, self._top(lo, lo, goal + 1))
                continue
            i = self._split(lo, hi, goal + 1)
            mid = (lo[i] + hi[i]) // 2
            stack.append((lo, hi[:i] + (mid,) + hi[i + 1:]))
            stack.append((lo[:i] + (mid + 1,) + lo[i + 1:], hi))
        bound = max(goal, self.maybe)
        if late:
            for lo, hi in stack:
                while self.feasible(lo, hi, bound + 1) and not self.too_dear(lo, hi, bound + 1): bound += 1
        if not self.best: return None
        self.best = self._trim(self.best)
        self.best.gap, self.best.late = max(0, bound - self.best.goal), late
        self.best.seconds, self.best.checks = time.time() - begin, self.count
        return self.best

    def _trim(self, b):
        """Drop raised points that turned out to do nothing."""
        for s in sorted(b.r, key=lambda s: -c.SKILL[s][1]):
            while b.r[s] > self.start[s]:
                n = Build(self, {**b.r, s: b.r[s] - 1}, b.g, b.items)
                if n.goal < b.goal or not n.ok(): break
                b = n
        return b

    def _split(self, lo, hi, goal):
        """Which search value to halve: the one that bends the cost curves most
        over this box, since bends are what the lines under them miss."""
        price = self.prices[0]
        score = [1e-3 * (y - x) / (y + 1) for x, y in zip(lo, hi)]
        for h, need, w in self._skills(lo, hi, goal, price)[0]:
            a = need + sum(v * (lo[i] if v > 0 else hi[i]) for i, v in w)
            b = need + sum(v * (hi[i] if v > 0 else lo[i]) for i, v in w)
            if b <= a: continue
            bend = (h.at(a) + h.at(b)) / 2 - h.at((a + b) / 2)
            if b > h.last: bend += (b - h.last) * (h.k[-1] if h.k else 0)
            bend += RANGE * (h.at(b) - h.at(a))
            for i, v in w: score[i] += bend * abs(v) * (hi[i] - lo[i]) / (b - a)
        if self.min_hp:
            h = self._hull(0, price)
            for s, o in ((V['immunity'], V['magicshield']), (V['magicshield'], V['immunity'])):
                i = self.pos.get(('stat', s))
                if i is None or lo[i] == hi[i]: continue
                x = self._hi_stat(o, hi) or 0
                p, q = (((v, x) if s == V['immunity'] else (x, v)) for v in (lo[i], hi[i]))
                score[i] += h.at(self.min_hp(*p)) - h.at(self.min_hp(*q))
        return max((i for i in range(len(lo)) if hi[i] > lo[i]), key=lambda i: score[i])

    def _same_help(self, lo, hi):
        a, t, b = self._help(lo)
        a2, t2, b2 = self._help(hi)
        if t != t2 or b != b2: return False
        for (kind, s), x, y in zip(self.dims, lo, hi):
            if x != y and (kind != 'att' or any(s in term.w for term in self.goals + self.floors)): return False
        if b and a != a2:
            # bless is cast without itself: keep its base apart too, or wait for the point
            if any(a[s] != a2[s] for s in (V['wis'], V['int'])): return False
        skills = {s for s in self.used if c.SKILL[s][0]} | ({V['speed']} if self.speed is not None else set())
        return all(self._base(s, a) == self._base(s, a2) for s in skills)

    def _guess(self, lo, hi, floor):
        """Where the best build should be if values could be split freely: the
        optimum behind the bound of the whole search range."""
        low, high = floor, floor + 16
        while self._excess(lo, hi, high, self.prices[0], 12) <= 0 and high < 20000: low, high = high, high * 2 + 64
        while high - low > 1:
            mid = (low + high) // 2
            if self._excess(lo, hi, mid, self.prices[0], 12) > 0: high = mid
            else: low = mid
        self._excess(lo, hi, low, self.prices[0], 40)
        return tuple(min(h, max(l, int(x + 0.5))) for x, l, h in zip(self.spot, lo, hi))

    def _climb(self, lo, hi, floor, until):
        """A good first build: walk uphill from the guess, then from plain starts."""
        begin, n = time.time(), len(lo)
        starts = ['guess', 'guess', 0.25, (0.25, 0.5), 0.4, (0.4, 0.5), 0.1]
        for turn, frac in enumerate(starts):
            if frac == 'guess': p = self._guess(lo, hi, floor)
            else:
                part, skew = frac if isinstance(frac, tuple) else (frac, 1)
                p = tuple(int(l + (h - l) * part * (skew if d[0] == 'stat' else 1)) for d, l, h in zip(self.dims, lo, hi))
            stop = min(until, begin + (until - begin) * (0.3, 0.6, 0.7, 0.8, 0.9, 0.95, 1.0)[turn])
            val = self._top(p, p, floor) if self.feasible(p, p, floor) else floor - 1
            for step in (8, 4, 2, 1) if frac == 'guess' else (16, 8, 4, 2, 1):
                moved = True
                while moved and time.time() < stop:
                    moved = False
                    moves = [(i, s) for i in range(n) for s in (step, -step)]
                    tries = [(x,) for x in moves] + [(x, y) for x in moves for y in moves if x[0] < y[0]]
                    for t in tries:
                        q = list(p)
                        for i, s in t: q[i] = min(hi[i], max(lo[i], q[i] + s))
                        q = tuple(q)
                        if q == p or self.feasible(q, q, val + 1) is None: continue
                        p, val, moved = q, self._top(q, q, val + 1), True
                        break
            for share in (1.0, 0.95, 0.9, 0.8, 0.65, 0.4, 0.0):  # less is easier to find items for
                q = tuple(int(l + (x - l) * share) for x, l in zip(p, lo))
                val = self._top(q, q, floor) if self.feasible(q, q, floor) else floor - 1
                g, back = val, 1
                while g >= floor and not (self.best and self.best.goal >= g):
                    b = self.build(q, g, True)
                    if b:
                        self.best, self.point = b, q
                        break
                    g, back = g - back, back + 1
                if self.best and share < 0.9: break
            if turn == 0: self._set_price(lo, hi)
            if time.time() > until: break
        self._polish(lo, hi, time.time() + 0.6 * (until - begin))

    def _polish(self, lo, hi, until):
        """Walk on from the best build, counting only what items allow."""
        moved = bool(self.best)
        while moved:
            moved = False
            for step in (6, 3, 2, 1):
                moves = [(i, x) for i in range(len(lo)) for x in (step, -step)]
                for t in [(x,) for x in moves] + [(x, y) for x in moves for y in moves if x[0] < y[0]]:
                    if time.time() > until: return
                    q = list(self.point)
                    for i, x in t: q[i] = min(hi[i], max(lo[i], q[i] + x))
                    b = self.build(tuple(q), self.best.goal + 1, True)
                    if b: self.best, self.point, moved = b, tuple(q), True

class Build:
    """One finished build; every number comes from character.finals()."""

    def __init__(self, p, r, g, items):
        self.p, self.r, self.g, self.items = p, r, g, items
        self.gap, self.late, self.seconds, self.checks = None, False, 0, 0
        self.bless = c.bless_of(p.cls, r, g) if p.mage else 0
        self.f = c.finals(p.cls, r, g, self.bless, p.level, p.weapon, p.fixed)
        self.goal = min(t.value(self.f) for t in p.goals)
        self.used = sum(raised_cost(s, x) for s, x in r.items())

    def ok(self):
        p, f = self.p, self.f
        if self.used > p.exp: return False
        if any(t.value(f) < t.at_least for t in p.floors): return False
        if p.min_hp and f[0] < p.min_hp(f[V['immunity']], f.get(V['magicshield'], 0)): return False
        return p.speed is None or f[V['speed']] >= p.speed
