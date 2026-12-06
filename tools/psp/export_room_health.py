"""Room HealthManager table (HRH1): hp and invincibility of the room objects the FSMs run as enemies.

Layout, little endian: 'HRH1', u32 n, then n records of u32 owner, i32 hp, u8 invincible, u8 pad[3].
Read by RoomFsms::loadHealth (include/room_fsms.hpp): a nail slash takes the hero's nail damage from hp, hp 0 kills
the object (Fungus2_04 Shroom Turrets, 25 hp), and GetHP / SetHP / InstaDeath / CheckInvincibility act on it.

    python -I tools/psp/export_room_health.py <scene export dir> --objects room-objects.bin --out room-health.bin
"""
import argparse
import json
import struct
from pathlib import Path


def ident(key):
    return int(str(key).rsplit('-', 1)[1].split('.')[0])


def health(scene, owners):
    """[(owner, hp, invincible)] for every owner in `owners` that carries a HealthManager."""
    vis = Path(scene) / 'visuals'
    m = json.loads((vis / 'room-visuals-map.json').read_text(encoding='utf-8'))
    out = {}
    for item in m['inventory'] + m.get('mesh_renderer_audit', []):
        go = ident(item['go'])
        if go not in owners or go in out:
            continue
        for ref in (item.get('components') or {}).get('HealthManager') or []:
            p = vis / ref
            if not p.is_file():
                continue
            d = json.loads(p.read_text(encoding='utf-8'))
            s = d.get('m_Structure', d)
            out[go] = (go, int(s.get('hp', 0)), int(bool(s.get('invincible', False))))
            break
    return [out[k] for k in sorted(out)]


def pack(rows):
    data = bytearray(b'HRH1' + struct.pack('<I', len(rows)))
    for owner, hp, inv in rows:
        data += struct.pack('<IiB3x', owner, hp, inv)
    return bytes(data)


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('scene', type=Path)
    a.add_argument('--objects', type=Path, required=True, help='room-objects.bin (HRO2) of the room')
    a.add_argument('--out', type=Path, required=True)
    args = a.parse_args(argv)
    b = args.objects.read_bytes()
    owners = {struct.unpack_from('<I', b, 8 + 76 * i)[0] for i in range(struct.unpack_from('<I', b, 4)[0])}
    rows = health(args.scene, owners)
    args.out.write_bytes(pack(rows))
    print(f'{args.out}: {len(rows)} HealthManagers {[(o, hp) for o, hp, _ in rows][:8]}')


if __name__ == '__main__':
    main()
