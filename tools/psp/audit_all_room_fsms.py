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
from concurrent.futures import ProcessPoolExecutor
from itertools import repeat
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(1, str(Path(__file__).resolve().parents[1]))
import export_room_fsms as erf  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SCENES = ROOT / '_private/research/crossroads-scenes'
HEADERS = [ROOT / 'include/fsm_table.hpp', ROOT / 'include/scene_gate_fsms.hpp', ROOT / 'include/room_fsms.hpp']


def level_of(visuals):
    for p in visuals.glob('level*-*.json'):
        return p.name.rsplit('-', 1)[0]
    return ''


def audit_scene(scene, supported):
    visuals = scene / 'visuals'
    skipped_objects = Counter()
    try:
        found, missing = erf.room_fsms(visuals, level_of(visuals), ROOT / '_private/fsm-templates',
                                      input_skips=skipped_objects)
        return scene.name, erf.audit(found, missing, supported), len(missing), dict(skipped_objects), None
    except Exception as error:
        return scene.name, None, 0, dict(skipped_objects), str(error)[:120]


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--out', type=Path, default=ROOT / '_private/fsm-inspect/all-rooms-audit.json')
    a.add_argument('--limit', type=int, default=0)
    a.add_argument('--jobs', type=int, default=1)
    a.add_argument('--shipped', type=Path, help='only rooms with a scene.bin under this PSP data folder (lighter run)')
    args = a.parse_args(argv)
    if args.jobs < 1:
        a.error('--jobs must be positive')
    supported = erf.supported_actions(HEADERS)
    rooms, blocking, uses = {}, Counter(), Counter()
    stubbing, stub_uses = Counter(), Counter()
    parameter_skips = Counter()
    object_skips = Counter()
    scenes = sorted(d for d in SCENES.iterdir() if (d / 'visuals').is_dir())
    if args.shipped:
        ship = {q.parent.name for q in (args.shipped / 'scenes').glob('*/scene.bin')}
        scenes = [d for d in scenes if d.name in ship]
    if args.limit:
        scenes = scenes[:args.limit]
    with ProcessPoolExecutor(args.jobs) as pool:
        checks = pool.map(audit_scene, scenes, repeat(supported)) if args.jobs > 1 else map(audit_scene, scenes, repeat(supported))
        for name, result, missing, skipped_objects, error in checks:
            object_skips.update(skipped_objects)
            if error is not None:
                rooms[name] = dict(error=error, object_skips=skipped_objects)
                continue
            unsupported = result['unsupported']
            rooms[name] = dict(fsms=result['fsms'], templated=result['templated'],
                               missing_templates=missing, unsupported=sorted(unsupported),
                               stubbed=sorted(result['stubbed']), parameter_skips=result['parameter_skips'],
                               object_skips=skipped_objects,
                               actions=sorted(set(result['supported_types']) | unsupported.keys() | result['stubbed'].keys()))
            parameter_skips.update(result['parameter_skips'])
            for action, info in unsupported.items():
                blocking[action] += 1
                uses[action] += info['uses']
            for action, info in result['stubbed'].items():
                stubbing[action] += 1
                stub_uses[action] += info['uses']
    # Fully supported: nothing unsupported, no template missing and no accepted-but-ignored (stub) action.
    ready = sorted(n for n, r in rooms.items() if 'error' not in r and r['fsms'] and not r['unsupported']
                   and not r['missing_templates'] and not r['stubbed'] and not r['parameter_skips'] and not r['object_skips'])
    near = sorted((len(r['unsupported']), n) for n, r in rooms.items()
                  if 'error' not in r and r['fsms'] and 0 < len(r['unsupported']) <= 3)
    report = dict(rooms=len(rooms), ready=ready, near=[dict(room=n, missing=rooms[n]['unsupported']) for _, n in near],
                  types=[dict(type=t, rooms=n, uses=uses[t]) for t, n in blocking.most_common()],
                  stubs=[dict(type=t, rooms=n, uses=stub_uses[t]) for t, n in stubbing.most_common()],
                  parameter_skips=dict(parameter_skips), object_skips=dict(object_skips), per_room=rooms)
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
