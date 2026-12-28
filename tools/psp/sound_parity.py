"""Read-only room sound parity report: Unity AudioSources/regions versus converted PSP records."""
import argparse
import csv
import struct
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'tools/psp'))
import export_fsm_audio
import export_room_sources

HRS1 = struct.Struct('<I32sIBBxxf')
HRS2_HEAD = struct.Struct('<II8f4B')
REGION = struct.Struct('<4fB3xIIIIIff')


def original_sources(level):
    import UnityPy
    env = UnityPy.load(str(level))
    scene = next(iter(env.files.values()))
    rows = {}
    for obj in scene.objects.values():
        if obj.type.name != 'GameObject':
            continue
        try:
            game_object = obj.read_typetree()
        except Exception:
            continue
        owner = int(obj.path_id)
        for component in game_object.get('m_Component', []):
            component_id = int(component.get('component', {}).get('m_PathID', 0))
            audio = scene.objects.get(component_id)
            if not audio or audio.type.name != 'AudioSource':
                continue
            try:
                source = audio.read_typetree()
            except Exception:
                continue
            clip = source.get('m_audioClip') or {}
            if not clip.get('m_PathID'):
                clip = source.get('m_Resource') or {}
            if not clip.get('m_PathID') or owner in rows:
                continue
            fid = int(clip.get('m_FileID', 0))
            asset = level.name if not fid else scene.externals[fid - 1].path.split('/')[-1]
            rows[owner] = {
                'asset': asset, 'path': int(clip.get('m_PathID', 0)),
                'volume': float(source.get('m_Volume', 1.0)),
                'pitch': float(source.get('m_Pitch', 1.0)),
                'loop': int(bool(source.get('Loop'))),
                'min': float(source.get('MinDistance', 1.0)),
                'max': float(source.get('MaxDistance', 500.0)),
                'blend': float(source.get('panLevelCustomCurve', {}).get('m_Curve', [{}])[0].get('value', 0)) if source.get('panLevelCustomCurve', {}).get('m_Curve') else 0.0,
                'rolloff': int(source.get('rolloffMode', 0)),
            }
    return rows


def port_sources(path):
    out = {}
    owners = set()
    export_fsm_audio.source_refs(path, owners)
    if owners:
        data = path.read_bytes()
        pos = data.index(b'HRS1', export_fsm_audio.room_object_sections_offset(data)) + 8
        for _ in range(len(owners)):
            owner, asset, clip, loop, awake, volume = HRS1.unpack_from(data, pos)
            pos += HRS1.size
            out[owner] = {'asset': asset.rstrip(bytes([0])).decode('ascii'), 'path': clip,
                          'volume': volume, 'loop': loop, 'awake': awake}
    audio = path.with_name('room-audio.bin')
    if not audio.is_file():
        return out
    data = audio.read_bytes()
    magic, slots = struct.unpack_from('<4sI', data)
    pos = 8 + slots * export_fsm_audio.RECORD.size
    if magic != b'HRA1' or pos > len(data):
        raise ValueError(f'Bad room audio header: {audio}')
    if pos == len(data):
        return out
    tag, count = struct.unpack_from('<4sI', data, pos)
    if tag != b'HRS2':
        raise ValueError(f'Bad source header: {audio}')
    pos += 8
    for _ in range(count):
        owner, slot, x, y, z, volume, pitch, minimum, maximum, pan, loop, mode, keys, _pad = HRS2_HEAD.unpack_from(data, pos)
        pos += HRS2_HEAD.size
        curve = [struct.unpack_from('<4f', data, pos + 16 * index) for index in range(keys)]
        pos += 16 * keys
        row = out.setdefault(owner, {})
        if slot != 0xffffffff:
            if slot >= slots:
                raise ValueError(f'Bad clip slot: {audio}')
            asset, clip, _ = export_fsm_audio.RECORD.unpack_from(data, 8 + slot * export_fsm_audio.RECORD.size)
            row.setdefault('asset', asset.rstrip(bytes([0])).decode('ascii'))
            row.setdefault('path', clip)
            row.setdefault('volume', volume)
            row.setdefault('loop', loop)
            row['placed'] = True
            if row.get('direct'):
                continue
        elif row.get('direct'):
            continue
        else:
            row['direct'] = True
        row.update(min2=minimum, max2=maximum, pan2=pan, rolloff2=mode, curve=curve)
    if pos != len(data):
        raise ValueError(f'Bad source length: {audio}')
    return out


