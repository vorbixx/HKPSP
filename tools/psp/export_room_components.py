"""Room object components and tags the room FSMs ask about: the 'HRC1' and optional 'HBT1' sections of room-objects.bin.

HasComponent (BoxCollider2D on breakables, RestBenchTilt on benches, DontClinkGates), BoxColliderOffset (the
breakables' hit effects) and GetTag (Shiny Control: 'Extra Tag' grub, 'Boss' bubble) read these per object, so each
table object is read here straight from the original level (UnityPy, as tools/psp/export_enemy_particles.py does).

  'HRC1', u32 k, then k records of u32 owner, u16 tag (GameObject.m_Tag: 0 Untagged, 1..7 built-in, 20000 + i the
  TagManager's i-th tag), u8 flags (1 BoxCollider2D, 2 RestBenchTilt, 4 DontClinkGates), u8 pad,
  f32 offset x, f32 offset y (the first BoxCollider2D's m_Offset, as GetComponent<BoxCollider2D>() returns it).
  Optional 'HBT1', u32 k, then k records of u32 owner and f32 RestBenchTilt.tilt for benches only.

Only objects with a tag other than Untagged or a flag get a record. Usage (prints what it would export):
    python -I tools/psp/export_room_components.py <levelN> <owner> ...
"""
import math
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'tools/psp'))

RECORD = struct.Struct('<IHBxff')
SCRIPTS = {'RestBenchTilt': 2, 'DontClinkGates': 4, 'EnemyPusher': 8, 'EnemySpawner': 16}
LIFECYCLE_SCRIPTS = {'DeactivateInDarknessWithoutLantern': 1, 'DestroyOutOfBounds': 2,
                     'DeactivateAfter2dtkAnimation': 4, 'AwakenChildren': 8,
                     'ParticleSystemAutoRecycle': 16, 'ParticleSystemAutoDisable': 32,
                     'WalkArea': 64, 'RespawnMarker': 128, 'EnemyDeathEffectsNoEffect': 256,
                     'BigBouncer': 512, 'ConveyorZone': 1024, 'ConveyorSpeedZone': 2048, 'ConveyorBelt': 4096,
                     'ConveyorMovement': 16384, 'SlopePlat': 32768}


def _vec(v):
    return float(v.get('x', v.get('m_X', 0.0))), float(v.get('y', v.get('m_Y', 0.0)))


def gate_hazard_marker(level, data, assets=None):
    ref = data.get('respawnMarker') or {}
    if data.get('nonHazardGate') or not ref.get('m_PathID'):
        return None
    from convert_terrain import transform_point
    from export_enemy_particles import room_level, tree
    from export_room_prefabs import _ar
    if assets is None:
        assets = {}
    if level not in assets:
        env, _ = room_level(level)
        assets[level] = next(file for file in env.files.values() if getattr(file, 'name', '') == level)
    asset = assets[level]

    def local(pointer):
        if pointer.get('m_FileID') or not pointer.get('m_PathID'):
            raise ValueError(f'{level}: nonlocal gate hazard marker reference')
        return asset.objects[pointer['m_PathID']]

    marker = tree(local(ref))
    owner = tree(local(marker['m_GameObject']))
    transform = next(obj for item in owner['m_Component']
                     if (obj := local(item['component'])).type.name == 'Transform')
    chain = [_ar(tree(transform))]
    while chain[-1]['m_Father']['m_PathID']:
        if len(chain) >= 64:
            raise ValueError(f'{level}: gate hazard marker hierarchy too deep')
        chain.append(_ar(tree(local(chain[-1]['m_Father']))))
    return (*transform_point([0, 0], chain), bool(marker['respawnFacingRight']))


def authored_noninventory_objects(level):
    from convert_terrain import transform_point
    from export_enemy_particles import room_level, tree
    from export_room_prefabs import _ar
    env, _ = room_level(level)
    asset = next(file for file in env.files.values() if getattr(file, 'name', '') == level)
    passengers = set()
    scripts = {}
    for candidate in asset.objects.values():
        if candidate.type.name != 'MonoBehaviour':
            continue
        head = candidate.parse_monobehaviour_head()
        script = head.m_Script
        key = (script.m_FileID, script.m_PathID)
        if key not in scripts:
            scripts[key] = script.deref().read().m_ClassName if script else ''
        if scripts[key] == 'ConveyorMovement' and tree(candidate).get('m_Enabled', 1):
            passengers.add(head.m_GameObject.m_PathID)
    for candidate in asset.objects.values():
        if candidate.type.name != 'GameObject':
            continue
        owner = tree(candidate)
        is_passenger = candidate.path_id in passengers
        if owner.get('m_Tag') != 20005 and not is_passenger:
            continue
        components = [asset.objects.get(part['component']['m_PathID']) for part in owner['m_Component']]
        marker = next((part for part in components if part and part.type.name == 'MonoBehaviour' and
                       part.parse_monobehaviour_head().m_Script.deref().read().m_ClassName == 'RespawnMarker'), None)
        if marker is None and not is_passenger:
            continue
        transform = next(part for part in components if part and part.type.name == 'Transform')
        chain = []
        active = True
        while transform is not None:
            if len(chain) >= 64:
                raise ValueError(f'{level}: gameplay owner hierarchy too deep')
            data = tree(transform)
            chain.append(_ar(data))
            active &= bool(tree(asset.objects[data['m_GameObject']['m_PathID']])['m_IsActive'])
            transform = asset.objects.get(data['m_Father']['m_PathID'])
        x, y = transform_point((0, 0), chain)
        yield dict(owner=candidate.path_id, parent=0, renderer=0, collider=0, x=x, y=y,
                   name=owner['m_Name'], flags=int(active), gameplay=((128 if marker else 0) | (16384 if is_passenger else 0), 0, ()),
                   component_off=64 if marker and tree(marker)['respawnFacingRight'] else 0)


