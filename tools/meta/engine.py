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

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'builds'))
import character as c  # noqa: E402
import combat  # noqa: E402
from combat import SKILL_SCALE, weapon_elsewhere  # noqa: E402

V = c.V
ROWS = 13
STATS = ('hp endurance mana armor weapon offense defense speed immunity magicshield lightning fire freeze warcry heal '
         'duration meditate regenerate stealth perception rage whirlwind charge banner staffbonus fight surround').split()
POLICY = ('shield', 'heal', 'freeze', 'warcry', 'flash', 'fire', 'ball', 'ring', 'dist', 'reserve', 'fast', 'swing', 'hold', 'frost', 'whirl', 'charge', 'banner')
RULES = dict(size=21, near=6, far=10, limit=90 * 24, react=4, potions=0, pot_hp=64, pot_mana=64, pot_end=64,
             fire_cost=6000, flash_cost=6000, freeze_cost=6000, warcry_cost=12000, fire_dmg=8, flash_dmg=5,
             heal_part=50, heal_slot=0, freeze_time=6 * 24, warcry_time=10 * 24, extra_hp=0, hold=1, regen_wait=240, class_skills=0,
             frost_aura=50, strike=3, ball_beside=1, pierce=0, scale=SKILL_SCALE, staff=0)  # regen_wait: ticks after a fight between players, walking too (regen.h); 0 is 3.5, 4 s and only standing
# frost_aura: percent of a Frostbolt's damage for whoever it passes (src/classskill.h FROST_AURA); strike: tiles lightning reaches (src/effect.h STRIKE_RANGE)
# pierce=1: nobody stops a Lightning Ball, only walls do, as against monsters
# ball_beside=0: no Lightning Ball while an enemy stands straight beside the caster, 3.5's rule
# scale: src/nolimit.h SKILL_SCALE, 0 is 3.5
# staff: percent of a staff's bonus that counts against players (src/balance.h STAFF_PVP)
# class_skills=1: the class picks' rules (src/classskill.c): Frostbolt, the new Heal, resistance after a stun or freeze
DONE = ('hp', 'shield', 'swings', 'hits', 'fireballs', 'flashes', 'balls', 'rings', 'freezes', 'warcries', 'shields',
        'heals', 'potions', 'steps', 'frostbolts', 'spins', 'charges', 'standards')


def _compiler():
    for x in (os.environ.get('CC'), 'cc', 'gcc', 'clang', 'C:/msys64/clang64/bin/clang.exe'):
        if x and shutil.which(x): return shutil.which(x)
    raise SystemExit('no C compiler: set CC')


def _load():
    src = os.path.join(HERE, 'fight.c')
    code = b''.join(open(os.path.join(HERE, *x), 'rb').read() for x in (('fight.c',), ('..', '..', 'src', 'classskill.c'), ('..', '..', 'src', 'classskill.h'), ('..', '..', 'src', 'balance.h')))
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


def ints(values):
    values = list(values)
    return (ctypes.c_int32 * len(values))(*values)


def rules(**change):
    r = dict(RULES)
    for k, v in change.items():
        if k not in r: raise KeyError(k)
        r[k] = v
    return ints(r.values())


def policy(**change):
    p = dict(shield=0, heal=0, freeze=0, warcry=0, flash=0, fire=0, ball=0, ring=0, dist=1, reserve=0, fast=1, swing=1, hold=1, frost=0, whirl=0, charge=0, banner=0)
    p.update(change)
    return tuple(p[k] for k in POLICY)


def table(cls, r, gear, level, weapon, fixed, dense=False):
    """The finals the engine wants: one row per point Warcry takes off the attributes. dense: weapons count in full."""
    out = []
    bless = c.bless_of(cls, r, gear)
    for k in range(ROWS):
        g = dict(gear)
        for a in ('wis', 'int', 'agi', 'str'): g[V[a]] = g.get(V[a], 0) - k
        f = c.finals(cls, r, g, bless, level, weapon, fixed)
        if fixed.get(V['weapon']) == c.BEST and not dense:  # against players a weapon counts as in 3.5
            held = c.held_weapon(weapon, r.get(V[weapon], 0), f[V[weapon]])
            f[V['weapon']] += weapon_elsewhere(held, weapon == 'hand') - held
        row = [f.get(V.get(s), 0) for s in STATS]  # 'fight' is the weapon skill in use
        row[-3] = combat.staff_percent(c.weapon_tier(r.get(V['staff'], 0)), level) if weapon == 'staff' and cls == 'mage' else 0  # not the skill
        row[-2] = f[V[weapon]]
        if row[-1]: row[-1] = f[V[weapon]] + 2 * f[V['surround']] - 20
        out += row
    return ints(out)


def fight(tab_a, pol_a, tab_b, pol_b, n=200, seed=1, rule=None, full=False):
    """Win rate of A (a draw counts half). Teams: a list of tables, and the policies one after the other."""
    size = ROWS * len(STATS)
    if isinstance(tab_a, list): tab_a = ints(x for t in tab_a for x in t)
    if isinstance(tab_b, list): tab_b = ints(x for t in tab_b for x in t)
    na, nb = len(tab_a) // size, len(tab_b) // size
    if len(pol_a) != na * len(POLICY) or len(pol_b) != nb * len(POLICY) or na + nb > 16: raise ValueError('one policy each, 16 fighters at most')
    out = (ctypes.c_double * (4 + 2 * len(DONE)))()
    LIB.fights(na, tab_a, ints(pol_a), nb, tab_b, ints(pol_b), RULE if rule is None else rule, int(n), ctypes.c_uint64(seed), out)
    win = (out[0] + out[1] / 2) / n
    if not full: return win
    k = len(DONE)
    done = [x / n for x in out]
    return dict(win=win, draw=done[1], seconds=done[2], late=done[3], a=dict(zip(DONE, done[4:4 + k])), b=dict(zip(DONE, done[4 + k:])))


RULE = rules()
