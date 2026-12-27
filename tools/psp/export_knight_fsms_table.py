"""Pack the Knight FSMs the game runs into one HRF1 table (romfs knight-fsms.bin).

Source: the Knight prefab export of tools/export_knight_fsms.py (_private/knight-fsms/), read like a room by
tools/psp/export_room_fsms.py (templates resolved). Only the FSMs the game drives are packed, to keep PSP-1000
memory small; each one moves from native code to its original FSM as it is wired up (docs/tasks/charms-vs-original.md).

    python -I tools/psp/export_knight_fsms_table.py [--source _private/knight-fsms] [--out <romfs>/knight-fsms.bin]
"""
import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from compile_fsm_table import Table  # noqa: E402
import export_room_fsms as erf  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
# (object, FSM name): Baldur Shell, Thorns of Agony, Fury of the Fallen (its Multiplier goes into the five nail
# slashes' damages_enemy FSMs, which the game reads the nail damage from).
SLASHES = ('Slash', 'AltSlash', 'UpSlash', 'DownSlash', 'WallSlash')
RUN = [('Blocker Shield', 'Control'), ('Charm Effects', 'Thorn Counter'), ('Charm Effects', 'Fury'),
       ('Charm Effects', 'Spawn Grimmchild'), ('Grimmchild', 'Control'), ('Grimmchild', 'Charm Unequip'),
       ('Dung', 'Control'),
       ('Charm Effects', 'Hatchling Spawn'), ('Fireball', 'Fireball Control'), ('Fireball', 'damages_enemy'),
       ('Fireball2 Spiral', 'Fireball Control'), ('Fireball2 Spiral', 'damages_enemy'),
       ('Knight', 'Spell Control')] +       [(name, 'damages_enemy') for name in SLASHES]


# Prefabs a Knight FSM takes from the global pool: stored parked (flag 128, root inactive), as the room exporter does;
# RoomFsms::spawnPooledPrefab refuses a row without the flag.
POOLED = {7821, 7784}
PROJECTILE_FSMS = {(7784, 'Control'), (7428, 'Attack')}


def table(source):
    found, missing = erf.room_fsms(source, 'resources.assets', source)
    if missing:
        raise SystemExit(f'{len(missing)} Knight FSM templates missing')
    picked = [x for x in found if (x[1], x[2]['fsm']) in RUN or (x[0], x[2]['fsm']) in PROJECTILE_FSMS]
    absent = PROJECTILE_FSMS - {(go, fsm['fsm']) for go, _, fsm, _ in picked}
    if absent:
        raise SystemExit(f'Knight projectile FSMs not found: {sorted(absent)}')
    names = {(x[1], x[2]['fsm']) for x in picked}
    if not set(RUN) <= names:
        raise SystemExit(f'Knight FSMs not found: {sorted(set(RUN) - names)}')
    t = Table()
    for _, _, fsm, _ in picked:
        t.add_fsm(fsm)
    owners = [go for go, _, _, _ in picked]
    return b'HRF1' + struct.pack(f'<I{len(owners)}I', len(owners), *owners) + t.pack(), picked


def objects(source, fsm_owners):
    """HRO2 rows of every GameObject in the Knight prefab export (name, parent, activeSelf, has FSM): FindChild /
    GetParent in the Knight FSMs walk them (Charm Effects / Fury finds Attacks/Slash and its damages_enemy FSMs). The
    hero is drawn natively, so no renderer, collider or position is exported."""
    import json
    import export_room_objects as ero
    files = {}
    for p in source.glob('resources.assets-*.json'):
        try:
            d = json.loads(p.read_text(encoding='utf-8'))
        except ValueError:
            continue
        if isinstance(d, dict):
            files[int(p.stem.rsplit('-', 1)[1])] = d
    gos = {pid: d for pid, d in files.items() if 'm_Name' in d and 'm_IsActive' in d}
    transform_of = {int(d['m_GameObject']['m_PathID']): d for d in files.values()
                    if 'm_Father' in d and isinstance(d.get('m_GameObject'), dict)}
    rows = []
    for pid, g in sorted(gos.items()):
        t = transform_of.get(pid)
        father = int(((t or {}).get('m_Father') or {}).get('m_PathID') or 0)
        parent = int(((files.get(father) or {}).get('m_GameObject') or {}).get('m_PathID') or 0)
        rows.append(dict(owner=pid, parent=parent, renderer=0, collider=0, x=0.0, y=0.0, angle=0.0,
                         flags=(1 if g.get('m_IsActive', True) else 0) | (2 if pid in fsm_owners else 0),
                         name=g['m_Name'], wave=0))
    parents = {r['owner']: r['parent'] for r in rows}
    for r in rows:
        root = r['owner']
        while root not in POOLED and parents.get(root):
            root = parents[root]
        if root in POOLED:
            r['flags'] |= 128
            if r['owner'] == root:
                r['flags'] &= ~1
    return ero.pack(rows)


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--source', type=Path, default=ROOT / '_private/knight-fsms')
    a.add_argument('--out', type=Path, default=ROOT / '_private/converted/hero/romfs/knight-fsms.bin')
    args = a.parse_args(argv)
    data, picked = table(args.source)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(data)
    objs = objects(args.source, {go for go, _, _, _ in picked})
    args.out.with_name('knight-objects.bin').write_bytes(objs)
    print(f'{args.out.with_name("knight-objects.bin")}: {struct.unpack_from("<I", objs, 4)[0]} objects, {len(objs)} B')
    print(f'{args.out}: {len(picked)} FSMs, {len(data)} B: ' + ', '.join(f'{o}/{f["fsm"]}' for _, o, f, _ in picked))
    return 0


if __name__ == '__main__':
    sys.exit(main())
