"""Census room spawn targets that are referenced by tables but absent from HRS1."""
import argparse
import csv
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/psp'))
import component_fields

KNOWN = {
    ('resources.assets', 4328): ('Particle Rock Small', 'DebrisParticle', 'small breakable debris'),
    ('resources.assets', 6142): ('Arrow Prompt', 'ArrowPrompt', 'directional UI prompt'),
}


def _rows(scenes):
    rooms = sorted(p.name for p in scenes.iterdir()
                   if p.is_dir() and (p / 'room-fsms.bin').is_file())
    report = component_fields.packaged_spawn_report(scenes, rooms)
    rows = {}
    for item in report['missing_packaged_direct_spawns']:
        key = (item['asset'], item['id'])
        name, components, purpose = KNOWN.get(key, (f'{key[0]}:{key[1]}', 'unknown', 'room-spawn target'))
        row = rows.setdefault(key, dict(prefab=name, asset=key[0], id=key[1], rooms=set(),
                                        actions=set(), components=components, purpose=purpose))
        row['rooms'].update(item['rooms'])
        row['actions'].add('CreateObject / SpawnObjectFromGlobalPool')
    for item in report['indirect_literal_spawn_uses']:
        if item.get('in_room_spawn_table') or item.get('native_spawn_path'):
            continue
        key = (item['asset'], item['id'])
        name, components, purpose = KNOWN.get(key, (f'{key[0]}:{key[1]}', 'unknown', 'indirect room effect'))
        row = rows.setdefault(key, dict(prefab=name, asset=key[0], id=key[1], rooms=set(),
                                        actions=set(), components=components, purpose=purpose))
        row['rooms'].add(item['room'])
        row['actions'].add(item['action'])
    for row in rows.values():
        row['room_count'] = len(row['rooms'])
        row['rooms'] = ','.join(sorted(row['rooms']))
        row['actions'] = ','.join(sorted(row['actions']))
    return sorted(rows.values(), key=lambda row: (-row['room_count'], row['prefab']))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--scenes', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args(argv)
    rows = _rows(args.scenes)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open('w', newline='', encoding='utf-8') as stream:
        writer = csv.DictWriter(stream, fieldnames=('prefab', 'asset', 'id', 'room_count', 'rooms', 'actions', 'components', 'purpose'))
        writer.writeheader()
        writer.writerows(rows)
    room_count = sum(1 for p in args.scenes.iterdir() if p.is_dir() and (p / 'room-fsms.bin').is_file())
    print(json.dumps({'rooms': room_count, 'gaps': len(rows), 'output': str(args.out)}))


if __name__ == '__main__':
    main()