"""Room HealthManager table (HRH1): hp and invincibility of the room objects the FSMs run as enemies.

Layout, little endian: 'HRH1', u32 n, then n records of u32 owner, i32 hp, u8 invincible, u8 pad[3]; then optionally
'HRB1', u32 m, m records of u32 enemy, u32 battle scene: every HealthManager of the room whose serialized battleScene
is set (Crossroads_08 Spitters, Fungus2_05 Mushroom Brawlers); its death takes one off that object's Battle Control
Battle Enemies (HealthManager.Die), so the arena gates open.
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


def battle_links(scene, fsms=()):
    """[(enemy, battle scene object)] for every HealthManager in the room with a serialized battleScene; and
    [(enemy, target | KILLED_LINK)] for a serialized sendKilledToObject / sendKilledToName (Ruins1_09 Mage ->
    'Battle Scene'), which HealthManager.Die sends KILLED to. Names resolve over the visuals map and the FSM owners."""
    vis = Path(scene) / 'visuals'
    m = json.loads((vis / 'room-visuals-map.json').read_text(encoding='utf-8'))
    names = {}
    for item in m['inventory'] + m.get('mesh_renderer_audit', []):
        if item.get('name') and item['name'] not in names:
            names[item['name']] = ident(item['go'])
    for row in fsms:
        if row[1] and row[1] not in names:
            names[row[1]] = row[0]
    out = {}
    for item in m['inventory'] + m.get('mesh_renderer_audit', []):
        go = ident(item['go'])
        for ref in (item.get('components') or {}).get('HealthManager') or []:
            p = vis / ref
            if not p.is_file():
                continue
            d = json.loads(p.read_text(encoding='utf-8'))
            st = d.get('m_Structure', d)
            b = st.get('battleScene') or {}
            k = st.get('sendKilledToObject') or {}
            kn = st.get('sendKilledToName')
            if b.get('m_FileID', 1) == 0 and b.get('m_PathID'):
                out[go] = int(b['m_PathID'])
            elif k.get('m_FileID', 1) == 0 and k.get('m_PathID'):
                out[go] = int(k['m_PathID']) | KILLED_LINK
            elif isinstance(kn, str) and kn and names.get(kn):
                out[go] = names[kn] | KILLED_LINK
    return sorted(out.items())


KILLED_LINK = 0x80000000  # HRB1 battle scene id flag: send KILLED to it instead of counting Battle Enemies


def fsm_battle_links(scene, fsms):
    """[(enemy, battle scene)] an arena's own FSM sets at Init: FindGameObject <name> into a variable, then
    SetBattleScene with that variable as target and the owner (GetOwner / Self) as battleScene (Fungus1_32 Moss Knight B).
    The enemy often runs natively and is not in the room object table, so FindGameObject finds nothing at run time;
    the scene object of that name is resolved here instead."""
    vis = Path(scene) / 'visuals'
    m = json.loads((vis / 'room-visuals-map.json').read_text(encoding='utf-8'))
    names = {}
    for item in m['inventory'] + m.get('mesh_renderer_audit', []):
        n = item.get('name')
        if n and n not in names:
            names[n] = ident(item['go'])
    # An object with no renderer (Battle Scene) is missing from the visuals map; FSM owners carry their names too.
    for row in fsms:
        if row[1] and row[1] not in names:
            names[row[1]] = row[0]
    out = {}
    for row in fsms:
        owner, fsm = row[0], row[2]
        found, selfs = {}, set()
        for st in fsm['states']:
            for a in st['actions']:
                if not a.get('enabled', True):
                    continue
                p = a['params']
                if a['type'] == 'FindGameObject' and isinstance(p.get('store'), dict) and p['store'].get('var'):
                    on = p.get('objectName')
                    go = names.get(on) if isinstance(on, str) else None
                    if go:
                        found[p['store']['var']] = go
                elif a['type'] == 'GetOwner' and isinstance(p.get('storeGameObject'), dict):
                    selfs.add(p['storeGameObject'].get('var'))
                elif (a['type'] == 'SetFsmString' and p.get('fsmName') == 'health_manager_enemy'
                      and p.get('variableName') == 'Send KILLED to' and isinstance(p.get('setValue'), str)
                      and (p.get('gameObject') or {}).get('owner')):
                    # health_manager_enemy sends KILLED to the object of that name on death (Ruins2_01 Great Shield
                    # Zombie -> Battle Scene); the link carries KILLED_LINK so the game sends the event, not a count.
                    go = names.get(p['setValue'])
                    if go:
                        out[owner] = go | KILLED_LINK
                elif a['type'] == 'SetBattleScene':
                    t, b = p.get('target') or {}, p.get('battleScene') or {}
                    if t.get('var') in found and (b.get('owner') or b.get('var') in selfs):
                        out[found[t['var']]] = owner
    return sorted(out.items())


def pack(rows, links=()):
    data = bytearray(b'HRH1' + struct.pack('<I', len(rows)))
    for owner, hp, inv in rows:
        data += struct.pack('<IiB3x', owner, hp, inv)
    if links:
        data += b'HRB1' + struct.pack('<I', len(links))
        for enemy, battle in links:
            data += struct.pack('<II', enemy, battle)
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
    args.out.write_bytes(pack(rows, battle_links(args.scene)))  # no FSM list here: names from the visuals map only
    print(f'{args.out}: {len(rows)} HealthManagers {[(o, hp) for o, hp, _ in rows][:8]}')


if __name__ == '__main__':
    main()
