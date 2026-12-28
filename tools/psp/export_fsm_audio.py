"""Export the AudioClips the original PlayMaker FSMs play (rooms, Knight, global prefabs) as PSP HPA1 clips.

The FSM tables carry each clip as {go: path id, asset: file} (include/fsm_audio.hpp); a room's AudioSource clips come
from its room-objects.bin 'HRS1' section (AudioPlayInState). This tool collects them
from the compiled tables, decodes the original clips from the Steam files (read only), resamples them to the
PSP rate and writes:

    <out>/rooms/fsm-audio-<n>/audio.pak   HPK1 banks of at most 256 clips (f<index>.pcm), the format AudioClip::load reads
    <out>/fsm-audio-common.bin       clips of knight-fsms.bin and global-fsms.bin (always loaded)
    <out>/scenes/<Scene>/room-audio.bin  clips of that room's room-fsms.bin
    <out>/fsm-audio-manifest.json   per-room counts, PCM bytes and unresolved references

Record file (HRA1): <4s I> magic, count; count x <40s I I> asset name (NUL padded), path id, clip index.
A reference without an asset name (a template's own file) cannot be resolved from the table; it is counted
under "unresolved" and plays nothing until the FSM exporter names it.

    python -I tools/psp/export_fsm_audio.py --tables <data dir> --game <hollow_knight_Data> --out <data dir>
"""
import argparse
import collections
import json
import shutil
import struct
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import transcode_audio as ta  # noqa: E402
import export_room_sources as sources  # noqa: E402
from transcode_room import fsm_clip_sprites  # noqa: E402

RECORD = struct.Struct('<40sII')
BANK = 256
AUDIO_ACTIONS = ('Audio', 'ForceHeroFootstepSound')


def parse_table(data, *, enabled_only=False, direct=None):
    """(action type, params) of every action in an HRF1/2/3 HFT1 table."""
    if data[:4] in (b'HRF1', b'HRF2', b'HRF3'):
        n = struct.unpack_from('<I', data, 4)[0]
        if direct is not None:
            owners = struct.unpack_from(f'<{n}I', data, 8)
        header = 8 + 4 * n
        if data[:4] == b'HRF2':
            disabled = struct.unpack_from('<I', data, header)[0]
            header += 4 + 4 * disabled
        elif data[:4] == b'HRF3':
            disabled = struct.unpack_from('<I', data, header)[0]
            header += 4 + 36 * disabled
        data = data[header:]
    if data[:4] != b'HFT1':
        raise ValueError('not an HFT1 table')
    _, ns, nf, nst, ntr, nact, nval = struct.unpack_from('<7I', data, 4)
    pos = 32
    offsets = struct.unpack_from(f'<{ns}I', data, pos)
    pos += 4 * ns
    blob = pos
    strings = [data[blob + o:data.index(b'\0', blob + o)].decode('utf-8', 'replace') for o in offsets]
    pos = (data.index(b'\0', blob + offsets[-1]) + 1) if offsets else pos
    pos += -pos % 4
    machines = pos
    pos += nf * 16 + nst * 12 + ntr * 4
    actions = [struct.unpack_from('<HBxI', data, pos + 8 * i) for i in range(nact)]
    values = data[pos + 8 * nact:pos + 8 * nact + nval]

    def value(p):
        tag = values[p]
        p += 1
        if tag in (0, 1, 2):
            return (None, False, True)[tag], p
        if tag == 3:
            return struct.unpack_from('<f', values, p)[0], p + 4
        if tag == 4:
            return struct.unpack_from('<i', values, p)[0], p + 4
        if tag == 5:
            return strings[struct.unpack_from('<H', values, p)[0]], p + 2
        n = struct.unpack_from('<H', values, p)[0]
        p += 2
        if tag == 6:
            out = []
            for _ in range(n):
                x, p = value(p)
                out.append(x)
            return out, p
        if tag == 7:
            out = {}
            for _ in range(n):
                key = strings[struct.unpack_from('<H', values, p)[0]]
                out[key], p = value(p + 2)
            return out, p
        raise ValueError(f'value tag {tag}')
    if direct is not None:
        for index, owner in enumerate(owners):
            first, count = struct.unpack_from('<HH', data, machines + index * 16 + 4)
            for state in range(first, first + count):
                start, size = struct.unpack_from('<HH', data, machines + nf * 16 + state * 12 + 6)
                for kind, enabled, offset in actions[start:start + size]:
                    if not enabled or strings[kind] not in ('AudioPlay', 'AudioPlaySimple', 'AudioPlayV2', 'AudioPlayRandom'):
                        continue
                    params = value(offset)[0]
                    if strings[kind] != 'AudioPlayRandom' and not params.get('oneShotClip'):
                        continue
                    target = params.get('gameObject') or {}
                    direct.add(owner if target.get('owner') else target.get('go', 0))
        return []
    return [(strings[kind], value(offset)[0]) for kind, enabled, offset in actions
            if enabled or not enabled_only]


