"""Experimental, off by default: regroup a room's static sprites onto texture pages by draw order.

Sprites drawn one after another are put on the same 512x512 page, so the PSP changes texture (and CLUT) less often
while drawing the room. Weights come from the room table's own draw list (consecutive draws), no route trace needed.
Measured 2026-12-14 on King's Pass (PSP-1000): route page switches 417,096 -> 205,301, 13 -> 12 pages, and the same
or slightly less frame work than the trace-based layout. Each new page is re-quantized to one 256-colour CLUT, so
pixels change slightly (King's Pass: premultiplied max error median 8, p95 18, max 44); check rooms by eye.

    python -I tools/psp/regroup_pages.py <data dir> --output <new dir> [--rooms Tutorial_01 Crossroads_01 ...] [--jobs N]
    python -I tools/psp/regroup_pages.py <staged data dir> --in-place      (build staging, tools/psp/stage-data.ps1)

<new dir> must not exist. It becomes a hard-link mirror of <data dir>; only the regrouped rooms' page files,
static-room-visual.bin and page manifests are written as new files, so <data dir> is never modified.
Tutorial_01 is the data root (static-room-*.bin, room-pages-startup.txt); other rooms are rooms/<scene>/.
Only PSR1 version 1 tables are handled; others are reported and left alone. regroup-report.json lists every room.
Tutorial_01 also has a byte-identical copy in rooms/Tutorial_01/ (used when the room is entered again); both copies
and both manifests are rewritten; the root textures.pak is rebuilt.
"""
from __future__ import annotations

import argparse
import collections
import json
import os
import struct
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import transcode_room as room  # noqa: E402

P = 512
PAD = 1


def room_dir(data: Path, scene: str) -> Path:
    return data if scene == 'Tutorial_01' else data / 'rooms' / scene


def targets(data: Path, scene: str):
    """(folder, manifest, page prefix in the manifest) for every copy of the room."""
    nested = (data / 'rooms' / scene, data / 'rooms' / scene / 'room-pages.txt', f'rooms/{scene}/static-room-page-')
    if scene != 'Tutorial_01':
        return [nested]
    root = (data, data / 'room-pages-startup.txt', 'static-room-page-')
    return [root] + ([nested] if (nested[0] / 'static-room-visual.bin').is_file() else [])


def switches(order, page):
    total, prev = 0, None
    for i in order:
        p = page[i]
        if prev is not None and p != prev:
            total += 1
        prev = p
    return total


