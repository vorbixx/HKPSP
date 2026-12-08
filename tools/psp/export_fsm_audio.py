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

RECORD = struct.Struct('<40sII')
BANK = 256
AUDIO_ACTIONS = ('Audio', 'ForceHeroFootstepSound')


def parse_table(data):
    """(action type, params) of every action in an HRF1/HFT1 table (tools/psp/compile_fsm_table.py)."""
    if data[:4] == b'HRF1':
        n = struct.unpack_from('<I', data, 4)[0]
        data = data[8 + 4 * n:]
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
    return [(strings[t], value(off)[0]) for t, _, off in actions]


def clip_refs(params):
    """(asset or None, path id) for every object reference under a key naming an audio clip."""
    found = []

    def walk(v, key):
        if isinstance(v, dict):
            if 'go' in v and 'clip' in key.lower():
                found.append((v.get('asset'), int(v['go'])))
                return
            for k, x in v.items():
                walk(x, key if k == 'value' else k)
        elif isinstance(v, list):
            for x in v:
                walk(x, key)
    walk(params, '')
    return found


def table_refs(path, home=None):
    """home: the asset file a bare reference (FileID 0) lives in, when the whole table comes from one file
    (knight-fsms.bin: the Knight prefab in resources.assets)."""
    named, unresolved = set(), 0
    for kind, params in parse_table(path.read_bytes()):
        if any(k in kind for k in AUDIO_ACTIONS):
            for asset, pid in clip_refs(params):
                asset = asset or home
                if asset:
                    named.add((asset, pid))
                else:
                    unresolved += 1
    return named, unresolved


def source_refs(path):
    """(asset, path id) of the AudioSource clips in a room-objects.bin 'HRS1' section (tools/psp/export_room_sources.py):
    AudioPlayInState plays them, so they belong to the room's clips."""
    if not path.is_file():
        return set()
    blob = path.read_bytes()
    if blob[:4] != b'HRO2':
        return set()
    at, end, refs = 8 + 76 * struct.unpack_from('<I', blob, 4)[0], len(blob), set()
    i = blob.find(b'HRS1', at)
    if i < 0:
        return refs
    for j in range(struct.unpack_from('<I', blob, i + 4)[0]):
        _, asset, pid, _, _, _ = struct.unpack_from('<I32sIBBxxf', blob, i + 8 + 48 * j)
        refs.add((asset.rstrip(b'\0').decode('ascii'), pid))
    return refs


def write_records(path, refs, index):
    path.parent.mkdir(parents=True, exist_ok=True)
    body = b''.join(RECORD.pack(a.encode('ascii'), pid, index[(a, pid)]) for a, pid in sorted(refs) if (a, pid) in index)
    path.write_bytes(b'HRA1' + struct.pack('<I', len(body) // RECORD.size) + body)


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

    common, common_unresolved = set(), 0
    for name, home in (('knight-fsms.bin', 'resources.assets'), ('global-fsms.bin', None)):
        if (args.tables / name).is_file():
            refs, bad = table_refs(args.tables / name, home)
            common |= refs
            common_unresolved += bad
    rooms = {}
    for table in sorted((args.tables / 'scenes').glob('*/room-fsms.bin')):
        named, bad = table_refs(table)
        rooms[table.parent.name] = (named | source_refs(table.parent / 'room-objects.bin'), bad)
    every = sorted(common | set().union(*(r for r, _ in rooms.values())))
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

    resident = {(r['asset'], r['path_id']): r['resident_bytes'] for r in rows if 'clip' in r}
    write_records(args.out / 'fsm-audio-common.bin', common, index)
    summary = {}
    for scene, (refs, bad) in rooms.items():
        write_records(args.out / 'scenes' / scene / 'room-audio.bin', refs, index)
        summary[scene] = dict(clips=sum(1 for r in refs if r in index), unresolved=bad,
                              resident_bytes=sum(resident.get(r, 0) for r in refs))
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
