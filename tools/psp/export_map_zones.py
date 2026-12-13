"""Map zone of every room: SceneManager.mapZone (GlobalEnums.MapZone), for PlayerData.shadeMapZone.

The game sets shadeMapZone to the zone of the room the hero died in (Jiji's Check Location / Shade Control Special
Type read it). The zone is the room's SceneManager.mapZone: read from the scene's exported scene-manager.json, or,
where a room has none, straight from its level (UnityPy, the MonoBehaviour with mapZone and sceneType fields).

  map-zones.bin: 'HMZ1', u32 n, then n records of char scene[32] (NUL padded), u32 zone; sorted by scene name.
Usage:
    python -I tools/psp/export_map_zones.py --data <data dir> --out <file>
"""
import argparse
import json
import os
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'tools/psp'))
RECORD = struct.Struct('<32sI')


def level_zone(level):
    """SceneManager.mapZone read from the level itself; None when it has no SceneManager."""
    import export_enemy_particles as eep
    env, src = eep.environment()
    env.load_file(str(src / level))
    f = next(x for x in env.files.values() if getattr(x, 'name', '') == level)
    for o in f.objects.values():
        if o.type.name != 'MonoBehaviour':
            continue
        t = o.read_typetree()
        if 'mapZone' in t and 'sceneType' in t:
            return int(t['mapZone'])
    return None


def zones(scenes, *, audit=None):
    from eastern_rooms import scene_source
    from assetripper_client import ROOT as SRC
    from room_fsm_scenes import ROOM_FSM_SCENES
    out, missing = {}, []
    for s in scenes:
        zone = None
        try:
            p = SRC / scene_source(s) / 'scene-manager.json'
            if p.is_file():
                raw = json.loads(p.read_text(encoding='utf-8')).get('mapZone')
                zone = int(raw) if raw is not None else None
        except (OSError, ValueError, TypeError, AttributeError) as error:
            if audit is not None:
                audit.append({'room': s, 'reason': 'invalid_zone_supplement', 'detail': str(error)})
        if zone is None and s in ROOM_FSM_SCENES:
            zone = level_zone(ROOM_FSM_SCENES[s])
        if zone is None:
            missing.append(s)
            if audit is not None:
                audit.append({'room': s, 'reason': 'missing_runtime_map_zone'})
        else:
            out[s] = int(zone)
    return out, missing


def pack(table):
    rows = sorted(table.items())
    return b'HMZ1' + struct.pack('<I', len(rows)) + b''.join(RECORD.pack(s.encode()[:31], z) for s, z in rows)


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--data', type=Path, required=True, help='data dir whose scenes/ lists the rooms')
    a.add_argument('--out', type=Path, required=True)
    a.add_argument('--audit', type=Path)
    args = a.parse_args(argv)
    scenes = sorted(p.name for p in (args.data / 'scenes').iterdir() if p.is_dir())
    skips = []
    table, missing = zones(scenes, audit=skips)
    if args.audit:
        args.audit.parent.mkdir(parents=True, exist_ok=True)
        args.audit.write_text(json.dumps({'exporter': 'map_zones', 'skips': skips}, indent=2) + '\n', encoding='utf-8')
    if missing and os.environ.get('HKPSP_STRICT') == '1':
        print(f'{len(missing)} rooms missing runtime map zones: {", ".join(missing)}', file=sys.stderr)
        return 1
    args.out.write_bytes(pack(table))
    print(f'{len(table)} rooms, {len(missing)} without a zone {missing}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
