"""Add the HRC1 section (tools/psp/export_room_components.py) to installed room-objects.bin files in place.

The section is read from the original level only (a few seconds a room), so rooms that need nothing else from the
exporter get it without a full regen. Each section (HRC1, HRG1, HRR1, HRA1) is added only when the table lacks it.
With --sources it adds the HRT1 / HRS1 sections (tools/psp/export_room_sources.py) instead, to any table that has
neither yet, after whatever sections it already carries (HRC1, HRG1 included).
    python -I tools/psp/patch_room_components.py --data <data dir> [--out <dir>] room ...
With --out the patched table goes to <out>/<room>/room-objects.bin and the data dir is only read.
"""
import argparse
import struct
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'tools/psp'))


def owners(blob):
    if blob[:4] != b'HRO2':
        raise ValueError('not an HRO2 table')
    n = struct.unpack_from('<I', blob, 4)[0]
    return [struct.unpack_from('<I', blob, 8 + 76 * i)[0] for i in range(n)]


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--data', type=Path, required=True)
    a.add_argument('--out', type=Path)
    a.add_argument('--sources', action='store_true', help='add HRT1 / HRS1 instead of HRC1')
    a.add_argument('rooms', nargs='+')
    args = a.parse_args(argv)
    import export_room_components as erc
    import export_room_sources as ers
    import room_prefab_pool as rpp
    from room_fsm_scenes import ROOM_FSM_SCENES
    t0, done, failed = time.time(), 0, []
    for scene in args.rooms:
        src = args.data / 'scenes' / scene / 'room-objects.bin'
        try:
            blob = src.read_bytes()
            tail = blob[8 + 76 * struct.unpack_from('<I', blob, 4)[0]:]
            level, own = ROOM_FSM_SCENES[scene], [o for o in owners(blob) if o < rpp.BASE]
            if args.sources:
                if b'HRT1' in tail or b'HRS1' in tail:
                    print(f'skip    {scene} (already has HRT1/HRS1)', flush=True); continue
                section = b''.join(ers.sections(level, own))
            else:
                section = (b'' if b'HRC1' in tail else
                           erc.section(level, own, gameplay=False)) + \
                    (b'' if b'HRG1' in tail else erc.fall_section(level, own)) + \
                    (b'' if b'HRR1' in tail else erc.recoil_section(level, own)) + \
                    (b'' if b'HRA1' in tail else erc.anim_section(level, own))
                if not section:
                    print(f'skip    {scene} (nothing to add)', flush=True); continue
        except Exception as x:
            failed.append(scene); print(f'FAILED {scene}: {str(x)[:160]}', flush=True); continue
        dst = (args.out / scene / 'room-objects.bin') if args.out else src
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(blob + section)
        done += 1
        print(f'patched {scene} +{len(section)} B', flush=True)
    print(f'=== {done} patched, {len(failed)} failed {failed} in {time.time() - t0:.0f} s')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
