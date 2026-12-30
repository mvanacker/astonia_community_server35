"""Several levels side by side, one process each: python tools/meta/runs.py "15 24 34" "1 2" [arguments of meta.py run]
JOBS=8 at most at once; logs and results in tools/meta/out."""

import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import engine  # noqa: F401  compiles fight.c once

here = os.path.dirname(os.path.abspath(__file__))
os.makedirs(os.path.join(here, 'out'), exist_ok=True)


def one(job):
    level, seed = job
    name = f'{level}_{seed}' + ''.join('_' + x.replace('=', '') for x in sys.argv[3:] if '=' in x)
    with open(os.path.join(here, 'out', f'log_{name}.txt'), 'w') as log:
        subprocess.run([sys.executable, os.path.join(here, 'meta.py'), 'run', '--level', level, '--seed', seed, *sys.argv[3:]],
                       stdout=log, stderr=subprocess.STDOUT, env=dict(os.environ, OPENBLAS_NUM_THREADS='1'))


with ThreadPoolExecutor(int(os.environ.get('JOBS', 8))) as pool:
    list(pool.map(one, [(lv, s) for s in sys.argv[2].split() for lv in sys.argv[1].split()]))
