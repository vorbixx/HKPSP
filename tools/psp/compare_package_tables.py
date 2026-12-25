"""Compare a player package's room tables with a reference data folder (release gate).

Player builds run only the builder's steps; a reference folder built with extra developer steps can hide a
missing builder step (2026-12-10: no FSM templates in player builds, Crossroads_ShamanTemple room-fsms.bin
57 KB instead of 129 KB, the Snail Shaman never talked). This lists, per scene, every room table that the
package lacks or holds much smaller than the reference, and room FSM tables with fewer owners.

    python -I tools/psp/compare_package_tables.py <package data> <reference data> [--ratio 0.8] [--scenes A B]

Exit code 1 when any scene is short.
"""
import argparse
import struct
import sys
from pathlib import Path

TABLES = ('room-fsms.bin', 'room-fsm-anims.bin', 'room-objects.bin', 'room-spawns.bin', 'room-health.bin',
          'room-audio.bin', 'battle-gate-fsms.bin', 'activation.bin')


def owners(path):
    data = path.read_bytes()
    return struct.unpack_from('<I', data, 4)[0] if data[:4] in (b'HRF1', b'HRF2', b'HRF3') and len(data) >= 8 else None


def compare(package, reference, ratio, scenes=None):
    rows = []
    names = scenes or sorted(p.name for p in (reference / 'scenes').iterdir() if p.is_dir())
    for scene in names:
        pkg, ref = package / 'scenes' / scene, reference / 'scenes' / scene
        if not ref.is_dir():
            continue
        if not pkg.is_dir() and ratio != 1:
            rows.append((scene, 'scene', 'missing', '')); continue
        for table in TABLES:
            r, p = ref / table, pkg / table
            if not r.is_file() or (ratio != 1 and r.stat().st_size <= 64):
                continue
            if not p.is_file():
                rows.append((scene, table, 'missing', r.stat().st_size)); continue
            if p.stat().st_size < r.stat().st_size * ratio:
                rows.append((scene, table, p.stat().st_size, r.stat().st_size))
            if table == 'room-fsms.bin':
                po, ro = owners(p), owners(r)
                if po is not None and ro is not None and po < ro:
                    rows.append((scene, 'room-fsms owners', po, ro))
    return rows


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('package', type=Path)
    a.add_argument('reference', type=Path)
    a.add_argument('--ratio', type=float, default=0.8)
    a.add_argument('--scenes', nargs='+')
    args = a.parse_args(argv)
    rows = compare(args.package, args.reference, args.ratio, args.scenes)
    for scene, table, have, want in rows:
        print(f'{scene:32} {table:22} package {have} reference {want}')
    print(f'{len({r[0] for r in rows})} scenes short, {len(rows)} findings')
    return 1 if rows else 0


if __name__ == '__main__':
    sys.exit(main())
