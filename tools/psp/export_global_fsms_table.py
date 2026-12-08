"""Pack the FSMs of the game's global prefabs into one HRF1 table (global-fsms.bin).

Source: tools/export_global_fsms.py (_private/global-fsms/: _GameCameras, _GameManager, _UIManager hierarchies), read
like a room by tools/psp/export_room_fsms.py (templates resolved). Prints the action types the runtime does not run
yet, so they can be added by type like room actions.

    python -I tools/psp/export_global_fsms_table.py [--source _private/global-fsms] [--out <romfs>/global-fsms.bin]
"""
import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from compile_fsm_table import Table  # noqa: E402
import export_room_fsms as erf  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
HEADERS = [ROOT / 'include/fsm_table.hpp', ROOT / 'include/scene_gate_fsms.hpp', ROOT / 'include/room_fsms.hpp']


# The global FSMs the game runs (RoomFsms over global-fsms.bin + global-objects.bin); the rest are native or not yet
# needed. CameraParent / CameraShake takes the shake events 114 rooms send (EnemyKillShake, AverageShake, BigShake...).
# Health 1..11 / health_display: the HUD masks (break, empty, staggered refill on a full heal).
# Blanker White: the white sheet 128 rooms' FSMs fade (FADE IN / FADE OUT); left out when the table was trimmed
# to RUN on 2026-12-05, so those fades went nowhere. It shares Blanker Control's states (Table(share=True)).
RUN = [('CameraParent', 'CameraShake'), ('Blanker', 'Blanker Control'), ('Blanker White', 'Blanker Control')] + \
      [(f'Health {i}', 'health_display') for i in range(1, 12)]


def objects(source, fsm_owners):
    """HRO2 rows (name, parent, activeSelf, has FSM) of the run FSMs' owners and their ancestors, as for the Knight."""
    import json
    import export_room_objects as ero
    files = {}
    for p in source.glob('*.json'):
        try:
            d = json.loads(p.read_text(encoding='utf-8'))
        except ValueError:
            continue
        if isinstance(d, dict) and '-' in p.stem and p.stem.rsplit('-', 1)[1].isdigit():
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
    # Only the FSM owners and their parent chains: the whole hierarchy is 2,328 objects (177 KB), too much for the
    # PSP-1000 heap, and the run FSMs look up nothing else.
    parent_of = {r['owner']: r['parent'] for r in rows}
    # The owners' direct children too: their FSMs FindChild them (health_display: Idle, Max Up, Idle Bound, Idle Hive).
    keep = {r['owner'] for r in rows if r['parent'] in fsm_owners}
    for go in fsm_owners:
        while go and go not in keep:
            keep.add(go); go = parent_of.get(go, 0)
    return ero.pack([r for r in rows if r['owner'] in keep])


def table(source, run=RUN):
    found, missing = erf.room_fsms(source, 'resources.assets', source)
    if run:
        found = [x for x in found if (x[1], x[2]['fsm']) in run]
        got = {(x[1], x[2]['fsm']) for x in found}
        if got != set(run):
            raise SystemExit(f'global FSMs not found: {sorted(set(run) - got)}')
    # Shared bodies: the eleven health_display masks (and the menu panes' 40 charm_show_if_collected, 18 equip_position)
    # keep one copy of their states; tests/hud_health_tests.cpp passes on both layouts (57,580 -> 18,510 B, 2026-12-05).
    t = Table(share=True)
    for _, _, fsm, _ in found:
        t.add_fsm(fsm)
    owners = [go for go, _, _, _ in found]
    audit = erf.audit(found, missing, erf.supported_actions(HEADERS))
    return b'HRF1' + struct.pack(f'<I{len(owners)}I', len(owners), *owners) + t.pack(), found, missing, audit


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--source', type=Path, default=ROOT / '_private/global-fsms')
    a.add_argument('--out', type=Path, default=ROOT / '_private/converted/hero/romfs/global-fsms.bin')
    a.add_argument('--all', action='store_true', help='every global FSM (audit), not only RUN')
    args = a.parse_args(argv)
    data, found, missing, audit = table(args.source, None if args.all else RUN)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(data)
    if not args.all:
        objs = objects(args.source, {x[0] for x in found})
        args.out.with_name('global-objects.bin').write_bytes(objs)
        print(f'{args.out.with_name("global-objects.bin")}: {(len(objs) - 8) // 76} objects, {len(objs)} B')
    un = audit['unsupported']
    print(f'{args.out}: {len(found)} FSMs, {len(missing)} templates missing, {len(data)} B; '
          f'unsupported action types {len(un)}: ' + ', '.join(sorted(un, key=lambda k: -un[k]["uses"])))
    return 0


if __name__ == '__main__':
    sys.exit(main())
