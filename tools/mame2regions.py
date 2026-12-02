#!/usr/bin/env python3
"""Turn a MAME ROM_START block into Pseudo Scaler 86 RegionSpec C++.
usage: mame2regions.py driver.cpp setname [funcname]"""
import re, sys
drv, setname = sys.argv[1], sys.argv[2]
fn = sys.argv[3] if len(sys.argv) > 3 else setname + '_regions'
src = open(drv).read()
# expand ROM macros defined in the driver (#define NAME(args) ROM_... lines)
macros = {}
for m in re.finditer(r'#define\s+(\w+)\(([^)]*)\)\s*\\\n((?:.*\\\n)*.*)', src):
    body_ = m.group(3).replace('\\\n', '\n')
    if 'ROM_' in body_:
        macros[m.group(1)] = ([a.strip() for a in m.group(2).split(',')], body_)
body = re.search(r'ROM_START\(\s*%s\s*\)(.*?)ROM_END' % re.escape(setname), src, re.S).group(1)
def split_args(s):
    out, depth, cur = [], 0, ''
    for ch in s:
        if ch == ',' and depth == 0: out.append(cur.strip()); cur = ''; continue
        if ch == '(': depth += 1
        if ch == ')': depth -= 1
        cur += ch
    out.append(cur.strip())
    return out
lines = []
for line in body.split('\n'):
    m = re.match(r'\s*(\w+)\((.*)\)\s*(//.*)?$', line)
    if m and m.group(1) in macros:
        params, mb = macros[m.group(1)]
        args = split_args(m.group(2))
        for pnm, a in zip(params, args):
            mb = re.sub(r'\b%s\b' % pnm, a, mb)
        lines += mb.split('\n')
    else:
        lines.append(line)
body = '\n'.join(lines)
regions = []
for line in body.split('\n'):
    line = line.split('//')[0].strip()
    m = re.match(r'ROM_REGION(16_BE|16_LE|32_BE|32_LE)?\(\s*(0x[0-9a-fA-F]+|\d+)\s*(\*\s*\d+)?\s*,\s*"([^"]+)"\s*,\s*([^)]*)\)', line)
    if m:
        size = eval(m.group(2) + (m.group(3) or ''))
        flags = m.group(5)
        fill = '0xff' if 'ERASEFF' in flags else '0x00'
        regions.append([m.group(4), size, [], fill])
        continue
    m = re.match(r'(ROM_LOAD\w*|ROMX_LOAD)\(\s*"?([^",]+)"?\s*,\s*([^,]+?)\s*,\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(BAD_DUMP\s*)?CRC\(([0-9a-f]{8})\)(.*)', line)
    if m:
        kind, name, off, size, crc, rest = m.group(1), m.group(2).strip(), eval(m.group(3)), int(m.group(4), 0), m.group(6), m.group(7)
        t = {'ROM_LOAD': 'Bytes', 'ROM_LOAD16_BYTE': 'Even16', 'ROM_LOAD16_WORD_SWAP': 'WordSwap16', 'ROM_LOAD32_BYTE': 'Byte32',
             'ROM_LOAD16_WORD': 'Bytes', 'ROM_LOAD32_WORD': 'Word32', 'ROM_LOAD32_WORD_SWAP': 'Word32Swap', 'ROMX_LOAD': 'Bytes', 'ROM_LOAD64_BYTE': 'Skip8', 'ROM_LOAD64_WORD': 'Word64'}.get(kind, '?' + kind)
        if kind == 'ROMX_LOAD' and 'ROM_SKIP(7)' in rest: t = 'Skip8'
        regions[-1][2].append((name, crc, size, off, t, 0))
        continue
    m = re.match(r'ROM_RELOAD\(\s*([^,]+),\s*([^)]+)\)', line)
    if m:
        prev = [x for x in regions[-1][2] if x[4] != 'Continue'][-1]
        regions[-1][2].append((prev[0], prev[1], eval(m.group(2)), eval(m.group(1)), prev[4], 0))
        continue
    m = re.match(r'ROM_CONTINUE\(\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(0x[0-9a-fA-F]+|\d+)\s*\)', line)
    if m:
        prev = regions[-1][2][-1]
        done = sum(x[2] for x in regions[-1][2] if x[0] == prev[0])
        regions[-1][2].append((prev[0], prev[1], int(m.group(2), 0), int(m.group(1), 0), 'Continue', done))
print('static std::vector<RegionSpec> %s()\n{\n    return {' % fn)
for name, size, loads, fill in regions:
    print('        {"%s", 0x%x, {' % (name, size))
    for (n, crc, sz, off, t, foff) in loads:
        extra = ', 0x%x' % foff if t == 'Continue' else ''
        print('            {"%s", 0x%s, 0x%x, 0x%x, L::%s%s},' % (n, crc, sz, off, t, extra))
    print('        }, %s},' % fill)
print('    };\n}')