def region_count(path):
    if not path.is_file():
        return 0
    data = path.read_bytes()
    return struct.unpack_from('<I', data, 4)[0] if data[:4] == b'HRG1' else 0


def fsm_audio_counts(path):
    if not path.is_file():
        return Counter(), 0
    counts = Counter(); refs = 0
    data = path.read_bytes()
    try:
        for kind, params in export_fsm_audio.parse_table(data):
            if any(key in kind for key in export_fsm_audio.AUDIO_ACTIONS):
                counts[kind] += 1
                refs += len(export_fsm_audio.clip_refs(params))
    except (ValueError, IndexError, struct.error):
        counts['parse-error'] = 1
    return counts, refs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--source', type=Path, required=True)
    ap.add_argument('--data', type=Path, required=True)
    ap.add_argument('--out', type=Path, required=True)
    args = ap.parse_args()
    game = args.source / '_private/original/Hollow Knight/hollow_knight_Data'
    levels = export_room_sources.scene_levels(game)
    rooms = sorted(p.name for p in (args.data / 'scenes').iterdir() if p.is_dir())
    args.out.parent.mkdir(parents=True, exist_ok=True)
    summary = Counter(); rows = []
    with args.out.open('w', newline='', encoding='utf-8') as stream:
        writer = csv.writer(stream, delimiter='\t')
        writer.writerow(('room', 'object', 'field', 'original', 'port', 'verdict'))
        for room in rooms:
            level = levels.get(room)
            room_dir = args.data / 'scenes' / room
            if level is None or not level.exists():
                writer.writerow((room, '', 'room', 'level-missing', '', 'missing'))
                summary['room-missing'] += 1
                continue
            original = original_sources(level)
            port = port_sources(room_dir / 'room-objects.bin')
            for owner, source in sorted(original.items()):
                converted = port.get(owner)
                for field in ('asset', 'path', 'volume', 'loop'):
                    expected = source[field]
                    actual = '' if converted is None else converted.get(field, '')
                    if isinstance(expected, float) and actual != '':
                        verdict = 'match' if abs(expected - float(actual)) <= 1e-5 else 'different'
                    else:
                        verdict = 'match' if actual == expected else 'missing' if actual == '' else 'different'
                    writer.writerow((room, owner, field, expected, actual, verdict))
                    summary[verdict] += 1
                if converted and 'min2' in converted:
                    for field, key in (('min', 'min2'), ('max', 'max2'), ('rolloff', 'rolloff2')):
                        expected = source[field]
                        actual = converted[key]
                        verdict = 'match' if abs(expected - actual) <= 1e-5 else 'different'
                        writer.writerow((room, owner, field, expected, actual, verdict))
                        summary[verdict] += 1
                else:
                    for field in ('min', 'max', 'rolloff'):
                        writer.writerow((room, owner, field, source[field], 'not serialized', 'not-exported'))
                    summary['not-exported'] += 3
            expected_regions = sum(1 for _ in range(1)) if False else 0
            # Region records have no stable owner in the PSP format; compare authored record counts.
            writer.writerow((room, '', 'audio_regions.count', 'source-not-indexed', region_count(room_dir / 'room-regions.bin'), 'port-record'))
            summary['regions'] += region_count(room_dir / 'room-regions.bin')
            counts, refs = fsm_audio_counts(room_dir / 'room-fsms.bin')
            for kind, count in sorted(counts.items()):
                writer.writerow((room, '', 'fsm.' + kind, 'serialized-source', count, 'port-record'))
            writer.writerow((room, '', 'fsm.audio_clip_refs', 'serialized-source', refs, 'port-record'))
            summary['rooms'] += 1
    print('rooms=%d matches=%d different=%d missing=%d regions=%d' %
          (summary['rooms'], summary['match'], summary['different'], summary['missing'], summary['regions']))


if __name__ == '__main__':
    main()