def clip_refs(params, assets=None):
    """(asset or None, path id) for every object reference under a key naming an audio clip."""
    found = []

    def walk(v, key):
        if isinstance(v, dict):
            if 'go' in v and 'clip' in key.lower():
                asset = v.get('asset')
                if not asset and assets:
                    asset = assets.get(int(v.get('file') or 0))
                found.append((asset, int(v['go'])))
                return
            for k, x in v.items():
                walk(x, key if k == 'value' else k)
        elif isinstance(v, list):
            for x in v:
                walk(x, key)
    walk(params, '')
    return found


def table_refs(path, home=None, assets=None):
    """home: the asset file a bare reference (FileID 0) lives in, when the whole table comes from one file
    (knight-fsms.bin: the Knight prefab in resources.assets)."""
    named, unresolved = set(), 0
    for kind, params in parse_table(path.read_bytes()):
        if any(k in kind for k in AUDIO_ACTIONS):
            for asset, pid in clip_refs(params, assets):
                asset = asset or home
                if asset:
                    named.add((asset, pid))
                else:
                    unresolved += 1
    return named, unresolved


def room_object_sections_offset(blob):
    record_size = {b'HRO2': 76, b'HRO3': 84}.get(blob[:4])
    if len(blob) < 8 or record_size is None:
        return None
    offset = 8 + record_size * struct.unpack_from('<I', blob, 4)[0]
    return offset if offset <= len(blob) else None


def joined_sources(scene, levels, records, entries):
    import additive_levels
    missing = records.keys() - {owner for ref, owner, _, _ in entries if ref is None}
    if not missing:
        return []
    level = levels.get(scene + '_boss')
    if level is None:
        names = additive_levels.ADDITIVE.get(scene, ())
        if len(names) != 1:
            raise ValueError(f'{scene}: no additive level for {sorted(missing)}')
        level = levels[scene].with_name(names[0])
    import UnityPy
    env = UnityPy.load(str(level))
    asset = next(iter(env.files.values()))
    candidates = {}
    for obj in asset.objects.values():
        if obj.type.name != 'AudioSource':
            continue
        source = obj.read_typetree()
        clip = source.get('m_audioClip') or {}
        if not clip.get('m_PathID'):
            clip = source.get('m_Resource') or {}
        if not clip.get('m_PathID'):
            continue
        file_id = clip['m_FileID']
        name = Path(asset.externals[file_id - 1].path).name if file_id else level.name
        key = (name, clip['m_PathID'], source['Loop'], source['m_PlayOnAwake'], source['m_Volume'])
        candidates.setdefault(key, {})[source['m_GameObject']['m_PathID']] = source
    offsets = set.intersection(*[{owner - local for local in candidates.get(records[owner], {}) if local < owner}
                                 for owner in missing])
    if len(offsets) != 1:
        raise ValueError(f'{scene}: ambiguous additive audio offsets {offsets}')
    base = offsets.pop()
    return [(None, owner, (0, 0, 0), candidates[records[owner]][owner - base]) for owner in sorted(missing)]


