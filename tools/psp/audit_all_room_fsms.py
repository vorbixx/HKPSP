"""Audit the FSM action types of every exported room against the PSP FSM runtime.

For each room under _private/research/crossroads-scenes/<scene>/visuals it reads all FSMs (templates resolved, as
tools/psp/export_room_fsms.py does) and lists the action types the runtime does not run yet. The report ranks
unsupported types by the number of rooms they block and lists the rooms that are fully supported, so action work can
go by type until rooms switch to FSMs automatically.

    python -I tools/psp/audit_all_room_fsms.py [--out _private/fsm-inspect/all-rooms-audit.json] [--limit N]
"""
import argparse
import json
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import export_room_fsms as erf  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SCENES = ROOT / '_private/research/crossroads-scenes'
HEADERS = [ROOT / 'include/fsm_table.hpp', ROOT / 'include/scene_gate_fsms.hpp', ROOT / 'include/room_fsms.hpp']


def level_of(visuals):
    for p in visuals.glob('level*-*.json'):
        return p.name.rsplit('-', 1)[0]
    return ''


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--out', type=Path, default=ROOT / '_private/fsm-inspect/all-rooms-audit.json')
    a.add_argument('--limit', type=int, default=0)
    a.add_argument('--shipped', type=Path, help='only rooms with a scene.bin under this PSP data folder (lighter run)')
    args = a.parse_args(argv)
    supported = erf.supported_actions(HEADERS)
    rooms, blocking, uses = {}, Counter(), Counter()
    stubbing, stub_uses = Counter(), Counter()
    scenes = sorted(d for d in SCENES.iterdir() if (d / 'visuals').is_dir())
    if args.shipped:
        ship = {q.parent.name for q in (args.shipped / 'scenes').glob('*/scene.bin')}
        scenes = [d for d in scenes if d.name in ship]
    if args.limit:
        scenes = scenes[:args.limit]
    for d in scenes:
        v = d / 'visuals'
        try:
            found, missing = erf.room_fsms(v, level_of(v), ROOT / '_private/fsm-templates')
        except Exception as x:  # a damaged export must not stop the audit
            rooms[d.name] = dict(error=str(x)[:120])
            continue
        r = erf.audit(found, missing, supported)
        un = r['unsupported']
        rooms[d.name] = dict(fsms=r['fsms'], missing_templates=len(missing), unsupported=sorted(un),
                             stubbed=sorted(r['stubbed']))
        for t, info in un.items():
            blocking[t] += 1
            uses[t] += info['uses']
        for t, info in r['stubbed'].items():
            stubbing[t] += 1
            stub_uses[t] += info['uses']
        del found
        import gc; gc.collect()
    # Fully supported: nothing unsupported, no template missing and no accepted-but-ignored (stub) action.
    ready = sorted(n for n, r in rooms.items() if 'error' not in r and r['fsms'] and not r['unsupported']
                   and not r['missing_templates'] and not r['stubbed'])
    near = sorted((len(r['unsupported']), n) for n, r in rooms.items()
                  if 'error' not in r and r['fsms'] and 0 < len(r['unsupported']) <= 3)
    report = dict(rooms=len(rooms), ready=ready, near=[dict(room=n, missing=rooms[n]['unsupported']) for _, n in near],
                  types=[dict(type=t, rooms=n, uses=uses[t]) for t, n in blocking.most_common()],
                  stubs=[dict(type=t, rooms=n, uses=stub_uses[t]) for t, n in stubbing.most_common()],
                  per_room=rooms)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=1), encoding='utf-8')
    print(f'{len(rooms)} rooms, {len(ready)} fully supported, {len(near)} missing 1-3 types, '
          f'{len(blocking)} unsupported types')
    for t, n in blocking.most_common(30):
        print(f'  {n:4d} rooms {uses[t]:6d} uses  {t}')
    print(f'{len(stubbing)} stub types (accepted, no effect):')
    for t, n in stubbing.most_common(40):
        print(f'  {n:4d} rooms {stub_uses[t]:6d} uses  {t}  [stub]')
    return 0


if __name__ == '__main__':
    sys.exit(main())
