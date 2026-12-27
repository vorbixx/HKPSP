"""Add the HRJ1 section (kills written to the player data: killed<Name>, kills<Name>, newData<Name>) to installed
room-objects.bin files that lack it, read from the original levels only, without a room regen.

    python -I tools/psp/patch_room_journal.py --data <data dir> --out <dir> [--jobs 4] [room ...]

Only objects of the room's own level and of its additive boss levels are covered: an additive level's base is found by
matching object names and must match nearly all of its range. Pooled copies (60000 and up) need a regen; the tool counts
the rooms that have them. The data dir is only read; patched tables go to <out>/<room>/room-objects.bin.
"""
import argparse
import collections
import struct
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'tools/psp'))
BASE = 60000
SIZE = {b'HRO2': 76, b'HRO3': 84}


def table(blob):
    size = SIZE[blob[:4]]
    count = struct.unpack_from('<I', blob, 4)[0]
    rows = {}
    for i in range(count):
        at = 8 + size * i
        name = blob[at + 52:at + 76].split(b'\0')[0] if size == 84 else None
        rows[struct.unpack_from('<I', blob, at)[0]] = name
    return rows


def matches(name, original):
    return name is None or original[:len(name)] == name if len(name or b'') >= 23 else name == original


def names(source):
    return {pid: o.peek_name().encode() for pid, o in source.objects.items() if o.type.name == 'GameObject'}


def additive_base(rows, original):
    """Base that maps an additive level's path ids onto the owners above the primary level, or None."""
    votes = collections.Counter()
    where = collections.defaultdict(list)
    for pid, name in original.items():
        where[name].append(pid)
    for owner, name in rows.items():
        for pid in where.get(name, ()) if len(where.get(name, ())) <= 4 else ():
            votes[owner - pid] += 1
    for base, _count in votes.most_common(3):
        span = [o for o in rows if base < o <= base + max(original)]
        good = sum(1 for o in span if o - base in original and matches(rows[o], original[o - base]))
        if base > 0 and span and good >= .9 * len(span):
            return base
    return None


def patch(task):
    data, out, room, level, additive = task
    import export_room_health as erh
    from export_room_prefabs import Assets
    blob = (Path(data) / 'scenes' / room / 'room-objects.bin').read_bytes()
    if blob[:4] != b'HRO3':
        return room, 'old table format', 0
    rows = table(blob)
    if b'HRJ1' in blob[8 + SIZE[blob[:4]] * len(rows):]:
        return room, 'has it', 0
    assets = Assets()
    original = names(assets.file(level))
    scene = {o: n for o, n in rows.items() if o < BASE}
    own = [o for o, n in scene.items() if o in original and matches(n, original[o])]
    rest = {o: n for o, n in scene.items() if o not in set(own)}
    journals = erh.journal_effects(level, [(o, o) for o in own])
    note = ''
    for extra in additive:
        if not rest:
            break
        other = names(assets.file(extra))
        base = additive_base(rest, other)
        if base is None:
            continue
        pairs = [(o, o - base) for o in rest if o - base in other and matches(rest[o], other[o - base])]
        journals += erh.journal_effects(extra, pairs)
        rest = {o: n for o, n in rest.items() if o not in {p[0] for p in pairs}}
        note += f' {extra}+{base}'
    if len(rest) > max(3, .02 * len(scene)):
        return room, f'{len(rest)} of {len(scene)} objects not matched{note}', 0
    if not journals:
        return room, 'no enemies' + note, 0
    journals = sorted(journals)
    dst = Path(out) / room / 'room-objects.bin'
    dst.parent.mkdir(parents=True, exist_ok=True)
    if dst.exists():
        dst.unlink()
    dst.write_bytes(blob + b'HRJ1' + struct.pack('<I', len(journals)) + b''.join(struct.pack('<IIIII', *r) for r in journals))
    return room, 'patched' + note, len(journals)


def main():
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--data', type=Path, required=True)
    a.add_argument('--out', type=Path, required=True)
    a.add_argument('--jobs', type=int, default=4)
    a.add_argument('rooms', nargs='*')
    args = a.parse_args()
    from additive_levels import ADDITIVE
    from room_fsm_scenes import ROOM_FSM_SCENES
    import export_steam_route as route
    import export_enemy_particles as eep
    index = route.scene_indices(Path(eep.environment()[1]))
    rooms = args.rooms or sorted(p.parent.name for p in args.data.glob('scenes/*/room-objects.bin'))
    tasks = []
    for room in rooms:
        level = ROOM_FSM_SCENES.get(room) or (f'level{index[room]}' if room in index else None)
        if level is None:
            print(room, 'no original level', flush=True)
            continue
        extra = [f'level{index[room + s]}' for s in ('_boss', '_boss_defeated', '_preload') if room + s in index]
        tasks.append((str(args.data), str(args.out), room, level, list(dict.fromkeys([*ADDITIVE.get(room, ()), *extra]))))
    totals = collections.Counter()
    with ProcessPoolExecutor(args.jobs) as pool:
        for room, note, count in pool.map(patch, tasks):
            totals[note.split(' level')[0] if 'not matched' not in note else 'not matched'] += 1
            totals['rows'] += count
            print(room, note, count, flush=True)
    print(dict(totals))


if __name__ == '__main__':
    main()