def source_refs(path, owners=None, records=None):
    """(asset, path id) of the AudioSource clips in a room-objects.bin 'HRS1' section (tools/psp/export_room_sources.py):
    AudioPlayInState plays them, so they belong to the room's clips."""
    if not path.is_file():
        return set()
    blob = path.read_bytes()
    at = room_object_sections_offset(blob)
    if at is None:
        return set()
    end, refs = len(blob), set()
    i = blob.find(b'HRS1', at)
    if i >= 0:
        for j in range(struct.unpack_from('<I', blob, i + 4)[0]):
            owner, asset, pid, loop, awake, volume = sources.SOURCE.unpack_from(blob, i + 8 + sources.SOURCE.size * j)
            if records is not None:
                records[owner] = (asset.rstrip(bytes(1)).decode('ascii'), pid, loop, awake, volume)
            if owners is not None:
                owners.add(owner)
            refs.add((asset.rstrip(b'\0').decode('ascii'), pid))
    i = blob.rfind(b'HRI2', at)
    if i >= 0 and i + 8 <= end:
        count = struct.unpack_from('<I', blob, i + 4)[0]
        section_end = i + 8 + count * 292
        if count and (section_end == end or blob[section_end:section_end + 4] == b'HSM2'):
            for j in range(count):
                for offset in (16, 244):
                    asset, pid = struct.unpack_from('<32sI', blob, i + 8 + 292 * j + offset)
                    if pid:
                        refs.add((asset.rstrip(b'\0').decode('ascii'), pid))
    return refs


def bridge_audio_refs(blob):
    start = room_object_sections_offset(blob)
    if start is None:
        return set()
    offset = blob.find(b'HBR4', start)
    stride = 28 if offset >= 0 else 24
    if offset < 0:
        offset = blob.find(b'HBR3', start)
    if offset < 0 or offset + 8 > len(blob):
        return set()
    count = struct.unpack_from('<I', blob, offset + 4)[0]
    offset += 8
    refs = set()
    for _ in range(count):
        if offset + 96 > len(blob):
            return set()
        sections = struct.unpack_from('<I', blob, offset + 8)[0]
        asset, path = struct.unpack_from('<32sI', blob, offset + 44)
        if path:
            refs.add((asset.rstrip(b'\0').decode('ascii'), path))
        offset += 96 + stride * sections
    return refs if offset <= len(blob) else set()


def platform_audio_refs(blob, tag):
    start = room_object_sections_offset(blob)
    if start is None:
        return set()
    offset = blob.find(tag, start)
    if offset < 0 or offset + 8 > len(blob):
        return set()
    count = struct.unpack_from('<I', blob, offset + 4)[0]
    offset += 8
    if count > (len(blob) - offset) // 48:
        return set()
    return {(asset.rstrip(b'\0').decode('ascii'), pid) for _, _, pid, asset, _ in
            struct.iter_unpack('<III32sf', blob[offset:offset + 48 * count])}
def pooled_impact_refs(path):
    if not path.is_file():
        return set()
    data = path.read_bytes()
    if data[:4] != b'HRS1':
        raise ValueError(f'Invalid spawn table: {path}')
    offset = 8 + 56 * struct.unpack_from('<I', data, 4)[0]
    sizes = {b'HRPV': 88, b'HRPD': 148, b'HRPS': 12, b'HRPE': 80, b'HRPO': 32}
    while offset < len(data):
        tag, count = struct.unpack_from('<4sI', data, offset)
        start = offset + 8
        offset = start + sizes[tag] * count
        if offset > len(data):
            raise ValueError(f'Truncated spawn table: {path}')
        if tag == b'HRPE':
            refs = set()
            for index in range(count):
                asset, path_id = struct.unpack_from('<48sI', data, start + 80 * index + 28)
                if path_id:
                    refs.add((asset.split(b'\0', 1)[0].decode('ascii'), path_id))
            return refs
    return set()