def animator_owner(component, load):
    ref = (component.get('m_Structure', component) or {}).get('spriteAnimator') or {}
    if not ref.get('m_PathID') or ref.get('m_FileID'):
        return 0
    animator = load(ref['m_PathID']) or {}
    owner = animator.get('m_GameObject') or {}
    return int(owner.get('m_PathID', 0)) if not owner.get('m_FileID') else 0


def statue_start(component, load_scene):
    data = component.get('m_Structure', component)
    state = data['statueStatePD']
    boss = load_scene(data['bossScene'])
    if not boss or not state:
        return None

    def owners(refs):
        if any(ref.get('m_FileID') for ref in refs):
            raise ValueError(f'Nonlocal Godhome statue activation target: {state}')
        return tuple(dict.fromkeys(ref['m_PathID'] for ref in refs if ref['m_PathID']))

    on = owners([*data['disableIfLocked'], data['statueDisplay']])
    off = owners(data['enableIfLocked'])
    alt, = owners([data['statueDisplayAlt']]) or (0,)
    clauses = []
    for test in boss['bossTests']:
        persistent = test['persistentBool']
        scene, name = persistent['sceneName'], persistent['id']
        predicates = [(1, int(bool(persistent['activated'])), scene, name)] if scene and name else []
        predicates += [(0, int(bool(item['value'])), '', item['playerDataBool']) for item in test['boolTests']]
        predicates += [(2 + int(item['comparison']), int(item['value']), '', item['playerDataInt']) for item in test['intTests']]
        if any(value != 'GGUnlock' for value in test['sharedData']):
            raise ValueError(f'Unknown Godhome shared-data test: {state}')
        if test['sharedData']:
            predicates.append((3, 1, '', 'RecBossRushMode'))
        clauses.append(predicates)
    automatic = data['isAlwaysUnlocked'] or (not clauses and not boss['requireUnlock'])
    return state, bool(automatic), on, off, alt, clauses


def statue_start_section(objects):
    def text(value, capacity):
        encoded = value.encode('utf-8')
        if len(encoded) >= capacity or b'\0' in encoded:
            raise ValueError(f'Invalid Godhome key: {value!r}')
        return encoded

    records = [(row['owner'], row['statue_start']) for row in objects if row.get('statue_start')]
    if not records:
        return b''
    result = bytearray(b'HGS1' + struct.pack('<I', len(records)))
    for owner, (state, automatic, on, off, alt, clauses) in records:
        result += struct.pack('<IIHHHBB48s', owner, alt, len(on), len(off), len(clauses), int(automatic), 0, text(state, 48))
        targets = (*on, *off)
        result += struct.pack(f'<{len(targets)}I', *targets)
        for clause in clauses:
            result += struct.pack('<I', len(clause))
            for operation, value, scene, name in clause:
                result += struct.pack('<B3xi48s48s', operation, value, text(scene, 48), text(name, 48))
    return bytes(result)


def bridge_gap_section(objects):
    shadows = [(row['owner'], *row['shadow_gate']) for row in objects if row.get('shadow_gate')]
    contacts = [(row['owner'], *row['activate_contact']) for row in objects if row.get('activate_contact')]
    result = bytearray()
    if shadows:
        result += b'HSG2' + struct.pack('<I', len(shadows))
        for owner, collider, kind in shadows:
            result += struct.pack('<IIB3x', owner, collider, kind)
    if contacts:
        result += b'HAC1' + struct.pack('<I', len(contacts))
        for owner, circle, circle_kind, box, box_kind, flags, threshold in contacts:
            result += struct.pack('<IIB3xIB3xIf', owner, circle, circle_kind, box, box_kind, flags, threshold)
    return bytes(result)


def collect_lifecycle(records, owner, name, component, load):
    flags, animator, targets, *speeds = records.get(owner, (0, 0, ()))
    conveyor = tuple(speeds[:2]) if flags & 7168 else (0., 0.)
    slope = tuple(speeds[2 if flags & 7168 else 0:]) if flags & 32768 else ()
    if name == 'DeactivateAfter2dtkAnimation':
        animator = animator_owner(component, load)
        if animator == owner:
            animator = 0
    elif name == 'AwakenChildren':
        data = component.get('m_Structure', component) or {}
        targets = tuple(dict.fromkeys(int(ref['m_PathID']) for ref in data.get('awakenTarget', ())
                                     if ref.get('m_PathID') and not ref.get('m_FileID')))
    elif name in ('ConveyorZone', 'ConveyorSpeedZone', 'ConveyorBelt'):
        data = component.get('m_Structure', component)
        if name != 'ConveyorSpeedZone' and data.get('vertical'):
            flags |= 8192
        speed = float(data['speed'])
        if not math.isfinite(speed):
            raise ValueError(f'Invalid conveyor speed on {owner}')
        conveyor = (speed, conveyor[1]) if name != 'ConveyorSpeedZone' else (conveyor[0], speed)
    elif name == 'SlopePlat':
        from convert_terrain import transform_point
        from export_room_prefabs import _ar
        data = component.get('m_Structure', component)
        game_object = load(owner) or {}
        parts = (p.get('component', p.get('m_Component', p)) for p in
                 (game_object.get('m_Component') or game_object.get('m_Components') or []))
        transform = next((part for ptr in parts if (part := load(ptr['m_PathID'])) and 'm_Father' in part), None)
        if transform is None:
            raise ValueError(f'Slope platform {owner} has no transform')
        def single(value):
            return struct.unpack('<f', struct.pack('<f', value))[0]

        local_x = single(_vec(transform['m_LocalPosition'])[0])
        chain = []
        while parent := transform['m_Father']['m_PathID']:
            transform = load(parent)
            if not transform or len(chain) >= 64:
                raise ValueError(f'Slope platform {owner} has an invalid transform chain')
            converted = _ar(transform)
            chain.append({field: {axis: single(value) for axis, value in converted[field].items()}
                          for field in ('m_LocalRotation', 'm_LocalScale', 'm_LocalPosition')})
        left, right = float(data['heroXLeft']), float(data['heroXRight'])
        slope = (left, right, *(transform_point((local_x, single(data[field])), chain)[1]
                                for field in ('platYLeft', 'platYRight')))
        if not all(map(math.isfinite, slope)) or left >= right:
            raise ValueError(f'Slope platform {owner} has an invalid motion profile')
    flags |= LIFECYCLE_SCRIPTS[name]
    records[owner] = flags, animator, targets, *(conveyor if flags & 7168 else ()), *slope


