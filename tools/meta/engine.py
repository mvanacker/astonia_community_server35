"""Loads fight.c: builds in, win rates out.

build.finals -> table() -> fight(). Everything about one fight that can be
changed without touching C is in RULES (spell costs, damage, a slot for heals
of their own, potions, field, time limit), so Astonia 4 rules can be tried.
"""

import ctypes
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import threading

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'builds'))
import character as c  # noqa: E402

V = c.V
ROWS = 13
STATS = ('hp endurance mana armor weapon offense defense speed immunity magicshield lightning fire freeze warcry heal '
         'duration meditate regenerate stealth perception rage surround').split()
POLICY = ('shield', 'heal', 'freeze', 'warcry', 'flash', 'fire', 'ball', 'ring', 'dist', 'reserve', 'fast', 'swing', 'hold')
RULES = dict(size=21, near=6, far=10, limit=90 * 24, react=4, potions=0, pot_hp=64, pot_mana=64, pot_end=64,
             fire_cost=6000, flash_cost=6000, freeze_cost=6000, warcry_cost=12000, fire_dmg=8, flash_dmg=5,
             heal_part=50, heal_slot=0, freeze_time=6 * 24, warcry_time=10 * 24, extra_hp=0, hold=1)
DONE = ('hp', 'shield', 'swings', 'hits', 'fireballs', 'flashes', 'balls', 'rings', 'freezes', 'warcries', 'shields',
        'heals', 'potions', 'steps')


def _compiler():
    for x in (os.environ.get('CC'), 'cc', 'gcc', 'clang', 'C:/msys64/clang64/bin/clang.exe'):
        if x and shutil.which(x): return shutil.which(x)
    raise SystemExit('no C compiler: set CC')


def _load():
    src = os.path.join(HERE, 'fight.c')
    code = open(src, 'rb').read()
    ext = '.dll' if os.name == 'nt' else '.so'
    out = os.path.join(tempfile.gettempdir(), 'astonia_fight_' + hashlib.sha256(code).hexdigest()[:16] + ext)
    if not os.path.exists(out):
        cc, tmp = _compiler(), out + str(os.getpid())
        env = dict(os.environ, PATH=os.path.dirname(cc) + os.pathsep + os.environ['PATH'])
        cmd = [cc, '-O2', '-Wall', '-Werror', '-shared', '-o', tmp, src]
        subprocess.run(cmd + ([] if os.name == 'nt' else ['-fPIC']), check=True, env=env)
        try: os.replace(tmp, out)
        except OSError: pass  # somebody else was first
    lib = ctypes.CDLL(out)
    lib.fights.restype = None
    return lib


LIB = _load()
_I32 = ctypes.POINTER(ctypes.c_int32)


def rules(**change):
    r = dict(RULES)
    for k, v in change.items():
        if k not in r: raise KeyError(k)
        r[k] = v
    return np.array(list(r.values()), np.int32)


def policy(**change):
    p = dict(shield=0, heal=0, freeze=0, warcry=0, flash=0, fire=0, ball=0, ring=0, dist=1, reserve=0, fast=1, swing=1, hold=1)
    p.update(change)
    return tuple(p[k] for k in POLICY)


def table(cls, r, gear, level, weapon, fixed):
    """The finals the engine wants: one row per point Warcry takes off the attributes."""
    out = np.zeros((ROWS, len(STATS)), np.int32)
    bless = c.bless_of(cls, r, gear)
    for k in range(ROWS):
        g = dict(gear)
        for a in ('wis', 'int', 'agi', 'str'): g[V[a]] = g.get(V[a], 0) - k
        f = c.finals(cls, r, g, bless, level, weapon, fixed)
        for i, s in enumerate(STATS): out[k, i] = f.get(V[s], 0)
        if out[k, -1]: out[k, -1] = f[V[weapon]] + 2 * f[V['surround']] - 20
    return out


def fight(tab_a, pol_a, tab_b, pol_b, n=200, seed=1, rule=None, full=False):
    """Win rate of A (a draw counts half). Teams: 3-dimensional tables and a policy per fighter."""
    ta, tb = np.asarray(tab_a, np.int32), np.asarray(tab_b, np.int32)
    na, nb = (1 if ta.ndim == 2 else len(ta)), (1 if tb.ndim == 2 else len(tb))
    ta, tb = np.ascontiguousarray(ta), np.ascontiguousarray(tb)
    pa, pb = np.array(pol_a, np.int32).ravel(), np.array(pol_b, np.int32).ravel()
    if len(pa) != na * len(POLICY) or len(pb) != nb * len(POLICY) or na + nb > 16: raise ValueError('one policy each, 16 fighters at most')
    r = RULE if rule is None else rule
    out = np.zeros(4 + 2 * len(DONE))
    LIB.fights(na, ta.ctypes.data_as(_I32), pa.ctypes.data_as(_I32), nb, tb.ctypes.data_as(_I32), pb.ctypes.data_as(_I32),
               r.ctypes.data_as(_I32), int(n), ctypes.c_uint64(seed), out.ctypes.data_as(ctypes.POINTER(ctypes.c_double)))
    COUNT.n = getattr(COUNT, 'n', 0) + n
    out /= n
    win = out[0] + out[1] / 2
    if not full: return win
    k = len(DONE)
    return dict(win=win, draw=out[1], seconds=out[2], late=out[3], a=dict(zip(DONE, out[4:4 + k])), b=dict(zip(DONE, out[4 + k:])))


RULE = rules()
COUNT = threading.local()