def write_records(path, refs, index, placed=()):
    path.parent.mkdir(parents=True, exist_ok=True)
    slots = sorted(refs.intersection(index))
    body = b''.join(RECORD.pack(a.encode('ascii'), pid, index[(a, pid)]) for a, pid in slots)
    extra = sources.placed_section(placed, {ref: i for i, ref in enumerate(slots)})
    path.write_bytes(b'HRA1' + struct.pack('<I', len(slots)) + body + extra)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--tables', type=Path, required=True, help='data dir with knight-fsms.bin and scenes/*/room-fsms.bin')
    ap.add_argument('--game', type=Path, required=True, help='hollow_knight_Data (read only)')
    ap.add_argument('--out', type=Path, required=True)
    ap.add_argument('--ffmpeg', type=Path)
    ap.add_argument('--limit', type=int, default=0, help='convert at most this many clips (smoke runs)')
    args = ap.parse_args(argv)
    ffmpeg = args.ffmpeg or shutil.which('ffmpeg')
    if not ffmpeg:
        raise SystemExit('ffmpeg with libsoxr is required')

    common, common_unresolved = {("resources.assets", 1359)}, 0
    for name, home in (('knight-fsms.bin', 'resources.assets'), ('global-fsms.bin', None)):
        if (args.tables / name).is_file():
            refs, bad = table_refs(args.tables / name, home)
            common |= refs
            common_unresolved += bad
    levels = sources.scene_levels(args.game)
    def external_assets(level):
        import UnityPy
        env = UnityPy.load(str(level))
        scene = next(iter(env.files.values()))
        return {index + 1: Path(external.path).name for index, external in enumerate(scene.externals)}

    rooms = {}
    for table in sorted((args.tables / 'scenes').glob('*/room-fsms.bin')):
        level = levels.get(table.parent.name)
        named, bad = table_refs(table, level.name if level else None, external_assets(level) if level else None)
        rooms[table.parent.name] = (named | source_refs(table.parent / 'room-objects.bin') |
                                    pooled_impact_refs(table.parent / 'room-spawns.bin'), bad)
    for table in sorted((args.tables / 'scenes').glob('*/room-objects.bin')):
        blob = table.read_bytes()
        refs = platform_audio_refs(blob, b'HDQ1') | platform_audio_refs(blob, b'HFQ1') | bridge_audio_refs(blob)
        if table.parent.name not in rooms:
            refs |= source_refs(table)
        if refs:
            rooms.setdefault(table.parent.name, (set(), 0))[0].update(refs)
    for bank in sorted((args.tables / 'scenes').glob('*/room-fsm-anims.bin')):
        refs = set()
        fsm_clip_sprites(bank.read_bytes(), refs)
        if refs:
            rooms.setdefault(bank.parent.name, (set(), 0))[0].update(refs)
    every = sorted(common | set().union(*(r for r, _ in rooms.values())))
    placed, added = {}, {}
    for folder in sorted((args.tables / 'scenes').iterdir()):
        scene = folder.name
        if not folder.is_dir() or scene not in levels:
            continue
        direct = set()
        table = folder / 'room-fsms.bin'
        if table.exists():
            parse_table(table.read_bytes(), direct=direct)
        records = {}
        source_refs(folder / 'room-objects.bin', direct, records)
        entries = sources.placed_sources(levels[scene], direct)
        entries.extend(joined_sources(scene, levels, records, entries))
        if entries:
            refs, bad = rooms.setdefault(scene, (set(), 0))
            placed[scene] = entries
            added[scene] = {entry[0] for entry in entries if entry[0] is not None} - refs
            refs.update(added[scene])
    every.extend(sorted(set().union(*added.values()) - set(every)))
    if args.limit:
        every = every[:args.limit]

    import UnityPy
    envs, index, rows = {}, {}, []
    work = Path(tempfile.mkdtemp(prefix='fsm-audio-'))
    try:
        for n, (asset, pid) in enumerate(every):
            if asset not in envs:
                envs[asset] = next(iter(UnityPy.load(str(args.game / asset)).files.values())).objects
            obj = envs[asset].get(pid)
            if obj is None or obj.type.name != 'AudioClip':
                rows.append(dict(asset=asset, path_id=pid, error='not an AudioClip'))
                continue
            clip = obj.read()
            samples = clip.samples
            if len(samples) != 1:
                rows.append(dict(asset=asset, path_id=pid, name=clip.m_Name, error=f'{len(samples)} sample sets'))
                continue
            wav = work / 'clip.wav'
            wav.write_bytes(next(iter(samples.values())))
            rate, channels, frames, pcm = ta.read_source(wav)
            converted, peak, scale, _ = ta.resample(pcm, rate, channels, ffmpeg)
            frames_out = len(converted) // (2 * channels)
            k = len(index)
            bank = args.out / 'rooms' / f'fsm-audio-{k // BANK}'
            bank.mkdir(parents=True, exist_ok=True)
            (bank / f'f{k:04d}.pcm').write_bytes(ta.encode(channels, frames_out, 0, 1., 1., converted))
            index[(asset, pid)] = k
            rows.append(dict(asset=asset, path_id=pid, name=clip.m_Name, clip=k, channels=channels, rate_in=rate,
                             frames=frames_out, resident_bytes=ta.resident_frames(frames_out, 0) * channels * 2,
                             attenuation=scale))
            if n % 50 == 0:
                print(f'{n}/{len(every)} clips', flush=True)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    for bank in sorted((args.out / 'rooms').glob('fsm-audio-*')):
        names = sorted(p.name for p in bank.glob('f*.pcm'))
        ta.pack_bank(bank, names)
        for name in names:
            (bank / name).unlink()
    # One file for all banks (AudioClip::load): the console may keep about ten files open.
    joined = args.out / 'rooms' / 'fsm-audio-all'
    joined.mkdir(parents=True, exist_ok=True)
    banks = sorted((args.out / 'rooms').glob('fsm-audio-[0-9]*'), key=lambda p: int(p.name.rsplit('-', 1)[1]))
    with open(joined / 'audio.pak', 'wb') as out:
        for bank in banks:
            with open(bank / 'audio.pak', 'rb') as source:
                shutil.copyfileobj(source, out, 1 << 20)
    for bank in banks:
        (bank / 'audio.pak').unlink()
        bank.rmdir()

    resident = {(r['asset'], r['path_id']): r['resident_bytes'] for r in rows if 'clip' in r}
    short_heads = {(row['asset'], row['path_id']): ta.resident_frames(row['frames'], 0, ta.RATE * 60 // 1000)
                   * row['channels'] * 2 for row in rows if 'clip' in row}
    write_records(args.out / 'fsm-audio-common.bin', common, index)
    summary = {}
    for scene, (refs, bad) in rooms.items():
        write_records(args.out / 'scenes' / scene / 'room-audio.bin', refs, index, placed.get(scene, ()))
        sizes = {ref: short_heads[ref] for ref in refs if ref in short_heads}
        summary[scene] = dict(clips=sum(1 for r in refs if r in index), unresolved=bad,
                              resident_bytes=sum(resident.get(r, 0) for r in refs),
                              added_clips=len(added.get(scene, set()).intersection(index)),
                              psp1000_before=sum(size for ref, size in sizes.items() if ref not in added.get(scene, ())),
                              psp1000_after=sum(sizes.values()))
    manifest = dict(clips=len(index), errors=[r for r in rows if 'error' in r],
                    common=dict(clips=sum(1 for r in common if r in index), unresolved=common_unresolved,
                                resident_bytes=sum(resident.get(r, 0) for r in common)),
                    rooms=summary, clip_rows=rows)
    (args.out / 'fsm-audio-manifest.json').write_text(json.dumps(manifest, indent=1))
    worst = sorted(summary.items(), key=lambda kv: -kv[1]['resident_bytes'])[:5]
    print(json.dumps(dict(clips=len(index), errors=len(manifest['errors']), common=manifest['common'],
                          unresolved_rooms=sum(1 for s in summary.values() if s['unresolved']),
                          worst_rooms=worst)))


if __name__ == '__main__':
    main()
