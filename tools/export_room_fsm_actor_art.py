"""Export the tk2d art of enemies a room's own FSMs run (needs AssetRipper, as tools/export_fsm_templates.py).

    py -3.12 tools/export_room_fsm_actor_art.py Fungus2_04:level168 level168-172.json level168-683.json level168-926.json

The room's tk2d supplement (tools/extract_room_tk2d.py) rejects every hierarchy with a HealthManager as runtime-owned,
because native enemy code draws those. An enemy that only the room's FSMs run (Fungus2_04 Shroom Turrets) has no
native owner, so its body and child effects are exported here into the same supplement (tk2d/manifest.json); then
tools/supplement_fsm_animators.py adds the clips its FSMs play. Run one room at a time (AssetRipper memory).
"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from assetripper_client import ROOT  # noqa: E402
from eastern_rooms import scene_source  # noqa: E402
from extract_room_tk2d import extract  # noqa: E402
from extract_world_switch_session import run  # noqa: E402


def main(argv):
    if len(argv) < 2 or ':' not in argv[0]:
        raise SystemExit(__doc__)
    scene, level = argv[0].split(':')
    actors = set(argv[1:])
    v = ROOT / scene_source(scene) / 'visuals'
    owners = set()

    def extractor(client, source, output):
        # A fresh room copy has no tk2d supplement yet: write it first, in the same session.
        if not (v / 'tk2d/manifest.json').is_file():
            extract(client, v)
        manifest = json.loads((v / 'tk2d/manifest.json').read_text(encoding='utf-8'))
        mapping = json.loads((v / 'room-visuals-map.json').read_text(encoding='utf-8'))
        # The rows the supplement rejected as runtime-owned: the enemies' renderers and their children's.
        rejected = {r['renderer'] for r in manifest.get('rejected', [])}
        owners.update(r['go'] for r in mapping.get('mesh_renderer_audit', []) if r['renderer'] in rejected)
        if not owners:
            # tools/psp/export_room_supplements.py tk2d already exported these actors (player builds): nothing left.
            print(f'{scene}: no rejected tk2d rows to export', flush=True)
            return
        print(f'{scene}: exporting {len(owners)} rejected tk2d rows under {sorted(actors)}', flush=True)
        extract(client, v, only_owners=owners, fsm_actors=actors)

    run(58423, ROOT / '_private/minimum-obstacles/fsm-actor-session', scene=scene, level=int(level[5:]),
        extractor=extractor)
    after = json.loads((v / 'tk2d/manifest.json').read_text(encoding='utf-8'))
    got = [r['go'] for r in after['inventory'] if r['go'] in owners]
    print(f'exported {len(got)} of {len(owners)}; still rejected {len(after.get("rejected", []))}')
    return 0 if got or not owners else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
