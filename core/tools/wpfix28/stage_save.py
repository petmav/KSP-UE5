"""WP-FIX-28: the upper stage of the stock training "Go For Orbit" alone in a 100 km orbit of Kerbin, written from the mirrored stock save.

    python -I stage_save.py <B_goForOrbit.sfs> <out folder>

Two saves:
  stage_stock.sfs  the parts as the game ships them. The engine (liquidEngine3.v2) has `rotation = 0,-0.91249942,0,0.7071069`: |q|^2 = 1.3327, the only
                   rotation of a part in the stock trainings that is not a unit quaternion.
  stage_unit.sfs   the same, every part's rotation divided by its length: what Unity's Transform.rotation setter makes of it in the game
                   (ProtoPartSnapshot.cs, Load: `partRef.transform.rotation = vesselRef.transform.rotation * rotation`).
Both must fly alike.
"""
import math
import os
import sys

STAGE_FIRST_OF_LOWER = 7   # the decoupler under the upper engine; it and what hangs from it stay on the ground


class Node:
    def __init__(self, name):
        self.name, self.values, self.nodes = name, [], []

    def get(self, key):
        return next(v for k, v in self.values if k == key)

    def set(self, key, value):
        for i, (k, _) in enumerate(self.values):
            if k == key:
                self.values[i] = (k, value)
                return
        self.values.append((key, value))

    def write(self, out, depth=0):
        tab = '\t' * depth
        out.append(f'{tab}{self.name}\n{tab}{{')
        out.extend(f'{tab}\t{k} = {v}' for k, v in self.values)
        for n in self.nodes:
            n.write(out, depth + 1)
        out.append(tab + '}')


def parse(text):
    root, stack, last = Node(''), [], None
    stack.append(root)
    for line in text.splitlines():
        s = line.split('//')[0].strip()
        if not s:
            continue
        if s == '{':
            n = Node(last)
            stack[-1].nodes.append(n)
            stack.append(n)
        elif s == '}':
            stack.pop()
        elif '=' in s:
            k, v = s.split('=', 1)
            stack[-1].values.append((k.strip(), v.strip()))
        else:
            last = s
    return root


def below(parts, first):
    """the indices of the part `first` and of everything that hangs from it"""
    gone = {first}
    for i, p in enumerate(parts):
        if i != first and int(p.get('parent')) in gone:
            gone.add(i)
    return gone


def upper_stage(root):
    game = root.nodes[0]
    game.nodes = [n for n in game.nodes if n.name != 'SCENARIO']   # no lesson
    state = next(n for n in game.nodes if n.name == 'FLIGHTSTATE')
    vessel = next(n for n in state.nodes if n.name == 'VESSEL')
    parts = [n for n in vessel.nodes if n.name == 'PART']
    gone = below(parts, STAGE_FIRST_OF_LOWER)
    index = {}
    for i in range(len(parts)):
        if i not in gone:
            index[i] = len(index)

    def link(i):
        return index.get(int(i), -1)

    for i, p in enumerate(parts):
        if i in gone:
            continue
        values = []
        for k, v in p.values:
            if k == 'parent':
                v = str(link(v))
            elif k == 'sym':
                v = str(link(v))
            elif k in ('attN', 'srfN'):
                f = v.split(',')
                f[1] = ' ' + str(link(f[1]))
                v = ','.join(f)
            values.append((k, v))
        p.values = values
    vessel.nodes = [n for n in vessel.nodes if n.name != 'PART' or parts.index(n) not in gone]
    for k, v in (('sit', 'ORBITING'), ('landed', 'False'), ('landedAt', ''), ('splashed', 'False'), ('stg', '3'), ('lat', '0'), ('lon', '0'),
                 ('alt', '100000'), ('hgt', '-1'), ('nrm', '0,1,0')):
        vessel.set(k, v)
    orbit = next(n for n in vessel.nodes if n.name == 'ORBIT')
    for k, v in (('SMA', '700000'), ('ECC', '0'), ('INC', '0'), ('LPE', '0'), ('LAN', '0'), ('MNA', '0'), ('EPH', state.get('UT')), ('REF', '1')):
        orbit.set(k, v)
    return [p for i, p in enumerate(parts) if i not in gone]


def length(rotation):
    return math.sqrt(sum(float(x) ** 2 for x in rotation.split(',')))


def main():
    source, folder = sys.argv[1], sys.argv[2]
    with open(source, encoding='utf-8-sig') as f:
        text = f.read()
    os.makedirs(folder, exist_ok=True)
    for name in ('stage_stock', 'stage_unit'):
        root = parse(text)
        parts = upper_stage(root)
        odd = [(p.get('name'), length(p.get('rotation'))) for p in parts if abs(length(p.get('rotation')) - 1.0) > 1e-3]
        assert [n for n, _ in odd] == ['liquidEngine3.v2'], odd
        if name == 'stage_unit':
            for p in parts:
                q = [float(x) for x in p.get('rotation').split(',')]
                n = math.sqrt(sum(x * x for x in q))
                p.set('rotation', ','.join('%.9g' % (x / n) for x in q))
        out = []
        for n in root.nodes:
            n.write(out)
        with open(os.path.join(folder, name + '.sfs'), 'w', encoding='utf-8', newline='\n') as f:
            f.write('\n'.join(out) + '\n')
        print(name, len(parts), 'parts;', 'largest |q| = %.6f' % max(length(p.get('rotation')) for p in parts))


if __name__ == '__main__':
    main()
