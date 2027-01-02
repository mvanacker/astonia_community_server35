#!/usr/bin/env python3
"""Every check of the smoke test is in a group, and CI plays every group: a
function of tests/smoke/smoke_test.py that checks something must be reached
from GROUPS, and run.sh and the workflow must know the same groups."""

import ast
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent


def errors(smoke, run_sh, workflow):
    tree = ast.parse(smoke)
    functions = {f.name: f for f in tree.body if isinstance(f, ast.FunctionDef)}

    def uses(f):
        """The functions it names, without its own variables that happen to be called the same."""
        own = {n.id for n in ast.walk(f) if isinstance(n, ast.Name) and isinstance(n.ctx, ast.Store)} | {n.arg for n in ast.walk(f) if isinstance(n, ast.arg)}
        return {n.id for n in ast.walk(f) if isinstance(n, ast.Name) and n.id in functions} - own

    names = {name: uses(f) for name, f in functions.items()}

    def reached(start):
        seen, todo = set(), list(start)
        while todo:
            name = todo.pop()
            if name not in seen:
                seen.add(name)
                todo += names.get(name, ())
        return seen

    table = next(a.value for a in tree.body if isinstance(a, ast.Assign) and getattr(a.targets[0], "id", "") == "GROUPS")
    groups = {k.value: [f.id for f in v.elts] for k, v in zip(table.keys, table.values)}
    steps = [f for of in groups.values() for f in of]
    checks = {name for name in functions if name not in ("check", "require", "main") and reached([name]) & {"check", "require"}}
    found = ["%s() checks something and is in no group of GROUPS" % name for name in sorted(checks - reached(steps))]
    found += ["main() calls %s() itself, outside of the groups" % name for name in sorted(names["main"] & checks - {"grown_up"})]
    found += ["%s() is in GROUPS more than once" % f for f in sorted(set(steps) - {"grown_up", "quiet_village"}) if steps.count(f) > 1]

    known = re.search(r'^groups="([^"]*)"', run_sh, re.M).group(1).split()
    if known != list(groups):
        found.append("run.sh knows the groups %r, smoke_test.py has %r" % (known, list(groups)))
    found += ["run.sh has a check for %s, which is no group" % g for g in re.findall(r"^[^#\n]*\bonly ([a-z]+);", run_sh, re.M) if g not in groups]

    jobs = re.split(r"^  (?=[\w-]+:$)", workflow, flags=re.M)
    for job in ("smoke", "smoke-sanitize"):
        text = next((j for j in jobs if j.startswith(job + ":\n")), "")
        plays = re.search(r"^        group: \[(.*)\]$", text, re.M)
        if not plays or sorted(plays.group(1).split(", ")) != sorted(groups):
            found.append("the job %s of the workflow doesn't play exactly the groups %r" % (job, list(groups)))
        if not re.search(r"run\.sh --group \$\{\{ matrix\.group \}\}$", text, re.M):
            found.append("the job %s doesn't hand its group to run.sh" % job)
    return found


def main():
    smoke, run_sh, workflow = (ROOT.joinpath(p).read_text(encoding="utf-8") for p in ("tests/smoke/smoke_test.py", "tests/smoke/run.sh", ".github/workflows/build-and-style.yml"))
    found = errors(smoke, run_sh, workflow)

    # it must notice what it is there for
    spoilt = {
        "a check left out": (smoke.replace(" worn_items,", "", 1), run_sh, workflow),
        "a new check in no group": (smoke + '\ndef new():\n    check(True, "new")\n', run_sh, workflow),
        "a group CI leaves out": (smoke, run_sh, workflow.replace(", pentagrams]", "]", 1)),
        "a group run.sh doesn't know": (smoke, run_sh.replace('groups="play ', 'groups="', 1), workflow),
        "a log check for no group": (smoke, run_sh + "\nif only nobody; then\n", workflow),
    }
    for what, files in spoilt.items():
        if files == (smoke, run_sh, workflow) or not set(errors(*files)) - set(found):
            found.append("this test doesn't notice %s" % what)
    for line in found:
        print("FAIL " + line)
    sys.exit(1 if found else 0)


if __name__ == "__main__":
    main()