def records(level, owners, lifecycle=None):
    """[(owner, tag, flags, offset x, offset y)] for the owners that carry a tag or a flagged component."""
    import export_enemy_particles as eep
    env, src = eep.room_level(level)
    files = {getattr(x, 'name', ''): x for x in env.files.values()}
    f = files[level]
    names = {}

    def script_name(mono):
        ref = eep.script_ref(mono)
        fid, pid = int(ref.get('m_FileID', 0)), int(ref.get('m_PathID', 0))
        if not pid:
            return ''
        host = f if fid == 0 else None
        if host is None:
            ext = f.externals[fid - 1].path.split('/')[-1]
            if ext not in files:
                env.load_file(str(src / ext))
                files.update({getattr(x, 'name', ''): x for x in env.files.values()})
            host = files.get(ext)
        key = (id(host), pid)
        if key not in names:
            o = host.objects.get(pid) if host else None
            names[key] = (eep.tree(o).get('m_ClassName', '') if o else '')
        return names[key]

    out = []
    for owner in owners:
        local, owner = owner if isinstance(owner, tuple) else (owner, owner)  # pooled copies: (path id, owner)
        go = f.objects.get(local)
        if not go or go.type.name != 'GameObject':
            continue
        t = eep.tree(go)
        tag, flags, ox, oy = int(t.get('m_Tag', 0)), 0, 0.0, 0.0
        for c in t['m_Component']:
            o = f.objects.get(c['component']['m_PathID'])
            if not o:
                continue
            kind = o.type.name
            if kind == 'BoxCollider2D' and not flags & 1:
                flags |= 1
                ox, oy = _vec(eep.tree(o).get('m_Offset') or {})
            elif kind == 'MonoBehaviour':
                name = script_name(o)
                flags |= SCRIPTS.get(name, 0)
                if lifecycle is not None and name in LIFECYCLE_SCRIPTS:
                    component = eep.tree(o)
                    if not component.get('m_Enabled', 1):
                        continue
                    collect_lifecycle(lifecycle, owner, name, component,
                                      lambda pid: eep.tree(f.objects[pid]) if pid in f.objects else None)
        if tag or flags:
            out.append((owner, tag, flags, ox, oy))
    return out


def bench_tilts(level, owners):
    """Return the original RestBenchTilt.tilt values keyed by table owner."""
    import export_enemy_particles as eep
    env, src = eep.room_level(level)
    files = {getattr(x, 'name', ''): x for x in env.files.values()}
    f = files[level]

    def script_name(mono):
        ref = eep.script_ref(mono)
        fid, pid = int(ref.get('m_FileID', 0)), int(ref.get('m_PathID', 0))
        if not pid:
            return ''
        host = f if fid == 0 else None
        if host is None:
            ext = f.externals[fid - 1].path.split('/')[-1]
            if ext not in files:
                env.load_file(str(src / ext))
                files.update({getattr(x, 'name', ''): x for x in env.files.values()})
            host = files.get(ext)
        return eep.tree(host.objects.get(pid)).get('m_ClassName', '') if host else ''

    out = []
    for owner in owners:
        local, owner = owner if isinstance(owner, tuple) else (owner, owner)
        go = f.objects.get(local)
        if not go or go.type.name != 'GameObject':
            continue
        t = eep.tree(go)
        for c in t['m_Component']:
            o = f.objects.get(c['component']['m_PathID'])
            if o and o.type.name == 'MonoBehaviour' and script_name(o) == 'RestBenchTilt':
                tilt = float(eep.tree(o).get('tilt', 0.0))
                if tilt != 0.0:
                    out.append((owner, tilt))
                break
    return sorted(out)

def section(level, owners, *, tags=True, gameplay=True):
    """Pack optional HRC1 and HGL1 sections without changing legacy records."""
    lifecycle = {} if gameplay else None
    recs = records(level, owners, lifecycle)
    comps = b'HRC1' + struct.pack('<I', len(recs)) + b''.join(RECORD.pack(*r) for r in recs) if tags and recs else b''
    tilts = bench_tilts(level, owners) if tags else []
    tilt_section = b'HBT1' + struct.pack('<I', len(tilts)) + b''.join(struct.pack('<If', *r) for r in tilts) if tilts else b''
    return comps + tilt_section + lifecycle_section(lifecycle)


def gameplay_objects(source, gate_records=b'', *, scan_respawns=False, emitters=b'', rows=None):
    import json
    from export_room_objects import objects, pack, scene_level
    if rows is None:
        rows = objects(source, [], gameplay_only=True, scan_respawns=scan_respawns)
    gameplay = gameplay_section(rows, gate_records)
    rubble = rubble_owners(rows)
    falls = b''
    if rubble:
        manifest = json.loads((Path(source) / 'visuals/room-visuals-map.json').read_bytes())
        falls = fall_section('level' + scene_level(manifest), sorted(rubble), rubble)
    from export_room_objects import dream_animators
    animators = dream_animators(rows)
    motion = [clip for row in rows for clip in row.get('hazard_motion', ())]
    animations = pack_anim_records(motion)
    if animators or any(row.get('flip_platform') for row in rows):
        manifest = json.loads((Path(source) / 'visuals/room-visuals-map.json').read_bytes())
        level = 'level' + scene_level(manifest)
        animations = (pack_anim_records(motion + anim_records(level, sorted(animators), animators)) + dream_audio_section(level, rows) +
                      flip_audio_section(level, rows))
    heads = [row['owner'] for row in rows if 'centipede' in row]
    audio = b''
    if heads:
        from export_room_sources import sections
        manifest = json.loads((Path(source) / 'visuals/room-visuals-map.json').read_bytes())
        _, audio = sections('level' + scene_level(manifest), heads)
    return pack(rows, emitters + falls + animations + audio, gameplay=gameplay) if gameplay or falls or emitters or heads or animations or any(
        row.get('touch_shake') or row.get('infected_root') or row.get('dream_detector') or row.get('dream_platform') for row in rows) else b''


