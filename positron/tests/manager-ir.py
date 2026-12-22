#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Check direct calls in the compiled ARM64 UID hook before ThinLTO."""
import re
import sys

ir = sys.stdin.read()
if not re.search(r'^target triple = "aarch64', ir, re.M):
    sys.exit("Expected ARM64 bitcode")
match = re.search(r'^define [^\n]*@ksu_handle_setresuid\(.*?^}', ir, re.M | re.S)
if not match:
    sys.exit("Missing UID hook definition")

# On this pinned 5.4 revision the manager branch installs a descriptor.
# An independent allowlist path can still contain disable_seccomp(). A
# whole-object grep cannot tell whether these calls share an execution path.
blocks = {}
name = None
for line in match[0].splitlines()[1:-1]:
    label = re.match(r'^([\w.$-]+):', line)
    if label:
        name = label.group(1)
    elif line.strip() and not line.lstrip().startswith(';'):
        blocks.setdefault(name, []).append(line.strip())
if not blocks:
    sys.exit("No blocks in UID hook")
pending = [(next(iter(blocks)), False, False)]
seen = set()
manager_returns = 0
while pending:
    state = pending.pop()
    if state in seen:
        continue
    seen.add(state)
    name, manager, changed = state
    body = '\n'.join(blocks[name])
    manager |= '@ksu_install_fd(' in body
    changed |= bool(re.search(r'@(disable_seccomp|ksu_seccomp_allow_cache)\(', body))
    if manager and changed:
        sys.exit("Manager path mutates seccomp")
    term = blocks[name][-1]
    if term.startswith('ret '):
        manager_returns += int(manager)
    elif term.startswith('br '):
        edges = re.findall(r'label %([\w.$-]+)', term)
        if not edges:
            sys.exit("No branch targets found")
        pending.extend((edge, manager, changed) for edge in edges)
    elif term != 'unreachable':
        sys.exit("Unexpected UID hook terminator: " + term)
if not manager_returns:
    sys.exit("No returning path through Manager descriptor installation")
print("PASS ARM64 UID hook has a Manager path and no filter mutation on that path")
