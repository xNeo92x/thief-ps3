#!/usr/bin/env python3
"""Makes ps3/engine/disk_tables.c, the field tables for h/diskorder.h.

The engine reads and writes whole structures. On the PS3 the bytes of their
numbers have to be reversed, so every such structure needs a table of its
fields. The code only mentions the table (DiskOrder, DISK_ORDER); this script
looks for the tables the object files of build-ps3 want, asks the compiler for
the layout of the types (debug information, read with gdb) and writes them.

  tools/ps3/disktables.py          write the file
  tools/ps3/disktables.py --check  only compare it, exit code 1 if it is old

Run it when the linker misses "sDiskTableOf<...>::table" or "DiskTable_...",
or when the program stops with "disk table of ...". It needs the host's gdb
with support for powerpc:common64.
"""
import concurrent.futures
import glob
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.path.join(ROOT, 'build-ps3')
OUTPUT = os.path.join(ROOT, 'ps3', 'engine', 'disk_tables.c')
PS3DEV = os.environ.get('PS3DEV', os.path.expanduser('~/ps3dev'))
NM = os.path.join(PS3DEV, 'ppu', 'bin', 'ppu-nm')
JOBS = max(1, (os.cpu_count() or 4) - 2)

# These hold pointers, which are written to a savegame like the rest of the
# structure, but set again after loading (or the property is never saved).
POINTERS = [
    'sAIFrustrated', 'sAIQueuedSound', 'sFaceNames', 'sFaceState', 'sGroundLocoData',
    'sMeshTexRemap', 'sNetPlayer', 'sOpsParticleGroup',
]

# ---------------------------------------------------------------- inside gdb

GDB_SCRIPT = r'''
import gdb, json, os

KIND = {2: 'kDisk16', 4: 'kDisk32', 8: 'kDisk64'}
SCALAR = (gdb.TYPE_CODE_INT, gdb.TYPE_CODE_FLT, gdb.TYPE_CODE_BOOL,
          gdb.TYPE_CODE_ENUM, gdb.TYPE_CODE_CHAR)

class Problem(Exception):
    pass

pointers_allowed = False

def walk(t, offset, out, path):
    t = t.strip_typedefs().unqualified()
    if t.code in SCALAR:
        if t.sizeof != 1:
            out.append((offset, KIND[t.sizeof], 1, 0))
    elif t.code == gdb.TYPE_CODE_ARRAY:
        low, high = t.range()
        element = t.target()
        for i in range(high - low + 1):
            walk(element, offset + i * element.sizeof, out, '%s[%d]' % (path, i))
    elif t.code == gdb.TYPE_CODE_STRUCT:
        if not t.fields() and t.sizeof > 1:
            raise Problem('%s: the type is not complete' % path)
        for f in t.fields():
            if not hasattr(f, 'bitpos'):
                continue                       # static member
            name = '%s.%s' % (path, f.name)
            if f.name and f.name.startswith('_vptr'):
                raise Problem('%s: has virtual functions' % path)
            if f.bitsize:
                out.append((offset + f.bitpos // 8, 'kDiskBits', f.bitsize, f.bitpos % 8))
            else:
                walk(f.type, offset + f.bitpos // 8, out, name)
    elif t.code == gdb.TYPE_CODE_UNION:
        results = []
        for f in t.fields():
            if not hasattr(f, 'bitpos'):
                continue
            part = []
            walk(f.type, offset + f.bitpos // 8, part, '%s.%s' % (path, f.name))
            results.append((part, f))
        if not results:
            return
        # The members have to agree about every byte they share.
        best = max(results, key=lambda r: sum(e[2] for e in r[0]))[0]
        for part, f in results:
            size = f.type.strip_typedefs().sizeof
            want = [e for e in best if e[0] - offset < size]
            if part != want:
                raise Problem('%s: the members of the union differ' % path)
        out.extend(best)
    elif t.code == gdb.TYPE_CODE_PTR and pointers_allowed:
        pass
    else:
        raise Problem('%s: a %s has no meaning in a file' % (path, t))

result = {}
for job in json.load(open(os.environ['DISKTABLES_JOBS'])):
    gdb.execute('file ' + job['object'])
    for symbol, name, template in job['types']:
        try:
            if template:
                t = gdb.lookup_type(name).template_argument(0)
            else:
                try:
                    t = gdb.lookup_type(name)
                except gdb.error:
                    t = gdb.lookup_type('struct ' + name)
            fields = []
            pointers_allowed = str(t).replace('struct ', '') in job['pointers']
            walk(t, 0, fields, str(t))
            result[symbol] = {'size': t.strip_typedefs().sizeof, 'fields': fields,
                              'name': str(t).replace('struct ', '').replace('class ', '')}
        except (Problem, gdb.error, RuntimeError, KeyError) as e:
            result[symbol] = {'error': str(e)}
json.dump(result, open(os.environ['DISKTABLES_RESULT'], 'w'))
'''