def gate_gameplay_records(gates):
    records = bytearray()
    for index, gate in enumerate(gates):
        marker = gate.get('hazard_marker')
        if marker is not None:
            if not all(math.isfinite(value) for value in marker[:2]):
                raise ValueError('Invalid gate hazard marker')
            records += struct.pack('<II2f', index, 1 | (int(marker[2]) << 1), *marker[:2])
        elif gate.get('non_hazard'):
            records += struct.pack('<II2f', index, 4, 0, 0)
    return bytes(records)


def bank_gate_records(blob):
    if not blob:
        return b''
    if len(blob) < 8 or blob[:4] not in (b'HRO2', b'HRO3'):
        raise ValueError('Invalid object bank')
    record = 76 if blob[:4] == b'HRO2' else 84
    offset = 8 + record * struct.unpack_from('<I', blob, 4)[0]
    if offset > len(blob):
        raise ValueError('Truncated object bank')
    tag = blob[offset:offset+4]
    if tag not in (b'HGL2', b'HGL3', b'HGL4'):
        return b''
    count, gate_count = struct.unpack_from('<II', blob, offset + 4)
    start = offset + 12
    end = start + 16 * gate_count
    if (tag == b'HGL2' and not gate_count) or end + 12 * count > len(blob):
        raise ValueError('Truncated gameplay section')
    return blob[start:end]


def entry_event_records(rows, fsms, table):
    slots = {fsm['component_id']: slot for slot, (_, _, fsm, _) in enumerate(fsms)
             if 'component_id' in fsm}
    return b''.join(struct.pack('<III', row['owner'], slots[target], table.s(event))
                    for row in sorted(rows, key=lambda row: row['owner'])
                    for target, event in row.get('entry_events', ()) if target in slots)


