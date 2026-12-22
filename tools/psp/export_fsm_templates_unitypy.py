"""Export the PlayMaker FSM templates the room FSMs use into _private/fsm-templates, straight from the game files.

Room FSM components that run an FsmTemplate (conversations, inspect prompts, benches, dream nail targets, Geo
Rocks...) are exported by tools/psp/export_room_fsms.py only when the template is in _private/fsm-templates. The
developer tree filled that folder with tools/export_fsm_templates.py (an AssetRipper session per room), which the
player builder never ran: player builds lost every templated FSM, and the Snail Shaman could not give Vengeful
Spirit (2026-12-10). This reads the same objects with UnityPy, so a player build needs no AssetRipper session:

- <asset file>-<path id>.json: the FsmTemplate MonoBehaviour's type tree, for every key in fsm_template_keys.txt;
- <file>-externals.json: the externals of every level and of every template's asset file, in the file's own order
  (FileID N -> the N-th external), the lists export_room_fsms resolves template and clip references with.

    python -I tools/psp/export_fsm_templates_unitypy.py [--source <hollow_knight_Data>] [--output <folder>]
"""
import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
KEYS = Path(__file__).with_name('fsm_template_keys.txt')


def keys():
    return [line.strip() for line in KEYS.read_text(encoding='utf-8').splitlines()
            if line.strip() and not line.startswith('#')]


def discover(output, scenes):
    """Keys of templates the exported rooms reference but the folder lacks. The rooms are read as
    tools/psp/export_room_fsms.py reads them (non-strict), with FileIDs resolved through each level's externals; the
    fixed list in fsm_template_keys.txt names only what one game build needed when it was written, and the room
    copies filled later (tools/fill_all_rooms.py) bring components the first export lacked (2026-12-20 nightly: 77
    rooms failed on templates such as sharedassets6.assets-1070)."""
    import os
    from concurrent.futures import ProcessPoolExecutor
    rooms = sorted(d / 'visuals' for d in scenes.iterdir() if (d / 'visuals').is_dir())
    found = set()
    with ProcessPoolExecutor(max(1, min(8, (os.cpu_count() or 2) - 1))) as pool:
        for keys in pool.map(_missing_keys, rooms, [output] * len(rooms), chunksize=8):
            found.update(keys)
    return sorted(found)


def _missing_keys(visuals, output):
    """Template keys the room's own objects and its spawned prefabs (visuals/prefabs, written by
    tools/supplement_spawn_prefabs.py) reference but output lacks. Each missing row carries the key
    export_room_fsms resolved with the right externals (room level, additive level or prefab asset)."""
    import os
    os.environ.pop('HKPSP_STRICT', None)
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import export_room_fsms as erf
    level = next((p.name.rsplit('-', 1)[0] for p in visuals.glob('level*-*.json')), '')
    rows = []
    def scan(*args, **kwargs):
        try:
            rows.extend(erf.room_fsms(*args, **kwargs)[1])
        except Exception:
            pass
    scan(visuals, level, output)
    prefabs = visuals / 'prefabs'
    if prefabs.is_dir():
        scan(prefabs, level, output)
        manifest = prefabs / 'manifest.json'
        assets = sorted({k.rsplit(':', 1)[0] for k in json.loads(manifest.read_text(encoding='utf-8'))}) \
            if manifest.is_file() else []
        for asset in assets:
            scan(prefabs, asset, output)
    return [r['key'] for r in rows if r.get('key')]


def export(source, output, packages=None, extra_keys=(), listed=True):
    if packages:
        sys.path.insert(0, str(packages))
    import importlib
    # The generated MonoBehaviour tree needs the enabled-byte padding (read_str out of bounds without it).
    from watcher_unity import AlignedGenerator
    importlib.import_module('UnityPy.helpers.TypeTreeGenerator').TypeTreeGenerator = AlignedGenerator
    import UnityPy
    from managed_dlls import load_managed
    # A path keeps UnityPy from inventorying the working folder (10 minutes in a checkout with private links).
    env = UnityPy.Environment(path=str(source))
    generator = AlignedGenerator('6000.0.61f1')
    load_managed(generator, str(source / 'Managed'))
    env.typetree_generator = generator
    output.mkdir(parents=True, exist_ok=True)
    files = {}

    def load(name):
        if name not in files:
            env.load_file(str(source / name))
            files[name] = next(f for f in env.files.values() if getattr(f, 'name', None) == name)
        return files[name]

    def write_externals(name, assets_file):
        out = output / f'{name}-externals.json'
        out.write_text(json.dumps([Path(str(e.path).replace('\\', '/')).name for e in assets_file.externals]),
                       encoding='utf-8')

    wanted = list(dict.fromkeys([*(keys() if listed else ()), *extra_keys]))
    # Prefab FSM rows resolve a same-file template (FileID 0) against the prefab's asset; spawned UI and effect
    # prefabs (shop list buttons, pop-up backboards) keep their templates in resources.assets. A key its asset does
    # not hold is looked up there too (2026-12-20: shop confirm, Shaman Temple Text Press).
    fallback = []
    by_asset = {}
    for key in wanted:
        asset, path_id = re.fullmatch(r'(.+)-(\d+)', key).groups()
        by_asset.setdefault(asset, []).append(int(path_id))
    templates = 0
    for asset, path_ids in sorted(by_asset.items()):
        assets_file = load(asset)
        write_externals(asset, assets_file)
        for path_id in path_ids:
            if path_id not in assets_file.objects:
                if asset != 'resources.assets':
                    fallback.append(path_id)
                else:
                    print(f'not in {asset}: template {path_id} (skipped)', flush=True)
                continue
            data = assets_file.objects[path_id].read_typetree()
            (output / f'{asset}-{path_id}.json').write_text(json.dumps(data), encoding='utf-8')
            templates += 1
        files.pop(asset, None)
        env.files.clear()
    if fallback:
        assets_file = load('resources.assets')
        for path_id in sorted(set(fallback)):
            if path_id in assets_file.objects:
                data = assets_file.objects[path_id].read_typetree()
                (output / f'resources.assets-{path_id}.json').write_text(json.dumps(data), encoding='utf-8')
                templates += 1
            else:
                print(f'template {path_id} in neither its asset nor resources.assets (skipped)', flush=True)
        files.pop('resources.assets', None)
        env.files.clear()
    # Levels: a room's template and asset references index its level's externals.
    levels = sorted((p.name for p in source.iterdir() if re.fullmatch(r'level\d+', p.name)),
                    key=lambda n: int(n[5:])) if listed else []
    for level in levels:
        write_externals(level, load(level))
        files.pop(level, None)
        env.files.clear()
    print(f'{templates} FSM templates from {len(by_asset)} asset files, externals of {len(levels)} levels')


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--source', type=Path, default=ROOT / '_private/original/Hollow Knight/hollow_knight_Data')
    parser.add_argument('--output', type=Path, default=ROOT / '_private/fsm-templates')
    parser.add_argument('--packages', type=Path)
    parser.add_argument('--discover', type=Path, metavar='SCENES',
                        help='export only the templates the rooms under SCENES (<scene>/visuals) reference and the '
                             'folder lacks; run after the room copies are filled')
    args = parser.parse_args(argv)
    if args.discover:
        extra = [k for k in discover(args.output, args.discover) if not (args.output / f'{k}.json').is_file()]
        print(f'{len(extra)} templates referenced by rooms and missing: {" ".join(extra)}')
        if extra:
            export(args.source, args.output, args.packages, extra, listed=False)
        return 0
    export(args.source, args.output, args.packages)
    return 0


if __name__ == '__main__':
    sys.exit(main())
