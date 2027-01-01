#!/usr/bin/env python3
"""Finds float loads and stores at addresses that are not a multiple of four.

usage: checkfloats.py OBJDUMP PROGRAM
       checkfloats.py --notes BUILD_FOLDER

The PS3's processor ends the thread at such an access; an emulator does not
notice. GCC creates them for the fields of packed structures on the stack and for
values copied with memcpy(). The check follows the registers that hold addresses
on the stack through every function of the finished program, so it reports only
what is certain. Unaligned pointers are found by the build with
PS3_CHECK_ALIGNMENT instead.

With --notes, every file of the build is compiled again (a minute) and the
compiler says which alignment it assumes. This finds all places where it does not
know that the address is a multiple of four. Most of them are harmless, because
the structures lie well in memory: each has to be looked at.

Files with real ones have to be compiled with -mstrict-align (cmake/Ps3Port.cmake).
"""
import concurrent.futures
import json
import os
import re
import shlex
import subprocess
import sys

LINE = re.compile(r'^\s*([0-9a-f]+):\s+(\S+)\s*(.*)$')
HEAD = re.compile(r'^[0-9a-f]+ <(.+)>:$')
MEMORY = re.compile(r'^(-?\d+)\((r\d+)\)$')
FLOATS = {'lfs', 'lfd', 'stfs', 'stfd', 'lfsu', 'stfsu', 'lfdu', 'stfdu'}
INDEXED = {'lfsx', 'lfdx', 'stfsx', 'stfdx', 'lfsux', 'stfsux'}
CALLS = {'bl', 'bctrl', 'blrl', 'bcl'}


def step(state, name, args, note=None):
    """Applies one instruction to "state": register -> (on the stack, address % 4)."""
    a = [x.strip() for x in re.sub(r'<.*', '', args).split(',')]
    memory = MEMORY.match(a[1]) if len(a) > 1 else None
    if name in FLOATS:
        if memory:
            base = state.get(memory[2])
            if (int(memory[1]) + (base[1] if base else 0)) % 4 and note is not None:
                note.append(name)
            if name.endswith('u') and base:
                state[memory[2]] = (base[0], (base[1] + int(memory[1])) % 4)
        return
    if name in INDEXED:
        b, c = state.get(a[1]), state.get(a[2])
        if b and c and (b[1] + c[1]) % 4 and note is not None:
            note.append(name)
        return
    if name in CALLS:
        for r in [r for r in state if r != 'r1' and int(r[1:]) < 14]:
            del state[r]
        return
    if not re.match(r'^r\d+$', a[0]) or name.startswith(('st', 'cmp', 'tw', 'td', 'mt', 'dcb', 'b')):
        # A store with update moves its base.
        if memory and name.startswith('st') and name.endswith('u') and memory[2] in state and memory[2] != 'r1':
            base = state[memory[2]]
            state[memory[2]] = (base[0], (base[1] + int(memory[1])) % 4)
        return
    if a[0] == 'r1':
        return
    new = None
    if name == 'addi' and len(a) == 3 and a[1] in state:
        new = (state[a[1]][0], (state[a[1]][1] + int(a[2])) % 4)
    elif name in ('mr', 'mr.') and a[1] in state:
        new = state[a[1]]
    elif name == 'li' and re.match(r'^-?\d+$', a[1]):
        new = (False, int(a[1]) % 4)
    elif name == 'sldi' and len(a) == 3 and int(a[2]) >= 2:
        new = (False, 0)
    elif name == 'add' and a[1] in state and a[2] in state:
        b, c = state[a[1]], state[a[2]]
        new = (b[0] or c[0], (b[1] + c[1]) % 4)
    if new is None:
        state.pop(a[0], None)
    else:
        state[a[0]] = new


