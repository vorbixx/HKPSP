"""Write the missing <asset file>-externals.json next to the FSM templates (_private/fsm-templates).

A template FSM's object references index the externals of the asset file the template lives in (FileID N -> the
N-th external). tools/export_fsm_templates.py writes these lists only for the files its AssetRipper session loaded,
so templates from other files kept {go, file: N} clip refs that nothing could name (52 rooms, 2026-12-06).
This reads the list straight from the original serialized file with UnityPy: the names are the externals' file
names, in the file's own order (AssetRipper's lists add virtual 'Generated ...' entries only after them).

    python -I tools/psp/write_asset_externals.py [--force]
"""
import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TEMPLATES = ROOT / '_private/fsm-templates'
DATA = ROOT / '_private/original/Hollow Knight/hollow_knight_Data'


def externals(asset):
    import UnityPy
    env = UnityPy.load(str(DATA / asset))
    f = next(iter(env.files.values()))
    return [Path(str(e.path).replace('\\', '/')).name for e in f.externals]


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--force', action='store_true', help='rewrite lists that already exist')
    args = a.parse_args(argv)
    assets = sorted({m.group(1) for p in TEMPLATES.glob('*.json')
                     if (m := re.match(r'^(.+\.assets)-\d+\.json$', p.name))})
    # Lists another exporter wrote (AssetRipper's dependency list drops externals it cannot resolve and shifts
    # every later FileID) are rewritten too with --force.
    if args.force:
        assets = sorted({*assets, *(p.name[:-len('-externals.json')] for p in TEMPLATES.glob('*.assets-externals.json'))})
    wrote = missing = 0
    for asset in assets:
        out = TEMPLATES / f'{asset}-externals.json'
        if out.is_file() and not args.force:
            continue
        if not (DATA / asset).is_file():
            print(f'no original file for {asset}'); missing += 1; continue
        out.write_text(json.dumps(externals(asset)), encoding='utf-8')
        wrote += 1
    print(f'{len(assets)} template asset files, {wrote} lists written, {missing} without an original file')
    return 0


if __name__ == '__main__':
    sys.exit(main())
