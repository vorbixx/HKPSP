"""Export the FSM, object, spawn, health and particle tables of single rooms into a folder of their own.

  python tools/psp/export_room_tables.py --data <scene data> --out <new folder> Room [Room...]

Per room: copy its source export (and its _boss / _boss_defeated scenes) to <out>/source, fill the objects the source
lacks, export the prefabs to <out>/prefabs, build the tables in <out>/tables. Neither the source exports nor --data are
written. To use the result, copy <out>/tables/<Room>/* over a data set of your own.
"""
import argparse
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT / 'tools/psp')]


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--data', type=Path, required=True)
    a.add_argument('--out', type=Path, required=True)
    a.add_argument('rooms', nargs='+')
    args = a.parse_args(argv)
    import additive_levels
    import eastern_rooms
    import export_room_prefabs
    import fill_room_export
    import promote_room_fsms
    import regen_room_tables
    out = args.out.resolve()
    source, prefabs = out / 'source', out / 'prefabs'
    levels = {}
    for room in args.rooms:
        original = promote_room_fsms.visuals(room)
        copies = [(original.parent, room, None)]
        for suffix in ('_boss', '_boss_defeated'):
            found = additive_levels.exported_variant(original, room, suffix)
            if found:
                folder = Path(found[1])
                root = folder.parent if folder.name in ('visuals', 'terrain') else folder
                if root.resolve() != original.parent.resolve():
                    copies.append((root, room + suffix, found[0]))
        for src, name, _level in copies:
            if not (source / name).is_dir():
                print(f'{room}: copy {src}', flush=True)
                part = source / (name + '.part')
                shutil.rmtree(part, ignore_errors=True)
                shutil.copytree(src, part)
                for attempt in range(30):  # Windows refuses while a scanner or a listing has a file open
                    try:
                        part.rename(source / name)
                        break
                    except PermissionError:
                        if attempt == 29:
                            raise
                        time.sleep(2)
        levels[room] = regen_room_tables.source_level(source / room)
        # The joined boss scenes too: Soul Master's kept 108 of its 706 objects when only the room itself was filled.
        for _src, name, level in copies:
            level = level or levels[room]
            print(f'{name}: filled {len(fill_room_export.fill_existing(source / name, level))}', flush=True)
    eastern_rooms.scene_source = lambda scene: source / scene
    if export_room_prefabs.main(['--out', str(prefabs), *(f'{r}:{levels[r]}' for r in args.rooms)]):
        return 1
    return subprocess.run([sys.executable, '-B', str(ROOT / 'tools/psp/regen_room_tables.py'), '--data', str(args.data),
                           '--out', str(out / 'tables'), '--source', str(source), '--rooms', *args.rooms],
                          env=dict(os.environ, HKPSP_ROOM_PREFABS=str(prefabs))).returncode


if __name__ == '__main__':
    sys.exit(main())
