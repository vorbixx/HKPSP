"""Room spawn table (HRS1): prefabs a room FSM creates (CreateObject) that the room already holds as a scene object.

Unity instantiates a new copy of the prefab. The PSP has no prefab instancing yet; when the scene contains an object
with the prefab's name and the same FSMs (FSM names, and identical states and actions for FSMs that are not
templates), CreateObject restarts that object instead: the Shaman temple's spell cutscene creates the Shaman Trapped
prefab at the door, and the scene's own Shaman Trapped (2080) is its twin. Prefabs without a twin stay unspawned
(docs/approximations.md AP59).

Input: <room visuals>/prefabs/manifest.json (tools/supplement_spawn_prefabs.py).
Layout, little endian: 'HRS1', u32 n, then n records of char asset[48], u32 path id, u32 twin owner.
Then, only when some pooled instance has one (tools/psp/room_prefab_pool.py visual): 'HRPV', u32 n, n records of u32
owner, char bank[24], char clip[32], u16 flags, i8 damage, u8 hazard, f32 sprite scale x, y, f32 RandomScale
minScale, maxScale, f32 WaveEffectControl accelStart, scaleMultiplier (88 bytes). An empty bank: nothing drawn (a
particle prefab that only recycles itself).
Then, only when pooled MegaJellyZap instances exist, optional 'HRPZ', u32 n, n records of u32 owner. The runtime
applies the authored generic ZapSequence lifecycle to these records.
Then, in any order, optional 'HRPS' (u32 owner, f32 root localScale x, y of copies whose prefab root is scaled) and,
only when some visual has body extras: 'HRPD', u32 n, n records of u32 owner, u8 sprite count, u8
FinishingRigidBody conclusion (0 Disable, 1 Recycle, 2 Destroy), u8 persistOffScreen, pad, char sprites[4][24]
(DebrisParticle randomSpriteIds), f32 startZ, blackChance, waitDuration, shrinkDuration, AutoRecycleSelf timeToWait
(0: none), Rigidbody2D mass, angular drag, BoxCollider2D size x, y, offset x, y (148 bytes).
"""
import json
import struct
from pathlib import Path


def _fsms(directory, component_keys):
    out = []
    for key in component_keys:
        p = Path(directory) / key
        if not p.is_file():
            return None
        s = json.loads(p.read_text(encoding='utf-8')).get('m_Structure') or {}
        f = s.get('fsm') or {}
        template = s.get('fsmTemplate') or {}
        states = None if template.get('m_PathID') else tuple(
            (st['name'], tuple(st['actionData']['actionNames'])) for st in f.get('states', []))
        out.append((f.get('name'), states))
    return sorted(out, key=repr)


def _scene_fsms(visuals, owner):
    """FSM components of a scene GameObject, read from its m_Components."""
    for folder in (visuals, visuals.parent / 'terrain', visuals.parent / 'tk2d'):
        hits = list(folder.glob(f'level*-{owner}.json')) if folder.is_dir() else []
        if hits:
            g = json.loads(hits[0].read_text(encoding='utf-8'))
            prefix = hits[0].name.rsplit('-', 1)[0]
            keys = []
            for c in g.get('m_Components') or g.get('m_Component') or []:
                ref = c.get('component') or c.get('m_Component') or c
                k = f"{prefix}-{ref['m_PathID']}.json"
                if (folder / k).is_file():
                    s = json.loads((folder / k).read_text(encoding='utf-8')).get('m_Structure')
                    if isinstance(s, dict) and 'fsm' in s:
                        keys.append(k)
            return _fsms(folder, keys) if keys else None
    return None


def table(visuals, objects):
    """[(asset, path id, twin owner)]; objects: room object rows (owner, name) the runtime knows."""
    visuals = Path(visuals)
    from component_fields import prefab_folder
    folder = prefab_folder(visuals)
    path = folder / 'manifest.json'
    if not path.is_file():
        return []
    manifest = json.loads(path.read_text(encoding='utf-8'))
    rows = []
    for ref, entry in sorted(manifest.items()):
        root = entry['tree'][0]
        keys = root['components'].get('PlayMakerFSM') or []
        if not keys:
            continue
        want = _fsms(folder, keys)
        asset, pid = ref.rsplit(':', 1)
        twins = [o['owner'] for o in objects if o['name'] == entry['name'] and _scene_fsms(visuals, o['owner']) == want]
        if len(twins) == 1:
            rows.append((asset, int(pid), twins[0]))
    return rows


def pack(rows, visuals=()):
    data = bytearray(struct.pack('<4sI', b'HRS1', len(rows)))
    for asset, pid, owner in rows:
        name = asset.encode('utf-8')
        if len(name) > 47:
            raise ValueError('Asset name too long: ' + asset)
        data += struct.pack('<48sII', name, pid, owner)
    if visuals:
        data += struct.pack('<4sI', b'HRPV', len(visuals))
        for v in visuals:
            bank, clip = v['bank'].encode('utf-8'), v['clip'].encode('utf-8')
            if len(bank) > 23 or len(clip) > 31:
                raise ValueError(f"Visual names too long: {v['bank']} {v['clip']}")
            data += struct.pack('<I24s32sHbBffffff', v['owner'], bank, clip, v['flags'], v['damage'], v['hazard'],
                                v['sx'], v['sy'], v['scale_min'], v['scale_max'], v['wave_accel'], v['wave_scale'])
        zaps = [v for v in visuals if v.get('zap')]
        if zaps:
            data += struct.pack('<4sI', b'HRPZ', len(zaps))
            for v in zaps:
                data += struct.pack('<I', v['owner'])
    bodies = [v for v in visuals if v.get('body')]
    if bodies:
        data += struct.pack('<4sI', b'HRPD', len(bodies))
        for v in bodies:
            b = v['body']
            names = [n.encode('utf-8') for n in b['sprites']]
            if len(names) > 4 or any(len(n) > 23 for n in names):
                raise ValueError(f"Debris sprites: {b['sprites']}")
            names += [b''] * (4 - len(names))
            data += struct.pack('<IBBBx24s24s24s24s11f', v['owner'], len(b['sprites']), b['conclusion'], int(b['persist']),
                                *names, b['start_z'], b['black'], b['wait'], b['shrink'], b['auto_time'], b['mass'],
                                b['angular_drag'], *b['box'])
    scaled = [v for v in visuals if v.get('root_scale')]
    bullets = [v for v in visuals if v.get('bullet')]
    if bullets:
        data += struct.pack('<4sI', b'HRPE', len(bullets))
        for v in bullets:
            *settings, audio_asset, audio_id = v['bullet']
            audio = (audio_asset or '').encode('utf-8')
            if len(audio) > 47:
                raise ValueError(f'Bullet audio asset name too long: {audio_asset}')
            data += struct.pack('<I6f48sI', v['owner'], *settings, audio, audio_id)
    orbs = [v for v in visuals if v.get('orb')]
    if orbs:
        data += struct.pack('<4sI', b'HRPO', len(orbs))
        for v in orbs:
            data += struct.pack('<I6fI', v['owner'], *v['orb'])
    if scaled:
        # HRPS: owner, root Transform.localScale x, y of the copies whose prefab root is not at scale 1.
        data += struct.pack('<4sI', b'HRPS', len(scaled))
        for v in scaled:
            data += struct.pack('<Iff', v['owner'], *v['root_scale'])
    return bytes(data)
