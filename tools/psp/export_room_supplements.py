"""Room supplements the room FSMs need, read from the original assets with UnityPy (no AssetRipper).

Player builds once lacked these: they came from developer-only steps, so the Snail Shaman had no art and
FSM spawns (spits, shots, spawned enemies) did nothing (2026-12-10). The room list is
tools/psp/room_supplements.json.

    python tools/psp/export_room_supplements.py tk2d      # tk2d meshes per owner, before supplement_fsm_animators
    python tools/psp/export_room_supplements.py prefabs   # FSM-spawned prefabs, after the room supplements
"""
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT / 'tools/psp')]
LIST = json.loads((Path(__file__).with_name('room_supplements.json')).read_text(encoding='utf-8'))


def tk2d():
    from eastern_rooms import scene_source
    from extract_room_tk2d import extract
    from unity_tk2d_source import UnityClient
    failed = []
    for scene, row in LIST['tk2d'].items():
        source = ROOT / scene_source(scene) / 'visuals'
        if not (source / 'room-visuals-map.json').is_file():
            print(f'{scene}: no room export at {source}', flush=True); failed.append(scene); continue
        try:
            extract(UnityClient(source), source, only_owners=set(row['owners']), fsm_actors=row['actors'])
        except Exception as error:  # one room must not stop the others
            print(f'{scene}: FAILED {error}', flush=True); failed.append(scene)
    return failed


def prefabs():
    import export_room_prefabs
    audit = ROOT / 'build/psp/logs/room-prefab-skips.json'
    return ['prefabs'] if export_room_prefabs.main(['--audit', str(audit), *LIST['prefabs']]) else []


if __name__ == '__main__':
    step = sys.argv[1] if len(sys.argv) > 1 else ''
    if step not in ('tk2d', 'prefabs'):
        sys.exit(__doc__)
    failed = tk2d() if step == 'tk2d' else prefabs()
    print(f'{step}: {len(failed)} failed {failed}', flush=True)
    sys.exit(1 if failed else 0)
