#!/usr/bin/env python3
"""Names the functions in the output of "!leaks" (ps3/base/ps3_leaks.c).

  tools/ps3/leaks.py LOG [ELF]        default: build-leaks/thief-runner
"""
import os
import re
import subprocess
import sys

root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
elf = sys.argv[2] if len(sys.argv) > 2 else os.path.join(root, "build-leaks", "thief-runner")
tool = os.path.join(os.environ.get("PS3DEV", os.path.expanduser("~/ps3dev")), "ppu/bin/ppu-addr2line")
lines = [line.rstrip() for line in open(sys.argv[1], errors="replace") if "[leaks]" in line]

pcs = sorted({pc for line in lines if ":" in line for pc in re.findall(r" ([0-9a-f]{5,8})\b", line.split("):")[-1])})
names = {}
if pcs:
    # a return address: the call is the instruction before it
    out = subprocess.run([tool, "-Cfe", elf] + ["%x" % (int(pc, 16) - 4) for pc in pcs],
                         capture_output=True, text=True).stdout.splitlines()
    for i, pc in enumerate(pcs):
        name, place = out[2 * i], os.path.basename(out[2 * i + 1])
        names[pc] = "%s (%s)" % (re.sub(r"\(.*", "", name), place)
for line in lines:
    head, _, calls = line.partition("):")
    if not calls:
        print(line)
        continue
    print(head + ")")
    for pc in calls.split():
        print("      " + names.get(pc, pc))
