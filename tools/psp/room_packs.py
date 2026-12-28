"""Pack each room's small files into scenes/<room>/room.pack (psp/include/room_pack.hpp).

    python -I tools/psp/room_packs.py <data dir>

Run it last: the pack repeats bytes of the room's files, and lists every file of the room's two folders so that the
game need not ask the memory stick for the ones that are not there.
"""
import os
import struct
import sys
from pathlib import Path

SMALL = 8192          # files up to this size are repeated in the pack; larger ones stay on the card alone
HEAD = 16 + 256 * 4   # an HPT page's size and palette (readTexture without unpacking)
FILE, PAGE_HEAD, ON_CARD = 0, 1, 2


def entry(data, name):
    path = data / name
    if path.suffix == '.hpt':
        with path.open('rb') as source:
            return PAGE_HEAD, source.read(HEAD)
    size = path.stat().st_size
    return (FILE, path.read_bytes()) if 0 < size <= SMALL else (ON_CARD, b'')


def pack(data, scene):
    names = set()
    for folder in (f'scenes/{scene}', f'rooms/{scene}'):
        if (data / folder).is_dir():
            names |= {f'{folder}/{item.name}' for item in os.scandir(data / folder)
                      if item.is_file() and item.name != 'room.pack'}
    manifest = data / 'rooms' / scene / 'room-pages.txt'
    if manifest.is_file():
        for line in manifest.read_text(encoding='ascii').splitlines():
            page = line.lstrip('?')
            if '/' not in page or not (data / page).is_file():
                continue
            names.add(page)
            stem = page.rsplit('-page-', 1)[0]
            for bank in (stem + '-anim.bin', stem.rsplit('/', 1)[1] + '-anim.bin', stem + '-palettes.pcl'):
                if (data / bank).is_file():
                    names.add(bank)
    rows = [(name, *entry(data, name)) for name in sorted(names)]
    table = 8 + 16 * len(rows)
    paths, blobs, index = bytearray(), bytearray(), []
    for name, kind, blob in rows:
        index.append((len(paths), len(blobs), len(blob), kind))
        paths += name.encode('ascii') + b'\0'
        blobs += blob + bytes(-len(blob) % 4)
    paths += bytes(-(table + len(paths)) % 4)
    start = table + len(paths)
    out = b'HRP1' + struct.pack('<I', len(rows))
    out += b''.join(struct.pack('<4I', table + at, start + where, size, kind) for at, where, size, kind in index)
    return out + bytes(paths) + bytes(blobs) + b'\0'


def write_packs(data):
    data = Path(data)
    total = rooms = 0
    for folder in sorted((data / 'scenes').iterdir()):
        if not folder.is_dir():
            continue
        blob = pack(data, folder.name)
        target = folder / 'room.pack'
        if not target.is_file() or target.read_bytes() != blob:
            if target.exists():
                target.unlink()   # data sets share files by hard links: never write into an existing one
            target.write_bytes(blob)
        rooms += 1
        total += len(blob)
    print(f'room packs: {rooms} rooms, {total} bytes')


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    write_packs(sys.argv[1])
