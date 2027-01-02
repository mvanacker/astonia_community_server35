"""Group fights: loads group.c, reads the clan spawner rooms from the zone file.

room(level) -> battle(room, team_a, team_b). A team is a list of (Build, policy);
a policy is stage 1's plus the group part (GPOLICY), see play().
"""

import ctypes
import hashlib
import os
import re
import subprocess
import sys
import tempfile
from collections import deque

import engine as e

ZONE = os.path.join(e.HERE, '..', '..', 'zones', '30', 'wr_spawner.map')
GW = 31
ROLES = ('front', 'guard', 'sniper', 'diver', 'back')
GPOLICY = e.POLICY + ('role', 'version', 'target', 'rest', 'retreat', 'carry', 'early')
"""role: ROLES, version: 0 or 1 of it, for a sniper 2 or 3: he stays and tanks who comes, target: 0 nearest, 1 weakest, 2 whoever is at the pedestal, 3 healers
rest, retreat: percent of mana or hp at which he hides to rest, carry: how much he should be the one at the pedestal,
early: goes there at once instead of when it is quiet. freeze, warcry and whirl: how many enemies it must reach."""
T = 24
# the real place stays locked 15 to 45 minutes after the spawn (clanmaster.c, drdata 36); nobody fights that long here
GRULES = dict(e.RULES, hold=0, scene=0, unlock=240 * T, take=120 * T, glimit=420 * T)
MEMBER = ('hp', 'shield', 'healed', 'frozen', 'cried', 'dead', 'claim')


def _load():
    names = [os.path.join(e.HERE, x) for x in ('group.c', 'fight.c', '../../src/classskill.c', '../../src/classskill.h', '../../src/balance.h')]
    tag = hashlib.sha256(b''.join(open(x, 'rb').read() for x in names)).hexdigest()[:16]
    out = os.path.join(tempfile.gettempdir(), f'astonia_group_{tag}' + ('.dll' if os.name == 'nt' else '.so'))
    if not os.path.exists(out):
        cc, tmp = e._compiler(), out + str(os.getpid())
        env = dict(os.environ, PATH=os.path.dirname(cc) + os.pathsep + os.environ['PATH'])
        cmd = [cc, '-O2', '-Wall', '-Werror', '-Wno-unused-function', '-shared', '-o', tmp, names[0]]
        subprocess.run(cmd + ([] if os.name == 'nt' else ['-fPIC']), check=True, env=env)
        try: os.replace(tmp, out)
        except OSError: pass
    lib = ctypes.CDLL(out)
    lib.battles.restype = None
    return lib


LIB = _load()
_ZONE, _ROOMS = {}, {}


def zone():
    if not _ZONE:
        now = None
        for line in open(ZONE, encoding='latin1'):
            line = line.split('#')[0].strip()
            if line.startswith('field='): now = _ZONE.setdefault(tuple(int(x) for x in line[7:-1].split(',')), dict(flags=set(), it=''))
            elif line.startswith('flag='): now['flags'].add(line[5:])
            elif line.startswith('it='): now['it'] = line[3:]
    return _ZONE


def spawners():
    return {int(v['it'].split('_')[2]): k for k, v in zone().items() if re.match(r'clan_spawner_\d+$', v['it'])}


