"""Export FSM templates a room references into _private/fsm-templates (needs AssetRipper, as supplement_spawn_prefabs).

    python -s tools/export_fsm_templates.py Dream_Nailcollection:level394 sharedassets394.assets-456 sharedassets23.assets-248

One isolated AssetRipper session loads the room's level; each '<asset file>-<path id>' named is fetched from that
level's dependency of the same name and written as <asset file>-<path id>.json, the key tools/psp/export_room_fsms.py
looks templates up by. The externals list of every dependency (<asset file>-externals.json) is written too: a
template's own references index its asset file's externals. Run under tools/validation-lock.ps1 -Exclusive.
"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'psp'))
from assetripper_client import ROOT  # noqa: E402
from extract_crawler import Export  # noqa: E402
from extract_world_switch_session import run  # noqa: E402
from write_asset_externals import DATA as EXTERNALS_DATA, externals as asset_externals  # noqa: E402

TEMPLATES = ROOT / '_private/fsm-templates'
DREAM_SOURCE = ROOT / '_private/converted-psp/route-scenes-source'


def visuals(scene):
    from eastern_rooms import scene_source
    v = ROOT / scene_source(scene) / 'visuals'
    return v if (v / 'room-visuals-map.json').is_file() else DREAM_SOURCE / scene / 'visuals'


def main(argv):
    if len(argv) < 2 or ':' not in argv[0]:
        raise SystemExit(__doc__)
    scene, level = argv[0].split(':')
    wanted = argv[1:]
    v = visuals(scene)
    m = json.loads((v / 'room-visuals-map.json').read_text(encoding='utf-8'))
    anchor = json.loads((v / m['inventory'][0]['go']).read_text(encoding='utf-8'))['m_Name']
    done = []

    def extractor(client, source, output):
        hits = [x for x in client.search(anchor) if x['type'] == 'GameObject' and x['collection'] == level]
        if not hits:
            raise RuntimeError(f'{scene}: anchor {anchor!r} not found in {level}')
        TEMPLATES.mkdir(parents=True, exist_ok=True)
        e = Export(client, TEMPLATES)
        _, deps = e.collection(hits[0]['path']['C'])
        by_name = {}
        for i, (path, name) in deps.items():
            if i == 0:
                continue
            by_name[name] = path
            _, sub = e.collection(path)
            # A FileID indexes the asset file's own externals; AssetRipper's dependency list leaves out the ones it
            # cannot resolve, which shifts every later FileID (Room_Colosseum_Gold lost Back Range's template on
            # Linux), so the list is read from the original file when it is there.
            ext = asset_externals(name) if (EXTERNALS_DATA / name).is_file() else [sub[k][1] for k in sorted(sub) if k > 0]
            (TEMPLATES / f'{name}-externals.json').write_text(json.dumps(ext), encoding='utf-8')
        for key in wanted:
            asset, pid = key.rsplit('-', 1)
            if asset not in by_name:
                print(f'  {key}: {asset} is not a dependency of {level}', flush=True)
                continue
            data, written = e.fetch(by_name[asset], int(pid))
            print(f'  {written}: {data.get("m_Name", "?")}', flush=True)
            done.append(key)

    run(58437, ROOT / '_private/minimum-obstacles/template-session', scene=scene, level=int(level[5:]),
        extractor=extractor)
    missing = sorted(set(wanted) - set(done))
    print(f'exported {len(done)} of {len(wanted)}' + (f'; not found {missing}' if missing else ''))
    return 1 if missing else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