# ---------------------------------------------------------------- outside


def wanted_symbols():
    """symbol -> set of the objects that need it"""
    objects = []
    for folder, _, files in os.walk(BUILD):
        if '/disk_tables' in folder:
            continue
        objects += [os.path.join(folder, f) for f in files
                    if f.endswith('.obj') and not f.startswith('disk_tables')]
    symbols = {}

    def run(part):
        return subprocess.run([NM, '-A', '-u'] + part, capture_output=True, text=True).stdout

    parts = [objects[i::JOBS] for i in range(JOBS)]
    with concurrent.futures.ThreadPoolExecutor(JOBS) as pool:
        for text in pool.map(run, [p for p in parts if p]):
            for line in text.splitlines():
                where, _, symbol = line.rpartition(' ')
                if re.match(r'_ZN12sDiskTableOfI.*E5tableE$|DiskTable_\w+$', symbol):
                    symbols.setdefault(symbol, set()).add(re.sub(r':\s*[Uvw]?\s*$', '', where))
    return symbols


def choose_objects(symbols):
    """a small set of objects that together need all symbols"""
    missing = set(symbols)
    by_object = {}
    for symbol, objects in symbols.items():
        for o in objects:
            by_object.setdefault(o, set()).add(symbol)
    chosen = {}
    while missing:
        best = max(sorted(by_object), key=lambda o: len(by_object[o] & missing))
        chosen[best] = by_object[best] & missing
        missing -= chosen[best]
    return chosen


def compile_with_types(obj, folder, commands):
    source = commands[os.path.realpath(obj)]
    words = shlex.split(source['command'])
    target = os.path.join(folder, re.sub(r'\W', '_', os.path.relpath(obj, BUILD)) + '.o')
    skip = {'-o', '-MF', '-MT', '-MQ'}
    result = []
    i = 0
    while i < len(words):
        if words[i] in skip:
            i += 2
            continue
        if not re.match(r'-(O\w*|g\d?|MD|MMD)$', words[i]):
            result.append(words[i])
        i += 1
    result += ['-O0', '-g', '-fno-eliminate-unused-debug-types', '-w', '-o', target]
    done = subprocess.run(result, cwd=source['directory'], capture_output=True, text=True)
    if done.returncode:
        sys.exit('%s\n%s' % (obj, done.stderr[-3000:]))
    return target


def read_types(jobs, folder, number):
    job_file = os.path.join(folder, 'jobs%d.json' % number)
    result_file = os.path.join(folder, 'result%d.json' % number)
    script = os.path.join(folder, 'walk.py')
    with open(job_file, 'w') as f:
        json.dump(jobs, f)
    env = dict(os.environ, DISKTABLES_JOBS=job_file, DISKTABLES_RESULT=result_file)
    done = subprocess.run(['gdb', '-nx', '-batch', '-ex', 'set debuginfod enabled off',
                           '-ex', 'set confirm off', '-x', script],
                          env=env, cwd=folder, capture_output=True, text=True)
    if not os.path.exists(result_file):
        sys.exit('gdb failed:\n' + done.stdout[-2000:] + done.stderr[-2000:])
    with open(result_file) as f:
        return json.load(f)