def check(code):
    """The unaligned float accesses of one function: [(address, instruction)]."""
    index = {c[0]: i for i, c in enumerate(code)}
    leaders, target_of = {0}, {}
    for i, (_, name, args) in enumerate(code):
        if name.startswith('b') and name not in CALLS:
            t = re.search(r'([0-9a-f]+) <', args)
            if t and int(t[1], 16) in index:
                target_of[i] = index[int(t[1], 16)]
                leaders.add(target_of[i])
            leaders.add(i + 1)
    order = sorted(x for x in leaders if x < len(code))
    end_of = {b: order[k + 1] if k + 1 < len(order) else len(code) for k, b in enumerate(order)}
    states, work = {0: {'r1': (True, 0)}}, [0]
    while work:
        block = work.pop()
        state = dict(states[block])
        last = end_of[block] - 1
        for i in range(block, last + 1):
            step(state, code[i][1], code[i][2])
        after = [target_of[last]] if last in target_of else []
        if code[last][1] not in ('b', 'blr', 'bctr') and last + 1 < len(code):
            after.append(last + 1)
        for n in after:
            merged = {r: v for r, v in states[n].items() if state.get(r) == v} if n in states else dict(state)
            if merged != states.get(n):
                states[n] = merged
                work.append(n)
    found = []
    for block in order:
        state = dict(states.get(block, {'r1': (True, 0)}))  # without a state: reached through a jump table
        for i in range(block, end_of[block]):
            note = []
            step(state, code[i][1], code[i][2], note)
            if note:
                found.append((code[i][0], '%s %s' % (code[i][1], code[i][2])))
    return found


def notes(command):
    """Float accesses of one file whose alignment the compiler does not know."""
    arguments = shlex.split(command['command'])
    drop = arguments.index('-o')
    arguments = [a for a in arguments[:drop] + arguments[drop + 2:] if a != '-c']
    result = subprocess.run(arguments + ['-S', '-dP', '-w', '-o', '-'], cwd=command['directory'],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        return ['%s: %s' % (command['file'], result.stderr.decode('latin-1')[:200])]
    found, comment, function = [], [], ''
    for line in result.stdout.decode('latin-1').splitlines():
        if line.startswith(' #'):
            comment = [line] if line.startswith(' #(') else comment + [line]
            continue
        label = re.match(r'^\.L\.(\S+):', line)
        if label:
            function = label[1]
        if re.match(r'^\s+(lfs|lfd|stfs|stfd)[ux]*\s', line):
            text = ' '.join(c[2:].strip() for c in comment)
            # Like "[12 p_2->f+0 S4 A8]". Saved registers of the caller have no expression.
            place = re.search(r'\[(\d+ [^\n]*? A(?:8|16))\]', text)
            if place and not re.match(r'^\d+  S8 A8$', place[1]):
                source = re.search(r'\) "([^"]+)":(\d+)', text)
                found.append('%s:%s: %s in %s: %s' % (source[1] if source else command['file'],
                             source[2] if source else '?', line.split('#')[0].strip(), function, place[1]))
        comment = []
    return found


def all_notes(folder):
    with open(os.path.join(folder, 'compile_commands.json')) as file:
        commands = [c for c in json.load(file)
                    if 'ppu-' in shlex.split(c['command'])[0] and c['file'].endswith(('.c', '.cpp'))]
    count = 0
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        for found in pool.map(notes, commands):
            count += len(found)
            for line in found:
                print(line)
    print('%d files, %d float accesses of unknown alignment' % (len(commands), count))
    return 0


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    if sys.argv[1] == '--notes':
        return all_notes(sys.argv[2])
    listing = subprocess.run([sys.argv[1], '-d', '--no-show-raw-insn', sys.argv[2]], check=True,
                             stdout=subprocess.PIPE).stdout.decode('latin-1')
    functions = []
    for line in listing.splitlines():
        m = HEAD.match(line)
        if m:
            functions.append((m[1], []))
            continue
        m = LINE.match(line)
        if m and functions:
            functions[-1][1].append((int(m[1], 16), m[2].rstrip('+-'), m[3]))
    total = bad = 0
    for name, code in functions:
        floats = sum(1 for c in code if c[1] in FLOATS or c[1] in INDEXED)
        total += floats
        for address, instruction in check(code) if floats else []:
            bad += 1
            print('unaligned float access: %x %s in %s' % (address, instruction, name))
    print('%d float accesses, %d of them unaligned' % (total, bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