class Room:
    """One spawner's room: everything one can walk to from the pedestal without using a door."""

    def __init__(self, level):
        f, (sx, sy) = zone(), spawners()[level]
        seen, todo, doors = {(sx, sy)}, deque([(sx, sy)]), []
        while todo:
            x, y = todo.popleft()
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                n = (x + dx, y + dy)
                v = f.get(n)
                if not v or n in seen: continue
                if 'clan_door' in v['it']:
                    doors.append((x, y))  # one arrives on this side. base.c teleport_door_driver
                    continue
                if 'MF_MOVEBLOCK' in v['flags']: continue
                seen.add(n)
                todo.append(n)
        x0, y0 = min(x for x, _ in seen) - 1, min(y for _, y in seen) - 1
        seen = {(x, y) for x, y in seen if x - x0 < GW - 1 and y - y0 < GW - 1}  # room 52 has a hole in its wall
        flag = bytearray(GW * GW)
        for y in range(GW):
            for x in range(GW):
                v = f.get((x + x0, y + y0), dict(flags={'MF_MOVEBLOCK', 'MF_SIGHTBLOCK', 'MF_SOUNDBLOCK'}, it=''))['flags']
                k = (x + x0, y + y0) not in seen
                flag[x + y * GW] = (('MF_MOVEBLOCK' in v) or k) | (('MF_SIGHTBLOCK' in v) << 1) | (('MF_FIRETHRU' in v) << 2) | (bool(v & {'MF_SOUNDBLOCK', 'MF_SHOUTBLOCK'}) << 3)
                if k and 'door' in f.get((x + x0, y + y0), dict(it=''))['it']: flag[x + y * GW] = 11
        self.level, self.flag, self.origin = level, bytes(flag), (x0, y0)
        self.spot = sx - x0 + (sy - y0) * GW
        self.doors = sorted({x - x0 + (y - y0) * GW for x, y in doors})
        self.number = _number(self.flag, self.spot, self.doors)

    def show(self):
        out = ''
        for y in range(GW):
            for x in range(GW):
                t = x + y * GW
                k = self.flag[t]
                out += '$' if t == self.spot else 'D' if t in self.doors else '.' if not k & 1 else '#' if k & 2 else '~' if k & 4 else 'o'
            out += '\n'
        return out


def _number(flag, spot, doors):
    key = (flag, spot)
    if key not in _ROOMS:
        _ROOMS[key] = len(_ROOMS)
        LIB.load_room(_ROOMS[key], flag, spot, len(doors), e.ints(doors))
    return _ROOMS[key]


class Field:
    """Open ground of size x size tiles without a pedestal, to compare with stage 1."""

    def __init__(self, size=21):
        a = (GW - size) // 2
        flag = bytes(0 if a <= x < a + size and a <= y < a + size else 11 for y in range(GW) for x in range(GW))
        self.number = _number(flag, -1, [])


def room(level): return Room(level)


def rules(**change):
    r = dict(GRULES)
    for k, v in change.items():
        if k not in r: raise KeyError(k)
        r[k] = v
    return e.ints(r.values())


def play(base, **change):
    """A group policy from a stage 1 policy or a group policy."""
    p = dict(role=0, version=0, target=0, rest=0, retreat=0, carry=0, early=0)
    p.update(zip(GPOLICY, base))
    for k in change:
        if k not in p: raise KeyError(k)
    if isinstance(change.get('role'), str): change['role'] = ROLES.index(change['role'])
    p.update(change)
    return tuple(p[k] for k in GPOLICY)


def battle(where, a, b, n=100, seed=1, rule=None, full=False):
    """Win rate of team a (a draw counts half). Teams: [(Build or finals table, policy)]."""
    if not 1 < len(a) + len(b) <= 16: raise ValueError('16 fighters at most')

    def tab(team): return e.ints(x for m, _ in team for x in getattr(m, 'tab', m))

    def pol(team): return e.ints(x for _, p in team for x in p)
    k, nd = len(e.DONE), len(MEMBER)
    out = (ctypes.c_double * (5 + 2 * k + (len(a) + len(b)) * nd))()
    LIB.battles(where.number, len(a), tab(a), pol(a), len(b), tab(b), pol(b), RULE if rule is None else rule, int(n), ctypes.c_uint64(seed), out)
    win = (out[0] + out[1] / 2) / n
    if not full: return win
    d = [x / n for x in out]
    who = [dict(zip(MEMBER, d[5 + 2 * k + i * nd:])) for i in range(len(a) + len(b))]
    return dict(win=win, draw=d[1], seconds=d[2], jewel=d[3], late=d[4], a=dict(zip(e.DONE, d[5:5 + k])), b=dict(zip(e.DONE, d[5 + k:])),
                who_a=who[:len(a)], who_b=who[len(a):])


RULE = rules()

if __name__ == '__main__':
    for lv in [int(x) for x in sys.argv[1:]] or sorted(spawners()): print(lv), print(room(lv).show())
