# Convert SingleStepTests 8088 v1 JSON into a compact text format for tests/test_i8086.cpp
import gzip, json, os, sys
src, dst, per = sys.argv[1], sys.argv[2], int(sys.argv[3])
meta = json.load(open(os.path.join(src, 'metadata.json')))['opcodes']
REGS = ['ax','bx','cx','dx','cs','ss','ds','es','sp','bp','si','di','ip','flags']
out = open(dst, 'w')
n = 0
for fn in sorted(os.listdir(src)):
    if not fn.endswith('.json.gz'): continue
    key = fn[:-8]
    parts = key.split('.')
    m = meta.get(parts[0], {})
    if len(parts) > 1 and 'reg' in m: m = m['reg'].get(parts[1], m)
    st = m.get('status', 'normal')
    if st in ('undefined', 'fpu', 'prefix'): continue
    mask = m.get('flags-mask', 0xffff)
    tests = json.load(gzip.open(os.path.join(src, fn)))
    for t in tests[:per]:
        ini, fin = t['initial'], t['final']
        fr = dict(ini['regs']); fr.update(fin['regs'])
        # memory: final ram only lists changed bytes; also check untouched initial bytes
        fram = {a: v for a, v in ini['ram']}
        fram.update({a: v for a, v in fin['ram']})
        out.write('T %s %s %d\n' % (key, t['name'].replace(' ', '_'), mask))
        out.write('I ' + ' '.join(str(ini['regs'][r]) for r in REGS) + '\n')
        out.write('M ' + ' '.join('%d:%d' % (a, v) for a, v in ini['ram']) + '\n')
        out.write('F ' + ' '.join(str(fr[r]) for r in REGS) + '\n')
        out.write('N ' + ' '.join('%d:%d' % (a, v) for a, v in sorted(fram.items())) + '\n')
        n += 1
print(n, 'tests')
