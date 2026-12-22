"""Usage: python -I tools/fill_all_rooms.py [--dry] [Scene ...]

Fills, for every room-FSM room (tools/room_fsm_scenes.py) converted from the shared export, the child Transforms and
GameObjects that export misses (tools/fill_room_export.py), into _private/minimum-obstacles/<scene-lower>-room, which
tools/eastern_rooms.py scene_source then uses. FSMs find such children by name (FindChild) and use them as points:
Fungus1_01's Moss Walker casts its turn rays from its bare Edge / Wall / Ground Range children, which the shared export
lacked, so the walker turned on the spot (2026-12-06).

Rooms that already convert from a private copy (hand-mapped supplements, earlier fills) are never re-copied: refilling
would replace the copy and drop its supplements; they are filled in place (FSM owners, 2026-12-11). --dry lists
what would be filled.
"""
import json
from concurrent.futures import ProcessPoolExecutor
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools')]
import eastern_rooms  # noqa: E402
import fill_room_export  # noqa: E402
from room_fsm_scenes import ROOM_FSM_SCENES  # noqa: E402


COPIES = Path('_private/minimum-obstacles')

def fill_one(room):
    scene, level, name, existing = room
    try:
        fill_room_export.main([scene, level, name] + (['--into-existing'] if existing else []))
        return room, None
    except BaseException as error:
        return room, f'{type(error).__name__}: {error}'



def todo(scenes):
    """[(scene, level, copy name, into existing)]: rooms on the shared export that miss children or FSM owners get a
    new copy; rooms already on a private copy under _private/minimum-obstacles are filled in place (--into-existing),
    which never re-copies, so their supplements (route art, filled sprites) stay."""
    out = []
    for scene in scenes:
        level = ROOM_FSM_SCENES.get(scene)
        if not level:
            continue
        source = Path(eastern_rooms.scene_source(scene))
        room = ROOT / source
        if not (room / 'terrain').is_dir():
            continue
        if source == eastern_rooms.SOURCE / scene:
            if fill_room_export.missing_children(room / 'terrain', level) or \
                    fill_room_export.missing_fsm_owners(room, level):
                out.append((scene, level, eastern_rooms.filled_name(scene), False))
        elif source.parent == COPIES and fill_room_export.missing_fsm_owners(room, level):
            out.append((scene, level, source.name, True))
    return out


def main(argv):
    dry = '--dry' in argv
    jobs = int(next((a.split('=', 1)[1] for a in argv if a.startswith('--jobs=')), os.environ.get('HK3DS_REGEN_JOBS', '1')))
    scenes = [a for a in argv if not a.startswith('--')] or sorted(ROOM_FSM_SCENES)
    if jobs < 1:
        raise SystemExit('--jobs must be positive')
    rooms = todo(scenes)
    print(len(rooms), 'rooms miss child Transforms or FSM owners', flush=True)
    failed = []
    if dry:
        for scene, level, name, existing in rooms:
            print(scene, level, name, 'in place' if existing else 'new copy')
    elif jobs == 1:
        for room in rooms:
            (scene, _, _, _), error = fill_one(room)
            if error:
                print(scene, 'FAILED', error, flush=True)
                failed.append({'room': scene, 'reason': 'room_copy_failed', 'detail': error})
    else:
        with ProcessPoolExecutor(max_workers=jobs) as pool:
            for room, error in pool.map(fill_one, rooms):
                if error:
                    print(room[0], 'FAILED', error, flush=True)
                    failed.append({'room': room[0], 'reason': 'room_copy_failed', 'detail': error})
    sys.stdout.flush()
    if not dry:
        audit = ROOT / 'build/psp/logs/room-copy-skips.json'
        audit.parent.mkdir(parents=True, exist_ok=True)
        audit.write_text(json.dumps({'exporter': 'room_copies', 'skips': failed}, indent=2) + '\n', encoding='utf-8')
    print('===', len(rooms), 'rooms,', len(failed), 'failed', [entry['room'] for entry in failed])
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