def regroup(src: Path, out: Path):
    """Regroup one room folder into out (an existing empty folder). Returns a report dict."""
    import numpy as np
    from PIL import Image
    raw = (src / 'static-room-visual.bin').read_bytes()
    if raw[:4] != b'PSR1':
        return {'skipped': 'not PSR1'}
    version, size, count, n, draws, _grass = struct.unpack_from('<6I', raw, 4)
    if version != 1 or size != P:
        return {'skipped': f'PSR1 version {version} size {size}'}
    recs = [list(struct.unpack_from('<5I4f', raw, 28 + 36 * i)) for i in range(n)]
    order = [struct.unpack_from('<I', raw, 28 + 36 * n + 72 * k)[0] for k in range(draws)]
    pages = []
    for p in range(count):
        h = (src / f'static-room-page-{p}.hpt').read_bytes()
        if h[:4] != b'HPT1' or len(h) != 16 + 1024 + P * P:
            return {'skipped': f'page {p} is not a 512x512 HPT1'}
        clut = np.frombuffer(h[16:1040], np.uint8).reshape(256, 4)
        pages.append(clut[np.frombuffer(room.unswizzle(h[1040:], P, P), np.uint8).reshape(P, P)])
    sizes = [(r[3], r[4]) for r in recs]

    def fits(members):
        if sum((sizes[i][0] + 2) * (sizes[i][1] + 2) for i in members) > 0.97 * P * P:
            return False
        _, c = room._pack_order([sizes[i] for i in members],
                                sorted(range(len(members)), key=lambda j: (-sizes[members[j]][1], -sizes[members[j]][0])), P, PAD)
        return c == 1

    trans = collections.Counter()
    prev = None
    for i in order:
        if prev is not None and prev != i:
            trans[(min(prev, i), max(prev, i))] += 1
        prev = i
    clusters = {i: [i] for i in range(n)}
    owner = list(range(n))
    failed = set()
    while True:
        weights = collections.Counter()
        for (x, y), c in trans.items():
            cx, cy = owner[x], owner[y]
            if cx != cy:
                weights[(min(cx, cy), max(cx, cy))] += c
        merged = False
        for (x, y), _ in weights.most_common():
            key = (x, y, len(clusters[x]), len(clusters[y]))
            if key in failed:
                continue
            if fits(clusters[x] + clusters[y]):
                clusters[x] += clusters.pop(y)
                for i in clusters[x]:
                    owner[i] = x
                merged = True
                break
            failed.add(key)
        if not merged:
            break
    final = []
    for group in sorted(clusters.values(), key=lambda g: -sum(sizes[i][0] * sizes[i][1] for i in g)):
        for page in final:
            if fits(page + group):
                page += group
                break
        else:
            final.append(list(group))
    before = switches(order, [r[0] for r in recs])
    new_page = [0] * n
    for p, group in enumerate(final):
        for i in group:
            new_page[i] = p
    after = switches(order, new_page)
    report = {'pages_before': count, 'pages_after': len(final), 'sprites': n, 'draws': draws,
              'switches_before': before, 'switches_after': after}
    if len(final) > count or after >= before:
        report['kept'] = 'no gain'
        return report
    placed = [None] * n
    errors = []
    for p, group in enumerate(final):
        order_in_page = sorted(range(len(group)), key=lambda j: (-sizes[group[j]][1], -sizes[group[j]][0]))
        places, c = room._pack_order([sizes[i] for i in group], order_in_page, P, PAD)
        assert c == 1
        canvas = np.zeros((P, P, 4), np.uint8)
        for j, i in enumerate(group):
            _, x, y = places[j]
            r = recs[i]
            ys = np.clip(np.arange(r[2] - PAD, r[2] + r[4] + PAD), 0, P - 1)
            xs = np.clip(np.arange(r[1] - PAD, r[1] + r[3] + PAD), 0, P - 1)
            crop = pages[r[0]][np.ix_(ys, xs)]
            canvas[y - PAD:y - PAD + crop.shape[0], x - PAD:x - PAD + crop.shape[1]] = crop
            placed[i] = (p, x, y)
        q = room.quantize_page(Image, Image.fromarray(canvas, 'RGBA'))
        palette = bytes(q.getpalette(rawmode='RGBA') or [])
        palette += bytes(1024 - len(palette))
        (out / f'static-room-page-{p}.hpt').write_bytes(room.hpt1(P, P, palette, q.tobytes()))
        clut = np.frombuffer(palette, np.uint8).reshape(256, 4)
        index = np.frombuffer(q.tobytes(), np.uint8).reshape(P, P)
        for j, i in enumerate(group):
            _, x, y = places[j]
            r = recs[i]
            a = clut[index[y:y + r[4], x:x + r[3]]].astype(int)
            b = pages[r[0]][r[2]:r[2] + r[4], r[1]:r[1] + r[3]].astype(int)
            pre = lambda t: np.concatenate([t[..., :3] * t[..., 3:] // 255, t[..., 3:]], -1)  # noqa: E731
            errors.append(int(np.abs(pre(a) - pre(b)).max()))
    table = bytearray(raw)
    struct.pack_into('<I', table, 12, len(final))
    for i, (p, x, y) in enumerate(placed):
        r = recs[i]
        struct.pack_into('<5I4f', table, 28 + 36 * i, p, x, y, r[3], r[4], *r[5:])
    assert table[28 + 36 * n:] == raw[28 + 36 * n:]
    (out / 'static-room-visual.bin').write_bytes(bytes(table))
    errors.sort()
    report.update(kept='regrouped', error_median=errors[len(errors) // 2], error_p95=errors[int(len(errors) * .95)],
                  error_max=errors[-1])
    return report


def work(args):
    data, output, scene = args
    src = room_dir(data, scene)
    staging = output / '.regroup' / scene
    staging.mkdir(parents=True, exist_ok=True)
    try:
        return scene, regroup(src, staging)
    except Exception as error:  # one bad room must not stop the batch
        return scene, {'skipped': f'{type(error).__name__}: {error}'}


def replace(path: Path, data: bytes):
    """Write a new file at path without touching the hard-linked original."""
    if path.exists():
        path.unlink()
    path.write_bytes(data)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('data', type=Path)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--in-place', action='store_true', help='rewrite <data dir> itself (build staging only)')
    parser.add_argument('--rooms', nargs='*')
    parser.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) // 2))
    args = parser.parse_args(argv)
    if args.in_place == bool(args.output):
        parser.error('give exactly one of --output and --in-place')
    data = args.data.resolve()
    output = data if args.in_place else args.output.resolve()
    if not args.in_place and output.exists():
        parser.error('--output must not exist')
    scenes = args.rooms or (['Tutorial_01'] + sorted(p.name for p in (data / 'rooms').iterdir()
                                                     if p.name != 'Tutorial_01' and (p / 'static-room-visual.bin').is_file()))
    for root, dirs, files in ([] if args.in_place else os.walk(data)):
        target = output / Path(root).relative_to(data)
        target.mkdir(parents=True, exist_ok=True)
        for name in files:
            os.link(Path(root) / name, target / name)
    reports = {}
    with ProcessPoolExecutor(args.jobs) as pool:
        for scene, report in pool.map(work, [(data, output, s) for s in scenes]):
            reports[scene] = report
            if report.get('kept') == 'regrouped':
                staging = output / '.regroup' / scene
                for folder, manifest, prefix in targets(output, scene):
                    for old in folder.glob('static-room-page-*.hpt'):
                        old.unlink()
                    for name in sorted(os.listdir(staging)):
                        replace(folder / name, (staging / name).read_bytes())
                    if not manifest.is_file():
                        continue
                    lines = manifest.read_text(encoding='ascii').splitlines()
                    kept = [line for line in lines
                            if not (line.lstrip('?').startswith(prefix)
                                    and int(line.lstrip('?')[len(prefix):-4]) >= report['pages_after'])]
                    replace(manifest, ('\n'.join(kept) + '\n').encode('ascii'))
            print(scene, json.dumps(report), flush=True)
    if reports.get('Tutorial_01', {}).get('kept') == 'regrouped' and (output / 'textures.pak').is_file():
        # The PSP reads root pages through textures.pak; rebuild it from the new pages. Unlink first:
        # texture_pack writes in place and the mirror's pack is a hard link to the source data.
        import texture_pack
        (output / 'textures.pak').unlink()
        texture_pack.write_pack(output)
    for staging in sorted((output / '.regroup').glob('*'), reverse=True):
        for f in staging.iterdir():
            f.unlink()
        staging.rmdir()
    (output / '.regroup').rmdir()
    (output / 'regroup-report.json').write_text(json.dumps(reports, indent=1), encoding='utf-8')


if __name__ == '__main__':
    main()