def gameplay_section(rows, gate_records=b'', entry_events=b'', fsms=()):
    records = {row['owner']: row['gameplay'] for row in rows if 'gameplay' in row}
    lifecycle = lifecycle_section(records)
    slots = {fsm['component_id']: slot for slot, (_, _, fsm, _) in enumerate(fsms)
             if 'component_id' in fsm}
    kills = sorted((event, row['owner'], register, slots.get(target, 0xfffffffe) if target else 0xffffffff)
                   for row in rows for register, target, event in row.get('kill_events', ()))
    if kills:
        payload = bytearray(struct.pack('<I', len(kills)))
        for event, owner, register, slot in kills:
            name = event.encode('utf-8') + b'\0'
            payload += struct.pack('<IIII', owner, register, slot, len(name)) + name
        return (struct.pack('<4sII', b'HGL4', len(records), len(gate_records) // 16) + gate_records +
                struct.pack('<I', len(entry_events) // 12) + entry_events + payload + lifecycle[8:])
    if entry_events:
        return (struct.pack('<4sII', b'HGL3', len(records), len(gate_records) // 16) + gate_records +
                struct.pack('<I', len(entry_events) // 12) + entry_events + lifecycle[8:])
    if not gate_records:
        return lifecycle
    return (struct.pack('<4sII', b'HGL2', len(records), len(gate_records) // 16) +
            gate_records + lifecycle[8:])


def lifecycle_section(records):
    if not records:
        return b''
    return b'HGL1' + struct.pack('<I', len(records)) + b''.join(
        struct.pack('<IIHH', owner, animator, flags, len(targets)) + struct.pack(f'<{len(targets)}I', *targets) +
        struct.pack(f'<{len(speeds)}f', *speeds)
        for owner, (flags, animator, targets, *speeds) in sorted(records.items()))


# 'HRG1', u32 k, then k records of u32 owner, f32 Rigidbody2D gravityScale, u8 bodyType (0 dynamic, 1 kinematic,
# 2 static), u8 flags (1 ObjectBounce, 2 its sendFSMEvent), u16 pad, f32 bounceFactor, f32 speedThreshold: the fall
# and bounce of flung objects (FlingObject: shinies, Hit Around, Hurl). Only owners with a Rigidbody2D get a record.
FALL = struct.Struct('<IfBBxxff')


def rubble_owners(rows):
    return {row['owner'] for row in rows if row.get('rubble')}


def fall_records(level, owners, rubble=()):
    import export_enemy_particles as eep
    env, src = eep.room_level(level)
    files = {getattr(x, 'name', ''): x for x in env.files.values()}
    f = files[level]
    out = []
    for owner in owners:
        local, owner = owner if isinstance(owner, tuple) else (owner, owner)  # pooled copies: (path id, owner)
        go = f.objects.get(local)
        if not go or go.type.name != 'GameObject':
            continue
        body, bounce = None, None
        for c in eep.tree(go)['m_Component']:
            o = f.objects.get(c['component']['m_PathID'])
            if not o:
                continue
            if o.type.name == 'Rigidbody2D' and body is None:
                body = eep.tree(o)
            elif o.type.name == 'MonoBehaviour':
                t = eep.fields(o, 'bounceFactor')
                if 'bounceFactor' in t and 'speedThreshold' in t:
                    bounce = t
        if body is None:
            continue
        flags = (1 if bounce else 0) | (2 if bounce and bounce.get('sendFSMEvent') else 0) | (4 if owner in rubble else 0)
        out.append((owner, float(body.get('m_GravityScale', 1.0)), int(body.get('m_BodyType', 0)), flags,
                    float(bounce.get('bounceFactor', 0.0)) if bounce else 0.0,
                    float(bounce.get('speedThreshold', 1.0)) if bounce else 1.0))
    return out


def fall_section(level, owners, rubble=()):
    recs = fall_records(level, owners, rubble)
    if not recs:
        return b''
    return b'HRG1' + struct.pack('<I', len(recs)) + b''.join(FALL.pack(*r) for r in recs)


if __name__ == '__main__':
    lvl, own = sys.argv[1], [int(x) for x in sys.argv[2:]]
    for r in records(lvl, own):
        print(r)
    for r in fall_records(lvl, own):
        print('fall', r)

# 'HRR1', u32 k, then k records of u32 owner, f32 recoilSpeedBase, f32 recoilDuration, u8 flags (1 freezeInPlace,
# 2 preventRecoilUp), u8 x3 pad: the Recoil component BeginRecoil drives (Recoil.RecoilByDirection, decompiled in
# build/psp/enemy-bridge-decomp.txt). Only owners with a Recoil MonoBehaviour get a record.
RECOIL = struct.Struct('<IffBxxx')


def recoil_records(level, owners):
    import export_enemy_particles as eep
    env, src = eep.room_level(level)
    files = {getattr(x, 'name', ''): x for x in env.files.values()}
    f = files[level]
    out = []
    for owner in owners:
        local, owner = owner if isinstance(owner, tuple) else (owner, owner)  # pooled copies: (path id, owner)
        go = f.objects.get(local)
        if not go or go.type.name != 'GameObject':
            continue
        for c in eep.tree(go)['m_Component']:
            o = f.objects.get(c['component']['m_PathID'])
            if not o or o.type.name != 'MonoBehaviour':
                continue
            t = eep.fields(o, 'recoilSpeedBase')
            if 'recoilSpeedBase' in t and 'recoilDuration' in t and 'freezeInPlace' in t:
                out.append((owner, float(t['recoilSpeedBase']), float(t['recoilDuration']),
                            (1 if t.get('freezeInPlace') else 0) | (2 if t.get('preventRecoilUp') else 0)))
                break
    return out


def recoil_section(level, owners):
    recs = recoil_records(level, owners)
    if not recs:
        return b''
    return b'HRR1' + struct.pack('<I', len(recs)) + b''.join(RECOIL.pack(*r) for r in recs)


# 'HRA1', u32 k, then k clips: u32 owner, char state[32] (NUL padded), f32 length, u32 curves, then per curve u32 target
# owner, u8 kind (0 position x, 1 position y, 2 position z, 3 GameObject active), u8 x3 pad, u32 segments, then per
# segment f32 time, f32 a, b, c, d (value = ((a*dt + b)*dt + c)*dt + d, dt = time into the segment).
# The Mecanim clips of the Animators on table objects (AnimatorController, not override controllers), read from the
# streamed clip data of their muscle clip: what AnimatorPlay plays (Ruins2_11_b Love Door Open). The state a clip
# belongs to is the controller state whose name ends the clip name, or the controller's only clip [H].
ANIM_HEAD = struct.Struct('<I32sfI')
ANIM_CURVE = struct.Struct('<IBxxxI')
ANIM_SEGMENT = struct.Struct('<5f')


def _streamed(words):
    """Streamed clip frames: [(time, [(curve index, a, b, c, d)])]."""
    b = struct.pack(f'<{len(words)}I', *words)
    o, frames = 0, []
    while o + 8 <= len(b):
        t, n = struct.unpack_from('<fI', b, o); o += 8
        keys = []
        for _ in range(n):
            keys.append(struct.unpack_from('<i4f', b, o)); o += 20
        frames.append((t, keys))
    return frames


def default_anim_motion(controller):
    def unpack(record):
        return record.get('data', record.get('m_Data', record))

    machines = controller['m_Controller']['m_StateMachineArray']
    if not machines:
        return None
    machine = unpack(machines[0])
    states = machine['m_StateConstantArray']
    index = machine['m_DefaultState']
    if not 0 <= index < len(states):
        return None
    state = unpack(states[index])
    trees = state['m_BlendTreeConstantArray']
    if len(trees) != 1:
        return None
    nodes = unpack(trees[0])['m_NodeArray']
    if len(nodes) != 1:
        return None
    return unpack(nodes[0])['m_ClipID'], state['m_Loop']


def default_anim_curves(clip, targets):
    data = clip['m_MuscleClip']['m_Clip']['data']
    streamed, dense, constant = (data[key] for key in ('m_StreamedClip', 'm_DenseClip', 'm_ConstantClip'))
    tracks = [{} for target, kind in targets]
    for time, keys in _streamed(streamed['data']):
        if time >= 1e30:
            continue
        for index, cubic, quadratic, linear, value in keys:
            if 0 <= index < len(tracks):
                tracks[index][max(0., time)] = (cubic, quadratic, linear, value)
    dense_start = streamed['curveCount']
    width = dense['m_CurveCount']
    samples = dense['m_SampleArray']
    for channel in range(width):
        index = dense_start + channel
        if index >= len(tracks) or not targets[index][0]:
            continue
        rate = dense['m_SampleRate']
        for frame in range(dense['m_FrameCount']):
            sample = frame * width + channel
            value = samples[sample]
            slope = ((samples[sample + width] - value) * rate
                     if sample + width < len(samples) and targets[index][1] not in (3, 10, 11) else 0.)
            tracks[index][dense['m_BeginTime'] + frame / rate] = (0., 0., slope, value)
    for channel, value in enumerate(constant['data'], dense_start + width):
        if channel < len(tracks):
            tracks[channel][0.] = (0., 0., 0., value)
    return [(target, kind, [(time, *coefficients) for time, coefficients in sorted(keys.items())])
            for (target, kind), keys in zip(targets, tracks) if target and keys]


def dream_audio_section(level, rows):
    return platform_audio_section(level, rows, 'dream_platform', 'showOnEnable',
                                  ('deactivateSound', 'activateSound'), b'HDQ1')


def bridge_switch_audio(level, values):
    event = values.get('switchSound') or {}
    clip = event.get('Clip') or {}
    player = values.get('audioPlayerPrefab') or {}
    if not clip.get('m_PathID') or not player.get('m_PathID'):
        return b'', 0, 0, 0., 1., 1.
    import export_enemy_particles as eep
    env, root = eep.room_level(level)
    scene = next(asset for asset in env.files.values() if getattr(asset, "name", None) == level)

    def asset_name(ref):
        file_id = ref.get('m_FileID', 0)
        return scene.externals[file_id - 1].path.split('/')[-1] if file_id else level

    player_asset = asset_name(player)
    source = scene if player_asset == level else next(
        (asset for asset in env.files.values() if getattr(asset, "name", None) == player_asset), None)
    if source is None:
        source = env.load_file(str(root / player_asset))
    audio = eep.tree(source.objects[player['m_PathID']])
    positional = any(key['value'] for key in audio['panLevelCustomCurve']['m_Curve'])
    return (asset_name(clip).encode('ascii'), clip['m_PathID'], int(positional),
            event['Volume'], event['PitchMin'], event['PitchMax'])


def flip_audio_section(level, rows):
    return platform_audio_section(level, rows, 'flip_platform', 'flipBackSound',
                                  ('flipSound', 'flipBackSound', 'hitSound'), b'HFQ1')


def platform_audio_section(level, rows, profile, marker, fields, tag):
    owners = [row['owner'] for row in rows if row.get(profile)]
    if not owners:
        return b''
    import export_enemy_particles as eep
    env, _ = eep.room_level(level)
    scene = next(asset for asset in env.files.values() if getattr(asset, "name", None) == level)
    records = []
    for owner in owners:
        audio, platform = None, None
        for component in eep.tree(scene.objects[owner])['m_Component']:
            obj = scene.objects.get(component['component']['m_PathID'])
            if obj and obj.type.name == 'AudioSource' and audio is None:
                audio = eep.tree(obj)
            elif obj and obj.type.name == 'MonoBehaviour':
                values = eep.fields(obj, marker) or {}
                if marker in values and all(field in values for field in fields):
                    platform = values
        if not audio or not audio.get('m_Enabled') or not platform:
            continue
        for event, field in enumerate(fields):
            ref = platform.get(field) or {}
            if not ref.get('m_PathID'):
                continue
            file_id = ref.get('m_FileID', 0)
            asset = scene.externals[file_id - 1].path.split('/')[-1] if file_id else level
            positional = any(key['value'] for key in audio['panLevelCustomCurve']['m_Curve'])
            records.append(struct.pack('<III32sf', owner, (event & 1) | ((event & 2) << 1) | (int(positional) << 1), ref['m_PathID'],
                                       asset.encode('ascii'), audio['m_Volume']))
    return tag + struct.pack('<I', len(records)) + b''.join(records) if records else b''


def streamed_sprite_frames(clip):
    binding = clip['m_ClipBindingConstant']
    index = 0
    for curve in binding['genericBindings']:
        if (curve['typeID'], curve['customType'], curve['path'], curve['isPPtrCurve']) == (212, 23, 0, 1):
            break
        index += {1: 3, 2: 4, 3: 3, 4: 3}.get(curve['attribute'], 1) if curve['typeID'] == 4 else 1
    else:
        return []
    data = clip['m_MuscleClip']['m_Clip']['data']
    fps = clip['m_SampleRate']
    pointers = binding['pptrCurveMapping']
    keys = {}
    for time, curves in _streamed(data['m_StreamedClip']['data']):
        for curve_index, _, _, _, value in curves:
            if curve_index != index or not math.isfinite(time):
                continue
            sample = 0 if time < -1e30 else time * fps
            frame = round(sample)
            if abs(sample - frame) > 1e-4 or not 0 <= frame < 64 or not 0 <= value < len(pointers) or value != int(value):
                raise ValueError('Unsupported streamed SpriteRenderer key')
            keys[frame] = pointers[int(value)]
    if 0 not in keys:
        raise ValueError('Missing initial streamed SpriteRenderer key')
    frames = []
    for frame in range(max(keys) + 1):
        frames.append(keys[frame] if frame in keys else frames[-1])
    return frames


def dream_sprite_artwork(mapping, read):
    from PIL import Image
    links = {}
    for components in mapping.get('owner_components', {}).values():
        for key in components.get('DreamPlatform', ()):
            component = read(key)
            if not component.get('m_Enabled', 1):
                continue
            level = key.rsplit('-', 1)[0]
            pointer = component['m_Structure']['animator']
            if pointer['m_FileID'] or not pointer['m_PathID']:
                continue
            animator = read(f"{level}-{pointer['m_PathID']}.json")
            links.setdefault(level, set()).add(animator['m_GameObject']['m_PathID'])
    inventory = {row['go']: row for row in mapping['inventory']}
    decoded, profiles = {}, {}

    def collect(owner, state, clip, resolve):
        if state not in ('Hidden', 'Show', 'Hide'):
            return
        pointers = streamed_sprite_frames(clip)
        if not pointers:
            raise ValueError(f'Missing DreamPlatform sprite curve: {owner} {state}')
        row = inventory[f'{level}-{owner}.json']
        frames = []
        for pointer in pointers:
            if not pointer['m_PathID']:
                key = '@null-sprite'
                if key not in decoded:
                    decoded[key] = (Image.new('RGBA', (1, 1)), (0., 0., 1., 1.), 1.)
            else:
                obj = resolve(pointer)
                if obj is None or obj.type.name != 'Sprite':
                    raise ValueError(f'Missing DreamPlatform Sprite: {owner} {state} {pointer}')
                key = f'{obj.assets_file.name}-{obj.path_id}.json'
                if key not in decoded:
                    sprite = obj.read()
                    image = sprite.image.convert('RGBA')
                    rect, pivot = sprite.m_Rect, sprite.m_Pivot
                    offset, ppu = sprite.m_RD.textureRectOffset, sprite.m_PixelsToUnits
                    left = (offset.x - pivot.x * rect.width) / ppu
                    bottom = (offset.y - pivot.y * rect.height) / ppu
                    decoded[key] = (image, (left, bottom, left + image.width / ppu, bottom + image.height / ppu), ppu)
            frames.append(key)
        if not row.get('sprite') and state != 'Hidden':
            row['sprite'] = next(key for key in frames if key != '@null-sprite')
        row['_include_inactive'] = True
        profiles.setdefault(owner, []).append(dict(name=state, fps=clip['m_SampleRate'], wrap=2,
                                                   loop_start=0, frames=frames))

    entries = []
    for level, owners in links.items():
        profiles.clear()
        anim_records(level, sorted(owners), owners, sprite_clip=collect)
        for owner in sorted(owners):
            clips = profiles[owner]
            if {clip['name'] for clip in clips} != {'Hidden', 'Show', 'Hide'}:
                raise ValueError(f'Incomplete DreamPlatform sprite states: {owner}')
            entries.append(dict(owner=owner, authored=inventory[f'{level}-{owner}.json']['sprite'],
                                default=next(i for i, clip in enumerate(clips) if clip['name'] == 'Hidden'),
                                play=1, clips=clips))
    return entries, decoded


def anim_records(level, owners, dream_animators=(), *, sprite_clip=None, default_sprites=None, defaults_only=False):
    import zlib
    import export_enemy_particles as eep
    env, src = eep.room_level(level)
    files = {getattr(x, 'name', ''): x for x in env.files.values()}
    f = files[level]
    if owners is None:
        owners = [eep.tree(obj)['m_GameObject']['m_PathID'] for obj in f.objects.values() if obj.type.name == 'Animator']
    table = {owner if isinstance(owner, int) else owner[1] for owner in owners}

    def host(h, ref):
        if not ref or not ref.get('m_PathID'):
            return None, None
        if ref['m_FileID'] == 0:
            return h, h.objects.get(ref['m_PathID'])
        ext = h.externals[ref['m_FileID'] - 1].path.split('/')[-1]
        if ext not in files:
            env.load_file(str(src / ext))
            files.update({getattr(x, 'name', ''): x for x in env.files.values()})
        hh = files.get(ext)
        return hh, (hh.objects.get(ref['m_PathID']) if hh else None)

    def descendants(go_id):
        """{crc32 of the path below go_id: object path id} (AnimationClip binding paths)."""
        out = {}
        go = eep.tree(f.objects[go_id])
        tr = next((f.objects[c['component']['m_PathID']] for c in go['m_Component']
                   if f.objects.get(c['component']['m_PathID']) and f.objects[c['component']['m_PathID']].type.name == 'Transform'), None)
        stack = [(tr, '')] if tr else []
        while stack:
            t, path = stack.pop()
            for ch in eep.tree(t).get('m_Children', []):
                co = f.objects.get(ch['m_PathID'])
                if not co:
                    continue
                cgo = eep.tree(co)['m_GameObject']['m_PathID']
                name = eep.tree(f.objects[cgo])['m_Name']
                p = name if not path else path + '/' + name
                out[zlib.crc32(p.encode('utf-8'))] = cgo
                stack.append((co, p))
        return out

    out = []
    for owner in owners:
        local, owner = owner if isinstance(owner, tuple) else (owner, owner)  # pooled copies: (path id, owner)
        go = f.objects.get(local)
        if not go or go.type.name != 'GameObject':
            continue
        animator = None
        for c in eep.tree(go)['m_Component']:
            o = f.objects.get(c['component']['m_PathID'])
            if o and o.type.name == 'Animator':
                animator = eep.tree(o); break
        if not animator:
            continue
        h, ctrl = host(f, animator['m_Controller'])
        overrides = {}
        dream = owner in dream_animators
        if dream and ctrl and ctrl.type.name == 'AnimatorOverrideController':
            override_host = h
            data = eep.tree(ctrl)
            h, ctrl = host(override_host, data['m_Controller'])
            for entry in data.get('m_Clips', ()):
                original_host, original = host(override_host, entry['m_OriginalClip'])
                replacement_host, replacement = host(override_host, entry['m_OverrideClip'])
                if original and replacement:
                    overrides[original_host.name, original.path_id] = (replacement_host, replacement)
        if not ctrl or ctrl.type.name != 'AnimatorController':
            continue
        ct = eep.tree(ctrl)
        states = sorted({v for _, v in (ct.get('m_TOS') or []) if v and '.' not in v and '->' not in v and v not in ('Base Layer', 'GravityWeight')})
        clips = ct.get('m_AnimationClips') or []
        kids = None
        motion = default_anim_motion(ct) if animator.get('m_Enabled') and not dream else None
        for clip_index, ref in enumerate(clips):
            ch, co = host(h, ref)
            if not co:
                continue
            clip = eep.tree(co)
            if motion is not None and motion[0] == clip_index:
                kids = descendants(local)
                bindings = clip['m_ClipBindingConstant']
                targets = []
                for binding in bindings['genericBindings']:
                    target = kids.get(binding['path'], 0) if binding['path'] else owner
                    kind, attr = binding['typeID'], binding['attribute']
                    if kind == 4:
                        size = {1: 3, 2: 4, 3: 3, 4: 3}.get(attr, 1)
                        channels = {1: (6, 7, 255), 3: (8, 9, 255)}.get(attr, (255,) * size)
                    elif kind == 1 and attr == zlib.crc32(b'm_IsActive'):
                        channels = (3,)
                    elif kind == 212 and binding['isPPtrCurve'] and binding['customType'] == 23:
                        channels = (11,)
                    elif kind == 212 and attr == zlib.crc32(b'm_Enabled'):
                        channels = (10,)
                    else:
                        channels = (255,)
                    targets.extend((target if channel != 255 else 0, channel) for channel in channels)
                curves = default_anim_curves(clip, targets)
                packed = []
                for target, channel, keys in curves:
                    if channel == 11:
                        mapping = bindings['pptrCurveMapping']
                        indices = list(dict.fromkeys(int(key[-1]) for key in keys))
                        if not all(0 <= index < len(mapping) for index in indices) or len(indices) > 64:
                            continue
                        if default_sprites is not None:
                            default_sprites(target, [host(ch, mapping[index])[1] for index in indices])
                        frame = {index: number for number, index in enumerate(indices)}
                        keys = [(time, 0., 0., 0., frame[int(value)]) for time, _, _, _, value in keys]
                    if channel in (3, 10):
                        keys = [(time, 0., 0., 0., value) for time, _, _, _, value in keys]
                    packed.append((target, channel, keys))
                if packed:
                    out.append((owner, '@default-loop' if motion[1] else '@default-once',
                                float(clip['m_MuscleClip']['m_StopTime']), packed))
            if defaults_only:
                continue
            name = clip.get('m_Name', '')
            match = [s for s in states if (name.casefold().endswith(s.casefold()) if dream else name.endswith(s))]
            state = max(match, key=len) if match else (name if len(clips) == 1 else None)
            if not state:
                continue
            if dream:
                ch, co = overrides.get((ch.name, co.path_id), (ch, co))
                clip = eep.tree(co)
                if sprite_clip is not None:
                    sprite_clip(owner, state, clip, lambda ref: host(ch, ref)[1])
            mc = clip['m_MuscleClip']; data = mc['m_Clip']['data']
            if data['m_DenseClip']['m_CurveCount'] or data['m_ConstantClip']['data']:
                continue  # only streamed clips are read
            # curve index -> (target, kind) from the generic bindings, in order.
            targets = []
            for bnd in clip['m_ClipBindingConstant']['genericBindings']:
                if bnd['path'] == 0:
                    target = owner
                else:
                    if kids is None:
                        kids = descendants(owner)
                    target = kids.get(bnd['path'], 0)
                if bnd['typeID'] == 4 and bnd['attribute'] == 1:
                    targets += [(target, 4 if dream else 0), (target, 5 if dream else 1), (target, 2)]
                elif bnd['typeID'] == 1:
                    targets.append((target, 3))
                else:
                    targets.append((0, 255))  # not modelled
            curves = {}
            for t, keys in _streamed(data['m_StreamedClip']['data']):
                if not (-1e30 < t < 1e30):
                    continue
                for idx, a, b, c, d in keys:
                    if 0 <= idx < len(targets):
                        curves.setdefault(idx, []).append((t, a, b, c, d))
            kept = [(targets[i][0], targets[i][1], segs) for i, segs in sorted(curves.items())
                    if targets[i][1] != 255 and targets[i][0] in table]
            if kept:
                out.append((owner, state, float(mc['m_StopTime']), kept))
    return out


def anim_section(level, owners, dream_animators=()):
    return pack_anim_records(anim_records(level, owners, dream_animators))


def pack_anim_records(recs):
    if not recs:
        return b''
    data = bytearray(b'HRA1' + struct.pack('<I', len(recs)))
    for owner, state, length, curves in recs:
        data += ANIM_HEAD.pack(owner, state.encode('utf-8')[:31], length, len(curves))
        for target, kind, segs in curves:
            data += ANIM_CURVE.pack(target, kind, len(segs))
            for seg in segs:
                data += ANIM_SEGMENT.pack(*seg)
    return bytes(data)


def moving_hazard_clips(level, chains):
    candidates = sorted({owner for chain in chains for owner in chain})
    if not candidates:
        return []
    clips = []
    for owner, state, length, curves in anim_records(level, candidates, defaults_only=True):
        moving = {target for target, kind, keys in curves if kind in (6, 7) and target in candidates and
                  (len({value for _, _, _, _, value in keys}) > 1 or
                   any(cubic or quadratic or linear for _, cubic, quadratic, linear, _ in keys[:-1]))}
        if moving:
            clips.append((owner, state, length, [curve for curve in curves if curve[0] in moving and curve[1] in (6, 7)]))
    return clips


def can_export_default_anim(row, scene):
    if scene == 'Tutorial_01' or row.get('_fsm_actor'):
        return True
    components = row.get('components', {})
    return not any(key == 'HealthManager' or key.startswith('NPC') or
                   key in ('DialogueBox', 'ShopMenuStock') for key in components)


def default_anim_artwork(mapping, read):
    from PIL import Image

    by_level = {}
    for row in mapping['inventory']:
        # Additive-level rows carry a folder prefix ('level48/level48-5.json', Crossroads_10 / Fungus2_15); their
        # source files are not in this room's level map, so they get no default Animator art here.
        if '/' in row['go']:
            continue
        level, owner = row['go'].removesuffix('.json').rsplit('-', 1)
        if level.startswith('level') and owner.isdecimal():
            by_level.setdefault(level, {})[int(owner)] = row
    entries, decoded = [], {}
    for level, inventory in by_level.items():
        def collect(owner, objects):
            row = inventory.get(owner)
            if row is None or not can_export_default_anim(row, mapping['scene']):
                return
            frames = []
            for obj in objects:
                if obj is None:
                    key = '@null-sprite'
                    if key not in decoded:
                        decoded[key] = (Image.new('RGBA', (1, 1)), (0., 0., 1., 1.), 1.)
                elif obj.type.name == 'Sprite':
                    key = f'{obj.assets_file.name}-{obj.path_id}.json'
                    if key not in decoded:
                        sprite = obj.read()
                        image = sprite.image.convert('RGBA')
                        rect, pivot = sprite.m_Rect, sprite.m_Pivot
                        offset, ppu = sprite.m_RD.textureRectOffset, sprite.m_PixelsToUnits
                        left = (offset.x - pivot.x * rect.width) / ppu
                        bottom = (offset.y - pivot.y * rect.height) / ppu
                        decoded[key] = (image, (left, bottom, left + image.width / ppu, bottom + image.height / ppu), ppu)
                else:
                    raise ValueError(f'Animator sprite binding has type {obj.type.name}')
                frames.append(key)
            row['sprite'] = row['sprite'] or next((key for key in frames if key != '@null-sprite'), frames[0])
            row['_include_inactive'] = True
            entries.append(dict(owner=owner, authored=row['sprite'], default=0, play=0,
                                clips=[dict(name='@mecanim', fps=1, wrap=2, loop_start=0, frames=frames)]))

        anim_records(level, None, default_sprites=collect, defaults_only=True)
    return entries, decoded