def merge(fields):
    """neighbours of the same kind become one entry"""
    width = {'kDisk16': 2, 'kDisk32': 4, 'kDisk64': 8}
    result = []
    for offset, kind, count, bit in fields:
        if result and kind != 'kDiskBits':
            last = result[-1]
            if last[1] == kind and last[0] + last[2] * width[kind] == offset and last[2] + count < 65536:
                last[2] += count
                continue
        result.append([offset, kind, count, bit])
    return result


def main():
    check = '--check' in sys.argv[1:]
    with open(os.path.join(BUILD, 'compile_commands.json')) as f:
        commands = {os.path.realpath(os.path.join(c['directory'], c['output'])): c for c in json.load(f)}
    symbols = wanted_symbols()
    if not symbols:
        sys.exit('no object files in ' + BUILD)
    names = subprocess.run(['c++filt'], input='\n'.join(sorted(symbols)), capture_output=True,
                           text=True).stdout.splitlines()
    demangled = dict(zip(sorted(symbols), names))
    for symbol, objects in symbols.items():
        if '_GLOBAL__N_' in symbol and len(objects) > 1:
            sys.exit('%s: several files have such a type of their own' % demangled[symbol])
    chosen = choose_objects(symbols)
    print('%d tables, %d source files' % (len(symbols), len(chosen)), flush=True)

    tables = {}
    with tempfile.TemporaryDirectory(prefix='disktables-') as folder:
        with open(os.path.join(folder, 'walk.py'), 'w') as f:
            f.write(GDB_SCRIPT)
        with concurrent.futures.ThreadPoolExecutor(JOBS) as pool:
            objects = list(chosen)
            compiled = list(pool.map(lambda o: compile_with_types(o, folder, commands), objects))
            jobs = []
            for o, target in zip(objects, compiled):
                types = []
                for symbol in sorted(chosen[o]):
                    if symbol.startswith('DiskTable_'):
                        types.append((symbol, symbol[len('DiskTable_'):], False))
                    else:
                        types.append((symbol, re.sub(r'::table$', '', demangled[symbol]), True))
                jobs.append({'object': target, 'types': types, 'pointers': POINTERS})
            count = min(JOBS, len(jobs))
            for part in pool.map(lambda n: read_types(jobs[n::count], folder, n), range(count)):
                tables.update(part)

    errors = ['%s\n    %s' % (demangled[s], t['error']) for s, t in sorted(tables.items()) if 'error' in t]
    if errors:
        print('\n'.join(errors))
        sys.exit('%d types cannot be described; they need a function DiskOrderFields' % len(errors))

    lines = ['// Made by tools/ps3/disktables.py from the types of the engine. Do not edit.',
             '//',
             '// The fields of the structures in the data files that have to be converted on',
             '// a big-endian machine, see h/diskorder.h.',
             '#include <diskorder.h>',
             '',
             '#define TABLE(number, symbol, name, size, count, fields) \\',
             '   extern const sDiskTable table##number __asm__(symbol); \\',
             '   const sDiskTable table##number = {size, count, fields, name}',
             '']
    order = sorted(tables, key=lambda s: (tables[s]['name'].lower(), s))
    for number, symbol in enumerate(order):
        table = tables[symbol]
        fields = merge(table['fields'])
        if fields:
            entries = ['{%d, %d, %s, %d}' % (o, c, k, b) for o, k, c, b in fields]
            text = ''
            rows = []
            for entry in entries:
                if len(text) + len(entry) > 100:
                    rows.append(text)
                    text = ''
                text += entry + ', '
            rows.append(text)
            lines.append('static const sDiskField fields%d[] = {' % number)
            lines += ['   ' + row.rstrip() for row in rows]
            lines.append('};')
        lines.append('TABLE(%d, "%s", "%s", %d, %d, %s);' % (
            number, symbol, table['name'], table['size'], len(fields),
            'fields%d' % number if fields else '0'))
    text = '\n'.join(lines) + '\n'
    old = open(OUTPUT).read() if os.path.exists(OUTPUT) else ''
    if check:
        print('up to date' if text == old else 'out of date')
        sys.exit(text != old)
    if text != old:
        with open(OUTPUT, 'w') as f:
            f.write(text)
    print('wrote' if text != old else 'unchanged:', os.path.relpath(OUTPUT, ROOT))


if __name__ == '__main__':
    main()
