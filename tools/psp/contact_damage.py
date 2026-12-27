"""Contact damage of the original enemies: writes include/contact_damage.hpp's table.

python tools/psp/contact_damage.py <hollow_knight_Data> [--check]

For every HealthManager object of the levels: DamageHero.damageDealt on the object itself and on its children.
Needs UnityPy. --check compares with the committed table instead of printing it.
"""
import collections
import multiprocessing
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))


def base(name):
    return re.sub(r'(\s*\(\d+\)|\s\d+)+$', '', name)


def level(path):
    import UnityPy
    file = next(iter(UnityPy.load(str(path)).files.values()))
    scripts, healthy, damage, parents, transform = {}, set(), {}, {}, {}
    for item in file.objects.values():
        if item.type.name in ('Transform', 'RectTransform'):
            node = item.read_typetree()
            owner = node['m_GameObject']['m_PathID']
            parents[item.path_id] = owner, node['m_Father']['m_PathID']
            transform[owner] = item.path_id
        if item.type.name != 'MonoBehaviour':
            continue
        raw = item.get_raw_data()
        owner, = struct.unpack_from('<q', raw, 4)
        script = struct.unpack_from('<iq', raw, 16)
        if script not in scripts:
            scripts[script] = item.read(check_read=False).m_Script.read().m_ClassName
        if scripts[script] == 'HealthManager':
            healthy.add(owner)
        elif scripts[script] == 'DamageHero' and raw[12]:
            at = 32 + struct.unpack_from('<i', raw, 28)[0]
            damage[owner], = struct.unpack_from('<i', raw, at + -at % 4)
    name = lambda owner: file.objects[owner].read_typetree()['m_Name']
    rows = [(base(name(owner)), None, damage.get(owner, 0)) for owner in healthy]
    for owner, amount in damage.items():
        up = parents.get(transform.get(owner), (0, 0))[1]
        while up:
            above, up = parents[up]
            if above in healthy:
                rows.append((base(name(above)), name(owner), amount))
                break
    return rows


def table(levels):
    own, children = {}, collections.defaultdict(dict)
    with multiprocessing.Pool(4) as pool:
        for rows in pool.imap_unordered(level, levels, 4):
            for enemy, child, amount in rows:
                values, key = (own, enemy) if child is None else (children[enemy], child)
                if values.setdefault(key, amount) != amount:
                    raise ValueError(f'two amounts for {enemy} {child}')
    return [f'{enemy}={own[enemy]}' + ''.join(f'|{child}={amount}' for child, amount in sorted(children[enemy].items()))
            for enemy in sorted(own)]


def main():
    from export_room_sources import scene_levels
    rows = [f'    "{row}\\n"' for row in table([p for p in scene_levels(Path(sys.argv[1])).values() if p.exists()])]
    if '--check' not in sys.argv:
        print('\n'.join(rows))
        return 0
    header = (Path(__file__).resolve().parents[2] / 'include/contact_damage.hpp').read_text()
    same = '\n'.join(rows) in header
    print('contact damage table', 'matches' if same else 'DIFFERS')
    return 0 if same else 1


if __name__ == '__main__':
    raise SystemExit(main())
