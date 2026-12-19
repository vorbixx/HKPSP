"""Contact sheets per enemy kind from an autofight batch: original | PSP wake | PSP after the fight.

    python -I tools/psp/autofight_sheets.py --batch <autofight_batch out> --data <data dir> --out <dir> [--jobs 10]

For each kind one owner is chosen (a killed one first). The original frame is the ready sweep view
($HKPSP_SWEEP_FRAMES/<Room>/<Room>-vN.png) whose camera is nearest the owner's start; the host
runs "<Room> pose=<that camera>" (same camera as the original) and then "<Room> fight wait=N".
Writes <out>/sheet-NN.png (6 kinds each) and <out>/index.tsv.
"""
import argparse
import collections
import concurrent.futures as cf
import csv
import json
import os
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
SWEEP = Path(os.environ.get('HKPSP_SWEEP_FRAMES', 'reference-frames/sweep-v1'))
W, H, LABEL = 480, 272, 18


def nearest_view(room, x, y):
    best = None
    for meta in sorted((SWEEP / room).glob(f'{room}-v*.json')):
        try:
            cx, cy = json.loads(meta.read_text(encoding='utf-8'))['camera_position'][:2]
        except (ValueError, KeyError, OSError):
            continue
        d = (cx - x) ** 2 + (cy - y) ** 2
        if best is None or d < best[0]:
            best = (d, meta.with_suffix('.png'), cx, cy)
    return best


def run(host, data, folder, room, cx, cy, steps):
    folder.mkdir(parents=True, exist_ok=True)
    survey = folder / 'survey.txt'
    survey.write_text(f'Tutorial_01\n{room} pose={cx:.3f},{cy:.3f}\n{room} fight wait={steps}\n', encoding='ascii')
    proc = subprocess.run([str(host), '--data', str(data), '--assets', 'unused', '--source', 'unused', '--room-ge',
                           '--fast', '--frames', '3', '--every', '1', '--output', str(folder)],
                          env=dict(os.environ, HKPSP_ROOM_SURVEY=str(survey)), capture_output=True, text=True,
                          errors='replace', timeout=300)
    (folder / 'log.txt').write_text(proc.stdout + proc.stderr, encoding='utf-8')
    return proc.returncode


def tile(path, label=None):
    if path and Path(path).exists():
        return Image.open(path).convert('RGB').resize((W, H))
    im = Image.new('RGB', (W, H), (40, 0, 40))
    ImageDraw.Draw(im).text((10, H // 2), label or 'missing', fill=(255, 255, 255))
    return im


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--batch', required=True)
    parser.add_argument('--data', required=True)
    parser.add_argument('--out', required=True)
    parser.add_argument('--steps', type=int, default=3000)
    parser.add_argument('--jobs', type=int, default=10)
    parser.add_argument('--host', default=str(ROOT / 'build/psp/host/hkpsp-host.exe'))
    args = parser.parse_args()
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    rows = list(csv.DictReader(open(Path(args.batch) / 'owners.tsv', encoding='utf-8'), delimiter='\t'))
    by_kind = collections.defaultdict(list)
    for row in rows:
        by_kind[row['kind'].split(' (')[0].strip()].append(row)
    picks = []
    for kind, owners in sorted(by_kind.items()):
        owners.sort(key=lambda r: (r['dead'] != '1', r['hits'] == '0', r['room']))
        row = owners[0]
        verdict = 'killed' if row['dead'] == '1' else 'hit-not-killed' if row['hits'] != '0' else 'never-hit'
        view = nearest_view(row['room'], float(row['x']), float(row['y']))
        picks.append((verdict, kind, row, view))
    picks.sort(key=lambda p: (p[0] != 'killed', p[0], p[1]))

    def job(index, pick):
        verdict, kind, row, view = pick
        folder = out / 'runs' / f'{index:03d}-{row["room"]}'
        if view is None:
            return index, None
        run(Path(args.host), Path(args.data), folder, row['room'], view[2], view[3], args.steps)
        return index, folder

    with cf.ThreadPoolExecutor(args.jobs) as pool:
        folders = dict(pool.map(lambda p: job(*p), enumerate(picks)))
    with open(out / 'index.tsv', 'w', encoding='utf-8') as index:
        index.write('sheet\tkind\tverdict\troom\towner\thp\toriginal\n')
        for start in range(0, len(picks), 6):
            chunk = picks[start:start + 6]
            sheet = Image.new('RGB', (W * 3, (H + LABEL) * len(chunk)), (0, 0, 0))
            draw = ImageDraw.Draw(sheet)
            for i, (verdict, kind, row, view) in enumerate(chunk):
                folder = folders.get(start + i)
                top = i * (H + LABEL)
                draw.text((4, top + 3), f'{kind} - {verdict} - {row["room"]} owner {row["owner"]} hp {row["hp_start"]}->{row["hp_end"]} '
                          f'hits {row["hits"]} | original | PSP same camera | PSP after fight', fill=(255, 255, 0))
                sheet.paste(tile(view[1] if view else None, 'no original frame'), (0, top + LABEL))
                sheet.paste(tile(folder / 'frame-0001.png' if folder else None), (W, top + LABEL))
                sheet.paste(tile(folder / 'frame-0002.png' if folder else None), (2 * W, top + LABEL))
                index.write(f'{start // 6:02d}\t{kind}\t{verdict}\t{row["room"]}\t{row["owner"]}\t'
                            f'{row["hp_start"]}->{row["hp_end"]}\t{view[1] if view else ""}\n')
            sheet.save(out / f'sheet-{start // 6:02d}.png')
    print(f'{len(picks)} kinds, {(len(picks) + 5) // 6} sheets -> {out}')


if __name__ == '__main__':
    main()
