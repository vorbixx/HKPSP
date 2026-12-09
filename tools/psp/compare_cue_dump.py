"""Compare a PSP mixer dump (test-mode.cfg pcm_dump, out/mix.pcm) with the music cue built from its original clips.

The reference is each enabled channel's original AudioClip (the cue bank's stems: tools/psp/export_music_cues.py,
resampled to 32 kHz, unit gain) at its music mixer group level under a snapshot (default Normal 3855: Main and Sub
0 dB, Main Alt / Action / Tension / Extra -60 dB), all channels started together as AudioManager.ApplyMusicCue does.
Per channel at a level above -40 dB it reports the lag that best aligns the dump with that stem alone: equal lags mean
the stems play in phase. For the summed reference it reports the lag, the correlation and the fitted gain (the
port's mix headroom). The dump also holds the area's other sounds (atmosphere, hero), which lower the correlation.

This is not an original-player capture: none is available in the repository (docs/audio-acceptance.md).

    python -I tools/psp/compare_cue_dump.py <mix.pcm> --cues <music-cues dir> --data <data dir> --cue <asset>:<path>
        [--start-seconds 2] [--seconds 8]
"""
import argparse
import json
import struct
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools/psp')]
RATE = 32000
NORMAL_DB = {'Main': 0, 'MainAlt': -60, 'Action': -60, 'Sub': 0, 'Tension': -60, 'Extra': -60}
CHANNELS = ('Main', 'MainAlt', 'Action', 'Sub', 'Tension', 'Extra')


def stem(path, frames):
    """First `frames` stereo frames of a bank entry (rooms/music-cues/f<k>.pcm) or area stream, as float mono."""
    import transcode_audio as ta
    pak = path.parent / 'audio.pak'
    blob = pak.read_bytes()
    _, _, count, _ = ta.PACK_HEADER.unpack_from(blob)
    for i in range(count):
        name, offset, size = ta.PACK_ENTRY.unpack_from(blob, ta.PACK_HEADER.size + i * ta.PACK_ENTRY.size)
        if name.rstrip(b'\0').decode() == path.name:
            channels, total, _, gain, _, pcm = ta.decode(blob[offset:offset + size])
            a = np.frombuffer(pcm, '<i2').astype(np.float64).reshape(-1, channels).mean(axis=1) * gain
            return np.pad(a[:frames], (0, max(0, frames - len(a))))
    raise SystemExit(f'{path.name} not in {pak}')


def lag(ref, sig, limit):
    """Best lag (frames, sig later than ref positive) within +-limit, and the normalised correlation there."""
    n = 1 << int(np.ceil(np.log2(len(ref) + len(sig))))
    c = np.fft.irfft(np.fft.rfft(sig, n) * np.conj(np.fft.rfft(ref, n)), n)
    c = np.concatenate([c[-limit:], c[:limit + 1]])
    k = int(np.argmax(c)) - limit
    r, s = (ref, sig[k:]) if k >= 0 else (ref[-k:], sig)
    m = min(len(r), len(s))
    return k, float(np.dot(r[:m], s[:m]) / (np.linalg.norm(r[:m]) * np.linalg.norm(s[:m]) + 1e-9))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('dump', type=Path)
    ap.add_argument('--cues', type=Path, required=True, help='exported cue folder (music-cues.bin, audio.pak)')
    ap.add_argument('--data', type=Path, required=True, help='data root for area streams (rooms/<area>/audio.pak)')
    ap.add_argument('--cue', required=True, help='<asset>:<path id>')
    ap.add_argument('--start-seconds', type=float, default=2.0, help='cue frame / 30 (test-mode music_cue: frame 60)')
    ap.add_argument('--seconds', type=float, default=8.0)
    a = ap.parse_args(argv)
    asset, path = a.cue.split(':'); path = int(path)
    j = json.loads((a.cues / 'music-cues.json').read_text())
    cue = next(c for c in j['cues'] if c['asset'] == asset and c['path'] == path)
    files = {(s['asset'], s['path']): s['file'] for s in j['stems']}
    dump = np.frombuffer(a.dump.read_bytes(), '<i2').astype(np.float64).reshape(-1, 2).mean(axis=1)
    start, frames = int(a.start_seconds * RATE), int(a.seconds * RATE)
    sig = dump[start:start + frames + RATE]
    ref, rows = np.zeros(frames), []
    for name, ch in zip(CHANNELS, cue['channels']):
        if not ch['clip']:
            continue
        f = files[tuple(ch['clip'])]
        where = a.cues / Path(f).name if f.startswith('rooms/music-cues/') else next(a.data.glob(f'rooms/*/{f}'), None)
        if where is None:
            raise SystemExit(f'{f}: not found under {a.data}/rooms')
        s = stem(where, frames) * 10 ** (NORMAL_DB[name] / 20)
        ref += s
        if NORMAL_DB[name] > -40:
            rows.append((name, f, *lag(s, sig, RATE // 2)))
    k, r = lag(ref, sig, RATE // 2)
    seg = sig[max(k, 0):max(k, 0) + frames]; rr = ref[:len(seg)]
    gain = float(np.dot(rr, seg) / np.dot(rr, rr))
    print(f"{cue['name']}: summed reference lag {k} frames ({k / RATE * 1000:.1f} ms after {a.start_seconds} s), "
          f"correlation {r:.3f}, fitted gain {20 * np.log10(abs(gain)):.2f} dB")
    for name, f, lk, rk in rows:
        print(f'  {name:<7} {f:<28} lag {lk} frames, correlation {rk:.3f}')


if __name__ == '__main__':
    main()
