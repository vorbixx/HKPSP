"""Room object table (HRO3): the GameObjects a room's FSMs can reach.

Only FSM owners, their ancestors and everything below them are written (Shaman temple: 100 of 3001 objects):
FSM actions address objects through the owner, FindChild and variables set from those, and the PSP-1000 has no
room for the rest.

General room approach (docs/psp/best-port-plan.md section 3, option 2): the PSP FSM runtime needs the objects its
FSMs act on (SetMeshRenderer, SetCollider, ActivateGameObject, Tk2dPlayAnimation, positions). Instead of exporting
hand-picked objects, the builder writes all of them, keyed by the GameObject path id that room-fsms.bin (HRF1) uses.

Layout, little endian:
  'HRO3', u32 n, then n records of
  u32 owner, u32 parent owner (0: root), u32 renderer id (0: none), u32 collider id (0: none),
  f32 x, f32 y, f32 collider left, bottom, right, top (world bounds; zero without a collider),
  u8 flags, u8 pad[3], char name[32]
Collider bounds let FSM trigger actions (Trigger2dEvent, CheckTrackTriggerCount) test the hero without terrain data.
flags: 1 active (activeSelf; parents are checked at run time), 2 has FSM, 4 has renderer, 8 tk2d renderer, 16 has collider, 32 collider is trigger,
64 WaveEffectControl (the byte after the angle holds its accelStart x 10)
An optional trailing section follows the records (old tables end after them and stay valid):
  'HRB2', u32 k, then k records of u32 owner, f32 inertia, f32 angularDamping, f32 mass, u8 body flags, u8 pad[3]
  (older tables carry 'HRB1': the same without mass, read as mass 1)
  'HRC1': tags, component flags and BoxCollider2D offsets (tools/psp/export_room_components.py)
for every table object with a Rigidbody2D (body_record): the rotation state AddTorque2d / SetAngularVelocity2d /
SetVelocity2dIfFalse act on. Body flags: 1 FreezeRotation (m_Constraints bit 4), 2 kinematic, 4 static,
8 not simulated.
A second optional section follows (either may be absent):
  'HRL1', u32 k, then k records of u32 owner, u8 layer, u8 pad[3]
for every table object whose GameObject.m_Layer is not 0 (Default): GetLayer reads it, and trigger listeners admit
enemy bodies (layer 11 Enemies) by it.
A third optional section follows:
  'HRP1', u32 k, then k records of u32 owner, u16 n, u16 pad, then n x (f32 x, f32 y)
  'HRK1', u32 k, then k records of u32 owner, f32 world radius: objects whose collider is a CircleCollider2D. The
object's box is the circle's exact AABB, so its centre is the circle's; overlap tests use the circle itself.
the world outline (at the exported pose) of the trigger collider of an FSM object when its AABB is not exact: a
PolygonCollider2D (one path) or a rotated BoxCollider2D. Enemy trigger contacts test against it (Fungus3_05's Thorn
Colliders are 40-50 point outlines whose AABB covers enemies that never touch them).
The name's last byte (name[31], never part of the 31-character name) marks objects a C# DeactivateIfPlayerdataTrue/False
component switches by a PlayerData bool at scene start (1); 2 marks the renderer whose scene activation stands in
for its nearest marked ancestor (see mark_probes): the runtime applies the scene's activation predicate to
those only. Predicates that come from other FSMs' tests (the temple's gate Shaman) stay with the FSMs.

    python -I tools/psp/export_room_objects.py <scene export dir> --fsm-owners room-fsms.bin --out room-objects.bin
"""
import argparse
import json
import math
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from convert_terrain import paths, transform_point  # noqa: E402
from unity_transform import project  # noqa: E402
from scene_activation import source_bytes, SHARE_VERIFIED_READS  # noqa: E402


def ident(key):
    return int(str(key).rsplit('-', 1)[1].split('.')[0]) if key else 0


_JSON = {}
_UNITY = {}


def _read_original(scene, key):
    match = re.fullmatch(r'(level\d+)-(-?\d+)\.json', key)
    if not match:
        return None
    level, path_id = match.group(1), int(match.group(2))
    cache_key = (str(scene), level)
    if cache_key not in _UNITY:
        try:
            from export_enemy_particles import room_level, tree
            from export_room_prefabs import _ar
            env, _source = room_level(level)
            file = next((f for f in env.files.values() if getattr(f, 'name', '') == level), None)
            _UNITY[cache_key] = (file, tree, _ar)
        except (ImportError, OSError, RuntimeError):
            _UNITY[cache_key] = (None, None, None)
    file, tree, archive = _UNITY[cache_key]
    obj = file.objects.get(path_id) if file is not None else None
    return archive(tree(obj)) if obj is not None and tree is not None else None


def read_json(scene, key):
    # Transform chains share their parents: one room read the same files ~15k times (2026-11-29 profile,
    # 6.8 of 41 s of a scene conversion). Exports do not change while a converter runs.
    cached = _JSON.get((str(scene), key), _JSON)
    if cached is not _JSON:
        return cached
    value = None
    for sub in ('visuals', 'terrain', ''):
        p = scene / sub / key if sub else scene / key
        if not SHARE_VERIFIED_READS and not p.is_file():
            continue
        try:
            value = json.loads(source_bytes(p).decode('utf-8'))
        except (FileNotFoundError, IsADirectoryError):
            continue
        break
    if value is None:
        value = _read_original(scene, key)
    _JSON[(str(scene), key)] = value
    return value


def export_parts(scene):
    """The export folders of a room ([visuals, terrain]), or the folder itself for an additive level's flat export
    (tools/psp/additive_levels.py: Crossroads_10's visuals/level48)."""
    scene = Path(scene)
    return [scene / 'visuals', scene / 'terrain'] if (scene / 'visuals').is_dir() else [scene]


_PREFIXES = {}


def path_prefixes(folder):
    """{path id: file prefix} of the first '<prefix>-<id>.json' per id in folder, in glob order. One listing per folder:
    transform_chain globbed the folder once per component (2026-12-11 profile: 55k globs, 13 of 60 s of Crossroads_07)."""
    key = str(folder)
    if key not in _PREFIXES:
        out = {}
        for q in sorted(Path(folder).glob('*-*.json')):
            m = re.fullmatch(r'(.+?)-(-?\d+)\.json', q.name)
            if m:
                out.setdefault(int(m[2]), m[1])
        _PREFIXES[key] = out
    return _PREFIXES[key]


_SCANS = {}


def scan(folder):
    """One read of every export file in folder, kept per process: objects() runs twice per scene conversion and both
    it and breakable_remnants read every file (2026-12-12 profile: ~56k file reads, about a third of Crossroads_07).
    {'teleplane': names of GameObjects tagged Teleplane, 'remnants': sorted paths that list remnantParts}."""
    key = str(folder)
    if key not in _SCANS:
        tele, rem, registers = [], [], []
        for q in sorted(Path(folder).glob('*-*.json')):
            text = source_bytes(q).decode('utf-8', errors='replace')
            if '"m_Tag": 20045' in text and '"m_Name"' in text:
                tele.append(q.name)
            if '"remnantParts"' in text:
                rem.append(q)
            if '"subscribedEvent"' in text and '"targetFsm"' in text:
                registers.append(q.name)
        _SCANS[key] = dict(teleplane=tele, remnants=rem, registers=registers)
    return _SCANS[key]


def fsm_owners(path):
    if not path:
        return []
    b = Path(path).read_bytes()
    if b[:4] not in (b'HRF1', b'HRF2', b'HRF3'):
        raise ValueError(f'{path}: not HRF1/HRF2/HRF3')
    n = struct.unpack_from('<I', b, 4)[0]
    return list(struct.unpack_from(f'<{n}I', b, 8))


DEACTIVATORS = ('DeactivateIfPlayerdataFalse', 'DeactivateIfPlayerdataTrue')


def deactivated_by_component(scene, *maps):
    """GameObject path ids carrying a C# DeactivateIfPlayerdata component (as tools/scene_activation.py scans them)."""
    refs = set()

    def take(components):
        for group in components if isinstance(components, list) else [components or {}]:
            for kind in DEACTIVATORS:
                refs.update((group or {}).get(kind, ()))
    for m in maps:
        for components in (m.get('owner_components') or {}).values():
            take(components)
        for row in m.get('inventory', []):
            take(row.get('components'))
    out = set()
    for ref in refs:
        go = int(((read_json(scene, ref) or {}).get('m_GameObject') or {}).get('m_PathID') or 0)
        if go:
            out.add(go)
    return out


def fsm_object_refs(entries):
    """Local object pointers in decoded FSM variables and action parameters."""
    def visit(value):
        if isinstance(value, dict):
            if set(value) == {'go'} and type(value['go']) is int and value['go'] > 0:
                yield value['go']
            for child in value.values():
                yield from visit(child)
        elif isinstance(value, list):
            for child in value:
                yield from visit(child)
    owners = set()
    for _, _, fsm, _ in entries:
        owners.update(fsm.get('lookup_owners', ()))
        for field in ('variables', 'states'):
            owners.update(visit(fsm.get(field)))
    return owners


def fsm_activation_roots(entries):
    """Object roots whose children can be activated by an FSM action."""
    roots = set()
    for owner, _, fsm, _ in entries:
        lookup = {}
        for state in fsm.get('states', ()):
            for action in state.get('actions', ()):
                if action.get('type') not in ('FindChild', 'GetChild'):
                    continue
                params = action.get('params') or {}
                result = params.get('storeResult')
                name = params.get('childName')
                if isinstance(result, dict):
                    result = result.get('name') or result.get('var')
                if isinstance(name, dict):
                    name = name.get('value')
                if result and name:
                    target = params.get('gameObject', {'owner': True})
                    lookup[result] = owner if target.get('owner') else target.get('go', 0)
        for state in fsm.get('states', ()):
            for action in state.get('actions', ()):
                if not action.get('enabled', True) or action.get('type') not in (
                        'ActivateGameObject', 'ActivateAllChildren', 'SetActive'):
                    continue
                target = (action.get('params') or {}).get('gameObject', {'owner': True})
                if target.get('owner'):
                    roots.add(owner)
                elif type(target.get('go')) is int:
                    roots.add(target['go'])
                elif type(target.get('var')) is str and lookup.get(target['var']):
                    roots.add(lookup[target['var']])
    return roots


def objects(scene, owners_with_fsm, maps=None, *, parents_only=False, gameplay_only=False,
            scan_respawns=False, referenced=()):
    """Object rows of a room export; maps=(visuals map, terrain map) reads an additive level's flat export instead
    (tools/psp/additive_levels.py), whose ids the caller moves."""
    scene = Path(scene)
    if maps is None:
        joined = _additive_objects(scene, owners_with_fsm, parents_only=parents_only, referenced=referenced)
        # Owners of additive levels are rows of their own level only.
        first = min((b for _l, _f, b in __import__('additive_levels').levels(scene / 'visuals')), default=None)
        if first is not None:
            owners_with_fsm = [o for o in owners_with_fsm if o < first]
            referenced = [o for o in referenced if o < first]
        vis = json.loads((scene / 'visuals/room-visuals-map.json').read_text(encoding='utf-8'))
        supplement = scene / 'visuals/tk2d/manifest.json'
        if supplement.is_file():
            tk2d = json.loads(supplement.read_bytes())
            recovered = set(tk2d.get('recovered_owners', ()))
            rows = [dict(row, renderer='tk2d/' + row['_tk2d_mesh'], chain=row['chain'][1:])
                    for row in tk2d.get('inventory', ()) if row['go'] in recovered]
            if rows:
                vis['inventory'].extend(rows)
                vis.setdefault('owner_components', {}).update(tk2d['owner_components'])
        ter = json.loads((scene / 'terrain/terrain-map.json').read_text(encoding='utf-8'))
    else:
        joined = []
        vis, ter = maps
    default_clips = {}
    manifest_path = scene / 'visuals/tk2d/manifest.json'
    if manifest_path.is_file():
        manifest = json.loads(manifest_path.read_bytes())
        for animator in manifest.get('fsm_animators', ()) + manifest.get('lifecycle_animators', ()):
            if not animator.get('play_automatically'):
                continue
            index = animator.get('default_clip', -1)
            library = scene / 'visuals' / animator.get('library', '')
            if not isinstance(index, int) or index < 0 or not library.is_file():
                continue
            clips = (json.loads(library.read_bytes()).get('m_Structure') or {}).get('clips', ())
            if index < len(clips) and clips[index].get('name'):
                default_clips[ident(animator['owner'])] = clips[index]['name']
    rows = {}
    centipede_marker_positions = {}

    def centipede_marker(ref, level_number):
        path_id = ref.get('m_PathID', 0)
        if not path_id:
            return 0
        level = f'level{level_number}'
        if ref.get('m_FileID'):
            raise ValueError(f'{level}: nonlocal centipede marker {path_id}')
        key = f'{level}-{path_id}.json'
        transform = read_json(scene, key)
        if transform and transform.get('m_GameObject'):
            owner = transform['m_GameObject']['m_PathID']
            chain = transform_chain(scene, read_json(scene, f'{level}-{owner}.json') or {})
            if chain and all(read_json(scene, item) is not None for item in chain):
                centipede_marker_positions[owner] = transform_point([0, 0], [read_json(scene, item) for item in chain])
                return owner
        from export_enemy_particles import room_level, tree
        from export_room_prefabs import _ar
        env, _ = room_level(level)
        asset = next(file for file in env.files.values() if getattr(file, 'name', '') == level)
        marker = _ar(tree(asset.objects[path_id]))
        owner = marker['m_GameObject']['m_PathID']
        chain = [marker]
        while chain[-1]['m_Father']['m_PathID']:
            if len(chain) >= 64 or chain[-1]['m_Father']['m_FileID']:
                raise ValueError(f'{level}: invalid centipede marker hierarchy {path_id}')
            chain.append(_ar(tree(asset.objects[chain[-1]['m_Father']['m_PathID']])))
        centipede_marker_positions[owner] = transform_point([0, 0], chain)
        return owner

    def particle_owner(ref, level_number):
        path_id = ref.get('m_PathID', 0)
        if not path_id:
            return 0
        level = f'level{level_number}'
        if ref.get('m_FileID'):
            raise ValueError(f'{level}: nonlocal particle system {path_id}')
        from export_enemy_particles import room_level, tree
        env, _ = room_level(level)
        asset = next(file for file in env.files.values() if getattr(file, 'name', '') == level)
        return tree(asset.objects[path_id])['m_GameObject']['m_PathID']

    def centipede_dust(ref, level_number):
        owner = particle_owner(ref, level_number)
        if not owner:
            return 0
        level = f'level{level_number}'
        from export_enemy_particles import room_level, tree
        env, _ = room_level(level)
        asset = next(file for file in env.files.values() if getattr(file, 'name', '') == level)
        for item in tree(asset.objects[owner])['m_Component']:
            link = item['component']
            target = asset.objects.get(link['m_PathID'])
            if target and target.type.name == 'Transform':
                return centipede_marker(link, level_number)
        raise ValueError(f'{level}: missing centipede dust transform for owner {owner}')

    def row(go, chain, owners):
        owner = ident(go)
        r = rows.setdefault(owner, dict(owner=owner, chain=None, owners=None, renderer=0, collider=0,
                                        flags=0, colliders=[], default_clip=default_clips.get(owner)))
        # Audit rows carry no transform chain; a later inventory row of the same object fills it in.
        r['chain'] = r['chain'] or chain
        r['owners'] = r['owners'] or owners
        return r

    for item in vis['inventory'] + vis.get('mesh_renderer_audit', []):
        r = row(item['go'], item.get('chain'), item.get('owners'))
        if parents_only:
            continue
        renderer = item.get('renderer')
        if renderer:
            r['renderer'] = r['renderer'] or ident(renderer)
            # A renderer switched off in the scene file starts hidden; an FSM turns it on (Mines_35 Crystal Shaman's
            # Control enables Sprite Base with SetSpriteRenderer only in Broken, quakeLevel >= 2). The table showed it.
            if (read_json(scene, renderer) or {}).get('m_Enabled', 1) in (0, False):
                r['renderer_off'] = True
            components = item.get('components') or {}
            if not isinstance(components, dict):
                components = {}
            r['flags'] |= 4 | (8 if 'tk2dSprite' in components else 0)
        # WaveEffectControl (Shiny Item's White Wave): the wave grows, fades and switches itself off after its life;
        # without it the PSP kept the activated wave's baked glow on forever (user 2026-12-02).
        components = item.get('components') or {}
        wave = components.get('WaveEffectControl') if isinstance(components, dict) else None
        if wave:
            w = (read_json(scene, wave[0]) or {}).get('m_Structure') or {}
            r['flags'] |= 64
            r['wave'] = max(1, min(255, int(round(float(w.get('accelStart', 5)) * 10))))
        if 'active' in item and not item['active']:
            r['inactive'] = True
    # Enemy components the FSM bridge answers for (component byte bits 4 and 8): AlertRange (hero inside the object's
    # trigger, CheckAlertRange / FindAlertRange) and LineOfSightDetector (CheckCanSeeHero). components[i] belongs to
    # owners[i] in the terrain inventory.
    marks = {}
    for item in ter['inventory']:
        for comps, owner in zip(item.get('components') or [], item.get('owners') or []):
            if isinstance(comps, dict):
                # 32: SendEnemyMessageTrigger (the runtime disables the object's enemy_message FSM and runs the component).
                bits = (4 if 'AlertRange' in comps else 0) | (8 if 'LineOfSightDetector' in comps else 0) |                     (32 if 'SendEnemyMessageTrigger' in comps else 0)
                if bits:
                    marks[ident(owner)] = marks.get(ident(owner), 0) | bits
    # Bit 16: the GameObject's tag is Teleplane (m_Tag 20045), the one tag enemy FSMs look objects up by
    # (GetRandomObject withTag: Baby Centipede and other burrowers' dig points, 11 rooms).
    for part in (() if parents_only else export_parts(scene)):
        for name in scan(part)['teleplane']:
            marks[ident(name)] = marks.get(ident(name), 0) | 16
    damage_owners = {}
    for item in ter['inventory']:
        r = row(item['go'], item.get('chain'), item.get('owners'))
        components = item.get('components') or ()
        if scan_respawns and not parents_only and isinstance(components, list) and components and components[0]:
            for ref in components[0].get('DamageHero', ()):
                damage = read_json(scene, ref) or {}
                fields = damage.get('m_Structure') or {}
                amount, hazard = fields.get('damageDealt', 0), fields.get('hazardType', 0)
                if damage.get('m_Enabled', True) and hazard in (2, 3) and isinstance(amount, int) and 0 < amount <= 255:
                    chain_ids = tuple(map(ident, item.get('owners') or (item['go'],)))
                    damage_owners.setdefault(r['owner'], (chain_ids, item['go'], amount, hazard, bool(fields.get('shadowDashHazard'))))
        if not parents_only and not r['collider']:
            r['collider'] = ident(item['collider'])
            c = read_json(scene, item['collider']) or {}
            r['flags'] |= 16 | (32 if c.get('m_IsTrigger') else 0)
            r['shape'] = (c, item.get('type') or 'BoxCollider2D', item.get('chain'))
            r['colliders'].append((c, item.get('type') or 'BoxCollider2D', item.get('chain')))
        elif ident(item['collider']) != r['collider']:
            # More solid colliders on the same GameObject (Break Floor: a box and the 55-unit floor strip). Deactivating
            # the GameObject switches all of them off, so they follow the object (HRX1); the row keeps the first one,
            # the collider SetCollider and the trigger checks act on.
            c = read_json(scene, item['collider']) or {}
            r['colliders'].append((c, item.get('type') or 'BoxCollider2D', item.get('chain')))
            if c.get('m_Enabled', 1) and not c.get('m_IsTrigger'):
                r.setdefault('extra', []).append(ident(item['collider']))
    for go in owners_with_fsm:
        rows.setdefault(go, dict(owner=go, chain=None, owners=None, renderer=0, collider=0, flags=0))['flags'] |= 2
    gameplay_owners = {}
    entry_events = {}
    kill_events = {}
    dream_detectors = {}
    dream_platforms = {}
    drop_platforms = {}
    lift_platforms = {}
    flip_platforms = {}
    centipedes = {}
    centipede_sections = set()
    bridge_levers = {}
    component_strikes = {}
    event_registers = {}

    def strike_origin(prefab, *, owner=0, origin_ref=None):
        if not prefab or not prefab.get('m_PathID'):
            return None
        import export_enemy_particles as eep
        level = f'level{lvl}'
        env, _ = eep.room_level(level)
        asset = next(asset for asset in env.files.values() if getattr(asset, "name", None) == level)
        file_id = prefab['m_FileID']
        source = asset.externals[file_id - 1].path.split('/')[-1] if file_id else level
        if (source, prefab['m_PathID']) != ('resources.assets', 7281):
            raise ValueError(f'{level}: unsupported component strike prefab {source}:{prefab["m_PathID"]}')
        from export_room_prefabs import _ar
        link = origin_ref
        if link is None:
            game_object = _ar(eep.tree(asset.objects[owner]))
            components = game_object.get('m_Component') or game_object.get('m_Components') or ()
            for component in components:
                ref = component.get('component', component.get('m_Component', component))
                if not ref['m_FileID'] and asset.objects[ref['m_PathID']].type.name == 'Transform':
                    link = ref
                    break
        chain = []
        while link and link['m_PathID']:
            if len(chain) >= 64 or link['m_FileID']:
                raise ValueError(f'{level}: invalid strike origin hierarchy')
            transform = _ar(eep.tree(asset.objects[link['m_PathID']]))
            chain.append(transform)
            link = transform['m_Father']
        if not chain:
            raise ValueError(f'{level}: missing component strike transform')
        return project((0, 0, 0), chain)

    def bridge_link(ref):
        if not ref or ref.get('m_FileID') or not ref.get('m_PathID'):
            raise ValueError(f'level{lvl}: invalid bridge component link {ref}')
        return read_json(scene, f"level{lvl}-{ref['m_PathID']}.json") or {}

    def bridge_owner(ref):
        return bridge_link(ref)['m_GameObject']['m_PathID']
    rubble_owners = set()
    shadow_gates = {}
    activate_contacts = {}
    gameplay_targets = set()
    statue_starts = {}
    statue_assets = None

    def boss_scene(ref):
        nonlocal statue_assets
        if not ref['m_PathID']:
            return None
        if statue_assets is None:
            from export_room_prefabs import Assets
            statue_assets = Assets()
        asset = statue_assets.file('level' + lvl)
        if ref['m_FileID']:
            asset = statue_assets.file(asset.externals[ref['m_FileID'] - 1].path.split('/')[-1])
        return asset.objects[ref['m_PathID']].read_typetree()
    infected_roots = set()
    lvl = scene_level(vis)

    def local_owner(ref):
        if not ref or ref.get('m_FileID') or not ref.get('m_PathID'):
            return 0
        component = read_json(scene, f"level{lvl}-{ref['m_PathID']}.json") or {}
        return int((component.get('m_GameObject') or {}).get('m_PathID') or 0)

    def collider_kind(ref):
        if not ref or ref.get('m_FileID') or not ref.get('m_PathID'):
            return 0
        component = read_json(scene, f"level{lvl}-{ref['m_PathID']}.json") or {}
        return 2 if 'm_Radius' in component else 3 if 'm_Points' in component else 1

    def direct_children(owner):
        game_object = read_json(scene, f'level{lvl}-{owner}.json') or {}
        for item in game_object.get('m_Component') or game_object.get('m_Components') or ():
            ref = item.get('component', item.get('m_Component', item))
            if not isinstance(ref, dict) or ref.get('m_FileID') or not ref.get('m_PathID'):
                continue
            transform = read_json(scene, f"level{lvl}-{ref['m_PathID']}.json") or {}
            if 'm_Children' in transform:
                # Transform references: local_owner gives the child's GameObject, the id of its row.
                return tuple(child for child in map(local_owner, transform['m_Children']) if child)
        return ()
    if not parents_only:
        lift_platforms = lift_platform_links(ter, lambda key: read_json(scene, key))
        gameplay_targets.update(lift_platforms)
        for part1, part2 in lift_platforms.values():
            gameplay_targets.update((part1, part2))
        from breakable_hierarchy import scene_objects
        from export_room_components import LIFECYCLE_SCRIPTS, collect_lifecycle, animator_owner
        for item in (*vis['inventory'], *scene_objects(vis)):
            components = item.get('components') or {}
            if not isinstance(components, dict):
                continue
            for kind in ('InfectedBurstLarge', 'BreakableInfectedVine'):
                for ref in components.get(kind, ()):
                    component = read_json(scene, ref) or {}
                    data = component.get('m_Structure', {})
                    if not component.get('m_Enabled', True):
                        continue
                    effects = data.get('effects') or []
                    links = ([effects] if effects else []) if kind == 'InfectedBurstLarge' else [*effects, *data.get('blobs', [])]
                    for link in links:
                        if link.get('m_FileID') or not link.get('m_PathID'):
                            continue
                        key = f"level{lvl}-{link['m_PathID']}.json"
                        chain = transform_chain(scene, read_json(scene, key) or {})
                        if chain:
                            infected_roots.add(ident(key))
                            row(key, chain, chain_owners(scene, chain, lvl))
        for mapping in (vis, ter):
            groups = list(mapping.get('owner_components', {}).values())
            groups.extend(item.get('components') for item in mapping['inventory'])
            groups.extend(item.get('components') for item in mapping.get('mesh_renderer_audit', ()))
            if mapping is vis:
                indexed = vis.get('source_sha256', {}).keys() | ter.get('source_sha256', {}).keys()
                groups.append({'EventRegister': [ref for part in export_parts(scene)
                                                 for ref in scan(part)['registers'] if ref in indexed]})
            for group in groups:
                for components in group if isinstance(group, list) else (group,):
                    for kind in (*LIFECYCLE_SCRIPTS, 'SendFSMEventOnEntry', 'EnemyKillEventListener', 'EventRegister', 'PushableRubble', 'DreamPlant', 'DreamPlatform', 'DropPlatform', 'FlipPlatform', 'BigCentipede', 'BigCentipedeSection', 'BridgeLever', 'BossStatue', 'ShadowGateColliderControl', 'ActivateChildrenOnContact'):
                        for ref in (components or {}).get(kind, ()):
                            component = read_json(scene, ref) or {}
                            owner = int((component.get('m_GameObject') or {}).get('m_PathID') or 0)
                            if owner and component.get('m_Enabled', 1):
                                if kind == 'RespawnMarker':
                                    marker = read_json(scene, f'level{lvl}-{owner}.json') or {}
                                    if marker.get('m_Tag') != 20005:
                                        continue
                                    data = component.get('m_Structure', component)
                                    if data.get('respawnFacingRight'):
                                        marks[owner] = marks.get(owner, 0) | 64
                                if kind == 'BossStatue':
                                    from export_room_components import statue_start
                                    if owner not in statue_starts:
                                        startup = statue_start(component, boss_scene)
                                        if startup:
                                            statue_starts[owner] = startup
                                            _, _, unlock, locked, alt, _ = startup
                                            gameplay_targets.update((owner, *unlock, *locked))
                                            if alt:
                                                gameplay_targets.add(alt)
                                elif kind == 'PushableRubble':
                                    rubble_owners.add(owner)
                                elif kind == 'SendFSMEventOnEntry':
                                    data = component.get('m_Structure', component)
                                    target = data.get('fsm') or {}
                                    if not target.get('m_FileID') and target.get('m_PathID') and data.get('fsmEvent'):
                                        entry_events.setdefault(owner, {})[ref] = (target['m_PathID'], data['fsmEvent'])
                                elif kind == 'DreamPlatform':
                                    dream_platforms[owner] = dream_platform_refs(
                                        component, lambda pid: read_json(scene, f'level{lvl}-{pid}.json'))
                                elif kind == 'DropPlatform':
                                    link = drop_platform_refs(component, lambda pid: read_json(scene, f'level{lvl}-{pid}.json'))
                                    if link:
                                        drop_platforms[owner] = link
                                elif kind == 'FlipPlatform':
                                    animator = animator_owner(component, lambda pid: read_json(scene, f'level{lvl}-{pid}.json'))
                                    if animator and rows.get(owner, {}).get('collider'):
                                        data = component.get('m_Structure', component)
                                        links = (data.get(field) or {} for field in ('strikeEffect', 'topSpikes', 'bottomSpikes'))
                                        flip_platforms[owner] = (animator,
                                                                 *(0 if ref.get('m_FileID') else ref.get('m_PathID', 0) for ref in links),
                                                                 *(particle_owner(data.get(field) or {}, lvl)
                                                                   for field in ('crystalParticles', 'crystalHitParticles')))
                                        prefab = data.get('nailStrikePrefab')
                                        if prefab and prefab.get('m_PathID'):
                                            component_strikes[owner] = strike_origin(prefab, owner=owner)
                                elif kind == 'BigCentipede':
                                    data = component['m_Structure']
                                    damage = next((item['m_Structure'] for key in components.get('DamageHero', ())
                                                   if (item := read_json(scene, key)) and item.get('m_Enabled')), {})
                                    centipedes[owner] = (*(centipede_marker(data.get(field) or {}, lvl)
                                                           for field in ('entry', 'exit')),
                                                         data['moveSpeed'], data['burrowTime'],
                                                         int(damage.get('damageDealt', 0)), int(damage.get('hazardType', 0)),
                                                         bool(damage.get('shadowDashHazard')),
                                                         *(centipede_dust(data.get(field) or {}, lvl)
                                                           for field in ('entryDust', 'exitDust')))
                                elif kind == 'BigCentipedeSection':
                                    centipede_sections.add(owner)
                                    key = f'level{lvl}-{owner}.json'
                                    chain = transform_chain(scene, read_json(scene, key) or {}, f'level{lvl}')
                                    if chain:
                                        row(key, chain, chain_owners(scene, chain, lvl))
                                elif kind == 'ShadowGateColliderControl':
                                    data = component.get('m_Structure', component)
                                    collider = data.get('disableCollider') or {}
                                    shadow_gates[owner] = (local_owner(collider), collider_kind(collider))
                                elif kind == 'ActivateChildrenOnContact':
                                    data = component.get('m_Structure', component)
                                    circle = data.get('circleCollider') or {}
                                    box = data.get('boxCollider') or {}
                                    flags = 1 if data.get('skipInUltrawide') else 0
                                    activate_contacts[owner] = (local_owner(circle), collider_kind(circle),
                                                                 local_owner(box), collider_kind(box), flags,
                                                                 float(data.get('ultrawideThreshold', 0.01)))
                                    gameplay_targets.update(direct_children(owner))
                                elif kind == 'BridgeLever':
                                    data = component['m_Structure']
                                    sections = []
                                    for ref in data['sections']:
                                        section = bridge_link(ref)
                                        links = section['m_Structure']
                                        section_owner = section['m_GameObject']['m_PathID']
                                        section_go = read_json(scene, f'level{lvl}-{section_owner}.json') or {}
                                        chain = transform_chain(scene, section_go)
                                        if not chain:
                                            raise ValueError(f'level{lvl}: bridge section {section_owner} has no transform')
                                        baked_z = project((0, 0, 0), [read_json(scene, key) for key in chain])[2]
                                        if not math.isfinite(baked_z):
                                            raise ValueError(f'level{lvl}: invalid bridge depth for {section_owner}')
                                        sections.append((section_owner,
                                                         *(bridge_owner(links[field]) for field in
                                                           ('sectionAnim', 'fenceAnim', 'fenceRenderer')),
                                                         *(bridge_owner(links[field]) if links.get(field, {}).get('m_PathID') else 0
                                                           for field in ('source', 'fenceSource')), baked_z))
                                    from export_room_components import bridge_switch_audio
                                    bridge_levers[owner] = (bridge_owner(data['bridgeCollider']),
                                                             data['playerDataBool'], sections,
                                                             bridge_switch_audio(f'level{lvl}', data))
                                    prefab = data.get('strikeNailPrefab')
                                    if prefab and prefab.get('m_PathID'):
                                        component_strikes[owner] = strike_origin(prefab, origin_ref=data['hitOrigin'])
                                elif kind == 'DreamPlant':
                                    data = component.get('m_Structure', component)
                                    pointer = data.get('heroDetector') or {}
                                    if not pointer.get('m_FileID') and pointer.get('m_PathID'):
                                        detector = read_json(scene, f"level{lvl}-{pointer['m_PathID']}.json") or {}
                                        target = (detector.get('m_GameObject') or {}).get('m_PathID')
                                        if target and detector.get('m_Enabled', 1):
                                            dream_detectors[owner] = target
                                elif kind == 'EventRegister':
                                    data = component.get('m_Structure', component)
                                    event = str(data.get('subscribedEvent') or '').strip()
                                    target = data.get('targetFsm') or {}
                                    if event and not target.get('m_FileID'):
                                        event_registers.setdefault(owner, {})[ref] = (target.get('m_PathID', 0), event)
                                elif kind == 'EnemyKillEventListener':
                                    pointer = component.get('m_Structure', component).get('killEvent') or {}
                                    pid = pointer.get('m_PathID')
                                    if pid and not pointer.get('m_FileID'):
                                        register = read_json(scene, f'level{lvl}-{pid}.json') or {}
                                        data = register.get('m_Structure', register)
                                        event = data.get('subscribedEvent', '')
                                        register_owner = (register.get('m_GameObject') or {}).get('m_PathID', 0)
                                        target = data.get('targetFsm') or {}
                                        if event.strip() and register_owner and not target.get('m_FileID'):
                                            kill_events.setdefault(owner, {})[pid] = (register_owner, target.get('m_PathID', 0), event)
                                else:
                                    collect_lifecycle(gameplay_owners, owner, kind, component,
                                                      lambda pid: read_json(scene, f'level{lvl}-{pid}.json'))
        for owner, (_, animator, targets, *_) in gameplay_owners.items():
            gameplay_targets.update(targets)
            if animator:
                gameplay_targets.add(animator)
        gameplay_targets.update(dream_detectors.values())
        gameplay_targets.update(dream_detectors)
        gameplay_targets.update(dream_platforms)
        for animator, outer, inner, _ in dream_platforms.values():
            gameplay_targets.update(link for link in (animator, outer, inner) if link)
        gameplay_targets.update(drop_platforms)
        gameplay_targets.update(flip_platforms)
        gameplay_targets.update(centipedes)
        gameplay_targets.update(centipede_sections)
        gameplay_targets.update(bridge_levers)
        for collider, _, sections, _ in bridge_levers.values():
            gameplay_targets.add(collider)
            gameplay_targets.update(owner for links in sections for owner in links[:6] if owner)
        for entry, exit_, _, _, _, _, _, entry_dust, exit_dust in centipedes.values():
            gameplay_targets.update(target for target in (entry, exit_, entry_dust, exit_dust) if target)
        for links in flip_platforms.values():
            gameplay_targets.update(link for link in links if link)
        for animator, collider, strike, *_ in drop_platforms.values():
            gameplay_targets.update(link for link in (animator, collider, strike) if link)
        for owner in (gameplay_owners.keys() | gameplay_targets | entry_events.keys() | kill_events.keys() |
                      event_registers.keys() | rubble_owners | shadow_gates.keys() |
                      activate_contacts.keys()):
            rows.setdefault(owner, dict(owner=owner, chain=None, owners=None, renderer=0, collider=0, flags=0))
    # Every GameObject below an FSM owner gets a row, renderer or collider or not: FSMs find them by name (FindChild)
    # and use them as points. Fungus1_01's Moss Walker casts its turn rays from its bare Edge / Wall / Ground Range
    # children; without rows FindChild found nothing and the walker turned on the spot (2026-12-06).
    touch_roots = set()
    touch_emitters = {}
    if not parents_only:
        for touch in vis.get('touch_shakes', ()):
            if touch.get('emitter'):
                emitter = touch['emitter']
                emitter_chain = transform_chain(scene, read_json(scene, emitter) or {})
                rows.setdefault(ident(emitter), row(emitter, emitter_chain, chain_owners(scene, emitter_chain, lvl)))
                emitter_id = ident(emitter)
                touch_emitters[emitter_id] = touch_emitters.get(emitter_id, 0) + touch['emit']
            key = touch['trigger']
            trigger = read_json(scene, key) or {}
            chain = transform_chain(scene, trigger)
            record = row(key, chain, chain_owners(scene, chain, lvl))
            for part in trigger.get('m_Components', ()):
                col = part['m_Component']
                col_key = f"level{lvl}-{col['m_PathID']}.json"
                shape = read_json(scene, col_key) or {}
                if col['m_FileID'] or not shape.get('m_Enabled') or not shape.get('m_IsTrigger') or 'm_Size' not in shape:
                    continue
                record['collider'] = ident(col_key)
                record['flags'] |= 16 | 32
                record['shape'] = (shape, 'BoxCollider2D', chain)
                touch_roots.add(record['owner'])
                break
    from export_room_components import moving_hazard_clips
    hazard_motion = {}
    for clip in moving_hazard_clips('level' + lvl, [record[0] for record in damage_owners.values()]):
        hazard_motion.setdefault(clip[0], []).append(clip)
    movers = {curve[0] for clips in hazard_motion.values() for clip in clips for curve in clip[3]}
    gameplay_roots = gameplay_owners.keys() | gameplay_targets | entry_events.keys() | kill_events.keys() | event_registers.keys() | rubble_owners | touch_roots | touch_emitters.keys() | infected_roots | hazard_motion.keys()
    anchors = set()
    for owner in referenced:
        key = f'level{lvl}-{owner}.json'
        source = read_json(scene, key) or {}
        if not source:
            continue
        chain = transform_chain(scene, source, collection=f'level{lvl}')
        if not chain or not all(read_json(scene, item) is not None for item in chain):
            continue
        anchors.add(owner)
        rows.setdefault(owner, dict(owner=owner, chain=chain, owners=chain_owners(scene, chain, lvl),
                                    renderer=0, collider=0, flags=0))
    todo = list(owners_with_fsm) + sorted(gameplay_roots)
    seen = set(todo)
    while todo:
        go = todo.pop()
        g = read_json(scene, f'level{lvl}-{go}.json') or {}
        chain = transform_chain(scene, g)
        t = read_json(scene, chain[0]) if chain else None
        for c in (t or {}).get('m_Children') or []:
            if c.get('m_FileID'):
                continue
            ct = read_json(scene, f"level{lvl}-{c['m_PathID']}.json") or {}
            cg = int((ct.get('m_GameObject') or {}).get('m_PathID') or 0)
            if cg and cg not in seen:
                seen.add(cg); todo.append(cg)
                rows.setdefault(cg, dict(owner=cg, chain=None, owners=None, renderer=0, collider=0, flags=0))
    # Every ancestor gets a row, renderer or not: reachability walks parents through it, and the runtime needs its
    # activeSelf. Without one the Shaman temple's White Flash under the inactive 'VS Summon Fx' was dropped from
    # the table, so nothing hid its baked glow and the temple looked fogged (user 2026-12-01).
    for r in list(rows.values()):
        owners = r['owners'] or []
        if not owners and ((gameplay_roots and r['owner'] in seen) or r['owner'] in anchors):
            data = read_json(scene, f"level{lvl}-{r['owner']}.json") or {}
            owners = chain_owners(scene, transform_chain(scene, data), lvl)
        for i, key in enumerate(owners[1:], 1):
            rows.setdefault(ident(key), dict(owner=ident(key), chain=None, owners=owners[i:], renderer=0,
                                             collider=0, flags=0))
    remnants = set() if parents_only else breakable_remnants(scene, lvl)
    switched = set() if parents_only else deactivated_by_component(scene, vis, ter)
    out = []
    for r in sorted(rows.values(), key=lambda r: r['owner']):
        if parents_only and r['owners'] and len(r['owners']) > 1 and ident(r['owners'][1]):
            out.append(dict(owner=r['owner'], parent=ident(r['owners'][1])))
            continue
        g = read_json(scene, f"level{lvl}-{r['owner']}.json") or {}
        name = g.get('m_Name', '')
        x = y = angle = 0.0
        scale_x = scale_y = 1.0
        resolved_chain = transform_chain(scene, g, f'level{lvl}')
        chain = resolved_chain or r['chain']
        if resolved_chain:
            r['chain'] = resolved_chain
            if r.get('shape'):
                shape, kind, _ = r['shape']
                r['shape'] = (shape, kind, resolved_chain)
        if chain and not parents_only:
            ts = [read_json(scene, k) for k in chain]
            if all(ts):
                local_scale = ts[0].get('m_LocalScale') or {}
                scale_x = float(local_scale.get('m_X', 1.0))
                scale_y = float(local_scale.get('m_Y', 1.0))
                if not math.isfinite(scale_x) or not math.isfinite(scale_y):
                    raise ValueError(f'{r["owner"]}: non-finite local scale')
                try:
                    x, y = transform_point([0, 0], ts)
                    angle = world_z_angle(ts)
                except ValueError:
                    # The object's own rotation is out of the plane (particle systems turned about x): its origin is
                    # still its localPosition through the parents, which its own rotation and scale do not move.
                    # Without this every such emitter sat at (0, 0) (Crossroads_10 Destroy Dust, the gate dust).
                    lp = ts[0].get('m_LocalPosition') or {}
                    try:
                        own = [float(lp.get('m_X', 0)), float(lp.get('m_Y', 0))]
                        x, y = transform_point(own, ts[1:]) if len(ts) > 1 else own
                    except ValueError:
                        pass
        owners = r['owners'] or chain_owners(scene, chain, lvl)
        # The object's own active flag (activeSelf); the runtime walks the parents, so a child under an inactive
        # parent starts when the parent is activated (Knight Cutscene Animator under Knight Get Fireball).
        active = (read_json(scene, owners[0]) or {}).get('m_IsActive', True) if owners else g.get('m_IsActive', True)
        parent = ident(owners[1]) if owners and len(owners) > 1 else 0
        # owners chains come from room-visuals-map.json, built before a private copy filled missing Transforms
        # (tools/fill_room_export.py): fall back to the object's own Transform father (Town main_tent under the
        # grimm_tents FSM that hides the tents while troupeInTown is false).
        if not parent and chain:
            tr = read_json(scene, chain[0]) or {}
            fa = int((tr.get('m_Father') or {}).get('m_PathID') or 0)
            if fa:
                ft = read_json(scene, f"{chain[0].rsplit('-', 1)[0]}-{fa}.json") or {}
                parent = int((ft.get('m_GameObject') or {}).get('m_PathID') or 0)
        if parents_only:
            out.append(dict(owner=r['owner'], parent=parent))
            continue
        if r['owner'] in remnants:
            active = False
        if r['owner'] in centipede_marker_positions:
            x, y = centipede_marker_positions[r['owner']]
        bounds = collider_bounds(scene, r.get('shape'), chain)
        colliders = []
        for component, kind, component_chain in r.get('colliders', ()):
            cbounds = collider_bounds(scene, (component, kind, component_chain), chain)
            colliders.append(dict(kind=kind, bounds=cbounds, trigger=bool(component.get('m_IsTrigger')), enabled=bool(component.get('m_Enabled', 1))))
        collider_disabled = bool(r.get('shape') and not r['shape'][0].get('m_Enabled', 1))
        out.append(dict(owner=r['owner'], parent=parent, renderer=r['renderer'], collider=r['collider'],
                        x=float(x), y=float(y), scale_x=scale_x, scale_y=scale_y, angle=float(angle), bounds=bounds,
                        flags=r['flags'] | (1 if active else 0), name=name, wave=r.get('wave', 0),
                        collider_disabled=collider_disabled, renderer_disabled=False, colliders=colliders,
                        default_clip=default_clips.get(r['owner']),
                        component_off=int(r['owner'] in switched) | marks.get(r['owner'], 0), extra=r.get('extra', []),
                        shadow_gate=shadow_gates.get(r['owner']),
                        activate_contact=activate_contacts.get(r['owner'])))
    if owners_with_fsm or gameplay_only or anchors:
        from export_room_health import HIT_PREFABS
        receivers = {ident(item['go']) for item in (*vis['inventory'], *vis.get('mesh_renderer_audit', ()))
                     if isinstance(item.get('components'), dict) and HIT_PREFABS.keys() & item['components'].keys()}
        out = reachable(out, set(owners_with_fsm) | gameplay_roots | receivers, anchors=anchors)
    if parents_only:
        return out + joined
    for record in out:
        if record['owner'] in statue_starts:
            record['statue_start'] = statue_starts[record['owner']]
    mark_probes(out)
    detectors = {row['owner'] for row in out if row['flags'] & 48 == 48}
    # After the probes: a probe is a renderer the scene hides, whatever its own enabled flag.
    off = {o for o, r in rows.items() if r.get('renderer_off')}
    parents = {row['owner']: row['parent'] for row in out}
    segments = {owner: [] for owner in centipedes}
    for section in sorted(centipede_sections):
        parent = parents.get(section)
        for _ in range(64):
            if not parent:
                break
            if parent in segments:
                segments[parent].append(section)
                break
            parent = parents.get(parent)
    for o in out:
        if o['owner'] in hazard_motion:
            o['hazard_motion'] = hazard_motion[o['owner']]
        damage = damage_owners.get(o['owner'])
        if damage and o['flags'] & 16 and movers.intersection(damage[0]):
            o['moving_damage_source'] = damage[1]
            o['moving_damage'] = damage[2:]
        if o['owner'] in centipedes:
            o['centipede'] = (*centipedes[o['owner']], segments[o['owner']])
        if o['owner'] in component_strikes:
            x, y, z = component_strikes[o['owner']]
            o['component_strike'] = (0., 0., z) if o['owner'] in flip_platforms else (x - o['x'], y - o['y'], z)
        if o['owner'] in bridge_levers:
            o['bridge_lever'] = bridge_levers[o['owner']]
        if o['owner'] in gameplay_owners:
            o['gameplay'] = gameplay_owners[o['owner']]
        if o['owner'] in rubble_owners:
            o['rubble'] = True
        if o['owner'] in touch_roots:
            o['touch_shake'] = True
        if o['owner'] in touch_emitters:
            o['touch_emitter'] = touch_emitters[o['owner']]
        if o['owner'] in infected_roots:
            o['infected_root'] = True
        if o['owner'] in entry_events:
            o['entry_events'] = list(entry_events[o['owner']].values())
        if dream_detectors.get(o['owner']) in detectors:
            o['dream_detector'] = dream_detectors[o['owner']]
        if o['owner'] in dream_platforms:
            animator, outer, inner, flags = dream_platforms[o['owner']]
            o['dream_platform'] = (animator, outer if outer in detectors else 0,
                                   inner if inner in detectors else 0, flags)
        if o['owner'] in drop_platforms:
            o['drop_platform'] = drop_platforms[o['owner']]
        if o['owner'] in lift_platforms:
            o['lift_platform'] = lift_platforms[o['owner']]
        if o['owner'] in flip_platforms:
            o['flip_platform'] = flip_platforms[o['owner']]
        if o['owner'] in kill_events:
            o['kill_events'] = list(kill_events[o['owner']].values())
        if o['owner'] in event_registers:
            o['event_registers'] = list(event_registers[o['owner']].values())
        if o['owner'] in off:
            o['renderer_disabled'] = True
    if scan_respawns:
        from export_room_components import authored_noninventory_objects
        by_owner = {row['owner']: row for row in out}
        for marker in authored_noninventory_objects('level' + lvl):
            row = by_owner.get(marker['owner'])
            if row is None:
                out.append(marker)
                continue
            flags, animator, targets, *speeds = row.get('gameplay', (0, 0, ()))
            row['gameplay'] = (flags | marker['gameplay'][0], animator, targets, *speeds)
            if marker['gameplay'][0] & 128:
                row.update(x=marker['x'], y=marker['y'],
                           component_off=(row['component_off'] & ~64) | marker['component_off'])
    for o in out:
        layer = int((read_json(scene, f"level{scene_level(vis)}-{o['owner']}.json") or {}).get('m_Layer', 0) or 0)
        if layer:
            o['layer'] = layer
    problems = []
    chains = {r['owner']: r['chain'] for r in rows.values() if r.get('chain')}
    for o in out:
        b = body_record(scene, scene_level(vis), o['owner'], problems, chains.get(o['owner']))
        if b:
            o['body'] = b
    for x in problems:
        print(f'{scene.name}: Rigidbody2D inertia not exported for {x}', file=sys.stderr)
    for o in out:
        r = rows.get(o['owner']) or {}
        shape = r.get('shape')
        if not shape or not (o['flags'] & 2) or not (o['flags'] & 32):
            continue
        c, kind, own_chain = shape
        if kind not in ('PolygonCollider2D', 'BoxCollider2D') or (kind == 'BoxCollider2D' and not o.get('angle')):
            continue
        ts = [read_json(scene, k) for k in (own_chain or chains.get(o['owner']) or [])]
        if not ts or not all(ts):
            continue
        try:
            pts = [transform_point(pt, ts) for path in paths(c, kind) for pt in path]
        except (ValueError, KeyError, TypeError):
            continue
        if 3 <= len(pts) <= 1024:
            o['outline'] = [(float(x), float(y)) for x, y in pts]
    # Circle colliders (alert ranges, chaser triggers): the radius times max |lossy scale| (Unity's CircleCollider2D).
    for o in out:
        shape = (rows.get(o['owner']) or {}).get('shape')
        if not shape or not (o['flags'] & 16) or shape[1] != 'CircleCollider2D':
            continue
        c, _kind, own_chain = shape
        ts = [read_json(scene, k) for k in (own_chain or chains.get(o['owner']) or [])]
        if not ts or not all(ts):
            continue
        sx = sy = 1.0
        for t in ts:
            sx *= abs(float(t['m_LocalScale']['m_X'])); sy *= abs(float(t['m_LocalScale']['m_Y']))
        r = float(c.get('m_Radius', 0)) * max(sx, sy)
        if r > 0:
            o['circle'] = r
    return out + joined


def _additive_objects(scene, owners_with_fsm, *, parents_only=False, referenced=()):
    """Rows of the additive levels joined into this room (tools/psp/additive_levels.py), moved to their bases: the
    FSM owners at or above a level's base are its own, read from its flat export."""
    import additive_levels
    out = []
    for lvl, folder, base in additive_levels.levels(scene / 'visuals'):
        top = additive_levels.end(folder, base)
        own = [o - base for o in owners_with_fsm if base <= o < top]
        refs = [o - base for o in referenced if base <= o < top]
        source = folder.parent if folder.name == 'visuals' else folder
        for o in objects(source, own, additive_levels.maps(folder, lvl[len('level'):]),
                         parents_only=parents_only, referenced=refs):
            row = additive_levels.shift_row(o, base)
            row['component_off'] = row.get('component_off', 0) | 128
            out.append(row)
    return out


def body_record(scene, level, go, problems, chain=None):
    """(inertia, angularDamping, flags) of the GameObject's Rigidbody2D, or None without one.

    Inertia as Unity's Physics2D (Box2D) computes it, measured in the original player (Unity 6000.0.61f1,
    tools/unity_inertia_probe.cs.txt, 2026-12-08): only enabled non-trigger colliders on the body's GameObject and its
    active children without their own Rigidbody2D count, each with its density (m_Density); the shapes' mass and
    moment are summed about the world origin and moved to the combined centroid (parallel axis), then scaled to the set
    mass when useAutoMass is off. No solid collider: inertia 1. Per shape (density rho, about the origin):
      polygon / box (corners): area = sum(cross)/2, centroid = sum((p+q) cross) / (6 area),
        moment = rho * sum(cross (px^2 + px qx + qx^2 + py^2 + py qy + qy^2)) / 12 (cross = p x q, edges p -> q);
      circle: area = pi r^2 (r x max |lossy scale|), moment = rho area (r^2 / 2 + |c|^2); edges have no mass.
    Translation and rotation do not change the inertia about the centroid, so world coordinates are used."""
    import math

    def components(g):
        for c in g.get('m_Components') or g.get('m_Component') or []:
            ref = c.get('component', c.get('m_Component', c)) if isinstance(c, dict) else None
            pid = int(ref.get('m_PathID') or 0) if isinstance(ref, dict) and not ref.get('m_FileID') else 0
            j = read_json(scene, f'level{level}-{pid}.json') if pid else None
            if isinstance(j, dict):
                yield j

    def rigidbody(g):
        return next((j for j in components(g) if 'm_BodyType' in j and 'm_GravityScale' in j), None)

    g = read_json(scene, f'level{level}-{go}.json') or {}
    body = rigidbody(g)
    if body is None:
        return None
    mass = area_sum = cx = cy = moment = 0.0
    todo = [(g, chain)]  # the body's own chain from its inventory row (some Transforms are not exported files)
    while todo:
        obj, own = todo.pop()
        own = own or transform_chain(scene, obj)
        ts = [read_json(scene, k) for k in own]
        if not ts or not all(ts):
            problems.append(f'{go}: no transform chain'); return None
        for c in components(obj):
            if 'm_IsTrigger' not in c or c.get('m_IsTrigger') or c.get('m_Enabled', 1) in (0, False):
                continue
            if c.get('m_UsedByComposite') or 'm_Direction' in c or c.get('m_EdgeRadius', 0):
                problems.append(f'{go}: collider shape not supported for inertia'); return None
            rho = float(c.get('m_Density', 1.0))
            try:
                if 'm_Radius' in c:
                    sx = math.prod(t['m_LocalScale']['m_X'] for t in ts)
                    sy = math.prod(t['m_LocalScale']['m_Y'] for t in ts)
                    r = float(c['m_Radius']) * max(abs(sx), abs(sy))
                    px, py = transform_point([c['m_Offset']['m_X'], c['m_Offset']['m_Y']], ts)
                    a = math.pi * r * r
                    m = rho * a
                    mass += m; area_sum += a; cx += m * px; cy += m * py
                    moment += m * (r * r / 2 + px * px + py * py)
                    continue
                if 'm_Size' in c:
                    kind = 'BoxCollider2D'
                elif isinstance(c.get('m_Points'), dict):
                    kind = 'PolygonCollider2D'
                else:
                    continue  # EdgeCollider2D: no area, no mass
                for path in paths(c, kind):
                    pts = [transform_point(q, ts) for q in path]
                    a2 = pcx = pcy = pm = 0.0
                    for (x, y), (u, v) in zip(pts, pts[1:] + pts[:1]):
                        cr = x * v - u * y
                        a2 += cr; pcx += (x + u) * cr; pcy += (y + v) * cr
                        pm += cr * (x * x + x * u + u * u + y * y + y * v + v * v)
                    if abs(a2) < 1e-12:
                        continue
                    sign = 1.0 if a2 > 0 else -1.0  # clockwise after a mirrored scale
                    a = sign * a2 / 2
                    m = rho * a
                    mass += m; area_sum += a
                    cx += m * (pcx / (3 * a2)); cy += m * (pcy / (3 * a2))
                    moment += rho * sign * pm / 12
            except (KeyError, TypeError, ValueError) as x:
                problems.append(f'{go}: {x}'); return None
        t = ts[0]
        for ch in t.get('m_Children') or []:
            if ch.get('m_FileID'):
                continue
            ckey = f"level{level}-{ch['m_PathID']}.json"
            ct = read_json(scene, ckey) or {}
            cg = read_json(scene, f"level{level}-{int((ct.get('m_GameObject') or {}).get('m_PathID') or 0)}.json") or {}
            if cg and cg.get('m_IsActive', True) and rigidbody(cg) is None:
                todo.append((cg, [ckey] + own))  # a child's chain: its Transform, then the parent's
    # Rigidbody2D.mass: m_Mass, or with useAutoMass the Box2D mass of the solid colliders (density x area).
    body_mass = float(body.get('m_Mass', 1.0))
    if mass > 0:
        ox, oy = cx / mass, cy / mass
        inertia = moment - mass * (ox * ox + oy * oy)
        if not body.get('m_UseAutoMass'):
            inertia *= body_mass / mass
        else:
            body_mass = mass
    else:
        inertia = 1.0
    kind = int(body.get('m_BodyType', 0))
    flags = (1 if int(body.get('m_Constraints', 0)) & 4 else 0) | (2 if kind == 1 else 4 if kind == 2 else 0) | \
        (0 if body.get('m_Simulated', True) else 8)
    return float(inertia), float(body.get('m_AngularDamping', 0.05)), flags, float(body_mass)


def mark_probes(objs):
    """The first renderer descendant of a C#-switched object, with no other switched object between them and no FSM
    of its own, gets bit 2 of the mark and stands in for it at run time: the switched object's own renderer is not
    always a visual activation target (Deepnest_30 Quirrel Spa, an npc_control host, stayed enabled while the
    scene hid its quirrel_death_nail by Spa's quirrelSpaReady/Encountered components)."""
    by = {o['owner']: o for o in objs}
    probed = set()
    for o in objs:
        if not o['flags'] & 4 or o['flags'] & 2 or o.get('component_off', 0) & 1:
            continue
        p = by.get(o['parent'])
        while p is not None:
            if p.get('component_off', 0) & 1:
                if p['owner'] not in probed:
                    o['component_off'] = o.get('component_off', 0) | 2
                    probed.add(p['owner'])
                break
            p = by.get(p['parent'])


def breakable_remnants(scene, level):
    """Objects a Breakable switches off in Start: its remnantParts (shown again only once broken). A Breakable whose
    world z lies outside [inertForegroundThreshold, inertBackgroundThreshold] destroys itself first and leaves them
    as they are (Breakable.Start, decompiled). Deepnest_34: the egg sets' d_break remnants were drawn hidden by the
    native breakable but counted shown by the room table."""
    out = set()
    for sub in reversed(export_parts(scene)):
        for f in scan(sub)['remnants']:
            if not f.name.startswith(f'level{level}-'):
                continue
            d = json.loads(f.read_text(encoding='utf-8', errors='replace'))
            s = d.get('m_Structure') or {}
            parts = [ident(f"level{level}-{x.get('m_PathID')}.json") for x in s.get('remnantParts') or [] if x.get('m_PathID')]
            if not parts:
                continue
            g = read_json(scene, f"level{level}-{(d.get('m_GameObject') or {}).get('m_PathID')}.json") or {}
            z = 0.0
            for k in transform_chain(scene, g) or []:
                z += float(((read_json(scene, k) or {}).get('m_LocalPosition') or {}).get('z', 0))
            back, fore = s.get('inertBackgroundThreshold'), s.get('inertForegroundThreshold')
            if (back is not None and z > float(back)) or (fore is not None and z < float(fore)):
                continue
            out.update(parts)
    return out


def world_z_angle(ts):
    """transform.eulerAngles.z (Unity ZXY order, 0..360) of the world rotation composed from local rotations."""
    import math
    x = y = z = 0.0; w = 1.0
    for t in reversed(ts):  # root first: world = parent * local
        r = t.get('m_LocalRotation') or {}
        bx, by, bz, bw = (float(r.get(k, d)) for k, d in (('m_X', 0), ('m_Y', 0), ('m_Z', 0), ('m_W', 1)))
        x, y, z, w = (w * bx + x * bw + y * bz - z * by, w * by - x * bz + y * bw + z * bx,
                      w * bz + x * by - y * bx + z * bw, w * bw - x * bx - y * by - z * bz)
    angle = math.degrees(math.atan2(2 * (w * z + x * y), 1 - 2 * (x * x + z * z)))
    return angle % 360.0


def reachable(objs, owners, *, anchors=()):
    """FSM owners, their ancestors and every object below an FSM owner."""
    by = {o['owner']: o for o in objs}
    keep = set(owners).union(anchors)
    for o in tuple(keep):
        p = by.get(o, {}).get('parent', 0)
        while p and p not in keep:
            keep.add(p); p = by.get(p, {}).get('parent', 0)
    for o in objs:
        p, depth = o['parent'], 0
        while p and depth < 64:
            if p in owners:
                keep.add(o['owner']); break
            p, depth = by.get(p, {}).get('parent', 0), depth + 1
    return [o for o in objs if o['owner'] in keep]


def collider_bounds(scene, shape, chain):
    """World AABB [left, bottom, right, top] of the object's collider, or zeros."""
    if not shape:
        return [0.0, 0.0, 0.0, 0.0]
    c, kind, own_chain = shape
    ts = [read_json(scene, k) for k in (own_chain or chain or [])]
    if not ts or not all(ts):
        return [0.0, 0.0, 0.0, 0.0]
    try:
        if kind == 'CircleCollider2D':
            # The terrain converter has no circles; an AlertRange is often one (Angry Buzzer's Alert Range New).
            # Eight points of the circle, transformed: their box stands in for the circle in overlap tests [A].
            import math
            r, o = float(c['m_Radius']), c['m_Offset']
            ring = [[o['m_X'] + r * math.cos(k * math.pi / 4), o['m_Y'] + r * math.sin(k * math.pi / 4)] for k in range(8)]
            pts = [transform_point(pt, ts) for pt in ring]
        else:
            pts = [transform_point(pt, ts) for path in paths(c, kind) for pt in path]
    except (ValueError, KeyError, TypeError):
        return [0.0, 0.0, 0.0, 0.0]
    xs, ys = [q[0] for q in pts], [q[1] for q in pts]
    return [float(min(xs)), float(min(ys)), float(max(xs)), float(max(ys))]


def chain_owners(scene, chain, level):
    """GameObject keys from the object up to the root, read through its transform chain."""
    out = []
    for key in chain or []:
        t = read_json(scene, key) or {}
        pid = int((t.get('m_GameObject') or {}).get('m_PathID') or 0)
        if not pid:
            return []
        out.append(f'level{level}-{pid}.json')
    return out


def transform_chain(scene, go, collection=None):
    """Transform keys from the object up to the root, read from the exported Transform objects."""
    # Shared exports list m_Component [{component}]; Transforms filled by tools/fill_room_export.py use AssetRipper's
    # m_Components [{m_Component}].
    comps = [c.get('component', c.get('m_Component', c)) for c in (go.get('m_Component') or go.get('m_Components') or [])]
    level = None
    chain = []
    for c in comps:
        pid = int(c.get('m_PathID') or 0) if isinstance(c, dict) else 0
        if not pid or c.get('m_FileID'):
            continue
        prefix = collection
        if prefix is None:
            for folder in export_parts(scene):
                prefix = path_prefixes(folder).get(pid)
                if prefix:
                    break
        if prefix:
            t = read_json(scene, f'{prefix}-{pid}.json') or {}
            if 'm_LocalPosition' in t and 'm_Father' in t:
                level, key = prefix, f'{prefix}-{pid}.json'
                while key and key not in chain:
                    tr = read_json(scene, key)
                    if not tr:
                        return []
                    chain.append(key)
                    father = int((tr.get('m_Father') or {}).get('m_PathID') or 0)
                    key = f'{level}-{father}.json' if father else None
                return chain
    return []


def scene_level(vis):
    key = next(iter(vis['source_sha256']), 'level0-0.json')
    return next((k for k in vis['source_sha256'] if k.startswith('level')), key).split('-')[0][5:]


def pack(objs, emitters=b'', *, gameplay=b''):
    from export_room_components import bridge_gap_section, statue_start_section
    data = bytearray(b'HRO3' + struct.pack('<I', len(objs)))
    for o in objs:
        angle = int(round(o.get('angle', 0.0) * 100)) % 36000
        data += struct.pack('<4I8fBHB32s', o['owner'], o['parent'], o['renderer'], o['collider'], o['x'], o['y'],
                            *o.get('bounds', [0.0] * 4), o.get('scale_x', 1.0), o.get('scale_y', 1.0),
                            o['flags'], angle, o.get('wave', 0),
                            o['name'].encode('utf-8')[:31].ljust(31, b'\0') + bytes([o.get('component_off', 0)]))
    data += gameplay
    default_animations = sorted((o['owner'], o['default_clip']) for o in objs
                                if o.get('default_clip') and 0 < len(o['default_clip'].encode('utf-8')) < 32
                                and '\0' not in o['default_clip'])
    if default_animations:
        data += struct.pack('<4sI', b'HAD1', len(default_animations))
        for owner, clip in default_animations:
            data += struct.pack('<I32s', owner, clip.encode('utf-8').ljust(32, b'\0'))
    disabled = [o['owner'] for o in objs if o.get('collider_disabled')]
    if disabled:
        data += struct.pack(f'<4sI{len(disabled)}I', b'HRCD', len(disabled), *disabled)
    hidden = [o['owner'] for o in objs if o.get('renderer_disabled')]
    if hidden:
        data += struct.pack(f'<4sI{len(hidden)}I', b'HRRD', len(hidden), *hidden)
    damage = [(row['owner'], *row['moving_damage']) for row in objs if row.get('moving_damage')]
    if damage:
        data += b'HMD1' + struct.pack('<I', len(damage))
        for record in damage:
            data += struct.pack('<IBBBx', *record)
    bodies = [o for o in objs if o.get('body')]
    if bodies:
        data += b'HRB2' + struct.pack('<I', len(bodies))
        for o in bodies:
            inertia, damping, flags, mass = o['body']
            data += struct.pack('<IfffB3x', o['owner'], inertia, damping, mass, flags)
    layered = [o for o in objs if o.get('layer')]
    if layered:
        data += b'HRL1' + struct.pack('<I', len(layered))
        for o in layered:
            data += struct.pack('<IB3x', o['owner'], o['layer'])
    outlined = [o for o in objs if o.get('outline')]
    if outlined:
        data += b'HRP1' + struct.pack('<I', len(outlined))
        for o in outlined:
            data += struct.pack('<IH2x', o['owner'], len(o['outline']))
            for x, y in o['outline']:
                data += struct.pack('<ff', x, y)
    # HRX1: (owner, collider) of each further enabled solid collider on a table object, beside its row collider.
    extras = [(o['owner'], c) for o in objs for c in o.get('extra') or ()]
    if extras:
        data += b'HRX1' + struct.pack('<I', len(extras))
        for owner, c in extras:
            data += struct.pack('<II', owner, c)
    circled = [o for o in objs if o.get('circle')]
    if circled:
        data += b'HRK1' + struct.pack('<I', len(circled))
        for o in circled:
            data += struct.pack('<If', o['owner'], o['circle'])
    collider_rows = [(o['owner'], c) for o in objs if len(o.get('colliders') or ()) >= 2
                     for c in o['colliders']]
    if collider_rows:
        data += b'HRC2' + struct.pack('<I', len(collider_rows))
        for owner, c in collider_rows:
            kind = 2 if c['kind'] == 'CircleCollider2D' else 3 if c['kind'] == 'PolygonCollider2D' else 1
            flags = (1 if c['enabled'] else 0) | (2 if c['trigger'] else 0)
            data += struct.pack('<IBB2xfff f', owner, kind, flags, *c['bounds'])
    # HRE1 (tools/psp/export_enemy_particles.py): particle emitters the enemy FSMs toggle, already packed.
    dream_links = [(row['owner'], row['dream_detector']) for row in objs if row.get('dream_detector')]
    if dream_links:
        data += b'HDP1' + struct.pack('<I', len(dream_links))
        for link in dream_links:
            data += struct.pack('<II', *link)
    platforms = [(row['owner'], *row['dream_platform']) for row in objs if row.get('dream_platform')]
    if platforms:
        data += b'HDM1' + struct.pack('<I', len(platforms))
        for platform in platforms:
            data += struct.pack('<IIIII', *platform)
    drops = [(row['owner'], *row['drop_platform']) for row in objs if row.get('drop_platform')]
    if drops:
        data += b'HDF1' + struct.pack('<I', len(drops))
        for owner, animator, collider, strike, path, *clips in drops:
            data += struct.pack('<IIIII32s32s32s', owner, animator, collider, strike, path,
                                *(clip.encode('utf-8') for clip in clips))
    lifts = [(row['owner'], *row['lift_platform']) for row in objs if row.get('lift_platform')]
    if lifts:
        data += b'HLF1' + struct.pack('<I', len(lifts))
        for lift in lifts:
            data += struct.pack('<III', *lift)
    flips = [(row['owner'], *row['flip_platform']) for row in objs if row.get('flip_platform')]
    if flips:
        data += b'HFL2' + struct.pack('<I', len(flips))
        for flip in flips:
            data += struct.pack('<7I', *flip)
    centipedes = [(row['owner'], *row['centipede']) for row in objs if 'centipede' in row]
    if centipedes:
        data += struct.pack('<4sI', b'HBC3', len(centipedes))
        for owner, entry, exit_, speed, wait, damage, hazard, shadow, entry_dust, exit_dust, sections in centipedes:
            data += struct.pack('<IIIffIiBB2xII', owner, entry, exit_, speed, wait, len(sections),
                                damage, hazard, shadow, entry_dust, exit_dust)
            data += struct.pack(f'<{len(sections)}I', *sections)
    bridges = [(row['owner'], *row['bridge_lever']) for row in objs if 'bridge_lever' in row]
    if bridges:
        data += struct.pack('<4sI', b'HBR4', len(bridges))
        for owner, collider, saved, sections, sound in bridges:
            name = saved.encode('utf-8')
            if not name or len(name) > 31:
                raise ValueError(f'invalid bridge persistence key: {saved}')
            data += struct.pack('<III32s', owner, collider, len(sections), name)
            data += struct.pack('<32sIIfff', *sound)
            for links in sections:
                data += struct.pack('<6If', *links)
    strikes = [(row['owner'], *row['component_strike']) for row in objs if 'component_strike' in row]
    if strikes:
        data += struct.pack('<4sI', b'HNS1', len(strikes))
        for strike in sorted(strikes):
            data += struct.pack('<Ifff', *strike)
    data += statue_start_section(objs)
    data += bridge_gap_section(objs)
    data += emitters
    return bytes(data)


def lift_platform_links(terrain, read_component):
    links = {}
    for row in terrain['inventory']:
        for components in row.get('components', ()):
            for key in (components or {}).get('LiftPlatform', ()):
                component = read_component(key) or {}
                if not component.get('m_Enabled', 1):
                    continue
                data = component.get('m_Structure', {})
                pointers = (component.get('m_GameObject'), data.get('part1'), data.get('part2'))
                if all(ptr and not ptr.get('m_FileID') and ptr.get('m_PathID') for ptr in pointers):
                    owner, first, second = (ptr['m_PathID'] for ptr in pointers)
                    if ident(row['go']) == owner:
                        links[owner] = first, second
    return links


def drop_platform_refs(component, read_component):
    data = component.get('m_Structure', component)

    def local(pointer):
        return int(pointer.get('m_PathID', 0)) if pointer and not pointer.get('m_FileID') else 0

    def target_owner(path):
        return local((read_component(path) or {}).get('m_GameObject')) if path else 0

    animator = target_owner(local(data.get('spriteAnimator')))
    path = local(data.get('collider'))
    collider = target_owner(path)
    clips = tuple(data.get(field, '') for field in ('idleAnim', 'dropAnim', 'raiseAnim'))
    if not animator or not collider or not all(0 < len(clip.encode('utf-8')) < 32 and '\0' not in clip for clip in clips):
        return None
    return animator, collider, local(data.get('strikeEffect')), path, *clips


def dream_platform_refs(component, read_component):
    data = component.get('m_Structure', component)

    def resolve(field):
        pointer = data.get(field) or {}
        if pointer.get('m_FileID') or not pointer.get('m_PathID'):
            return 0, False
        target = read_component(pointer['m_PathID']) or {}
        owner = target.get('m_GameObject') or {}
        if owner.get('m_FileID') or not target.get('m_Enabled', 1):
            return 0, False
        return owner.get('m_PathID', 0), bool(target.get('m_Structure', target).get('waitForHeroInPosition'))

    animator, _ = resolve('animator')
    outer, outer_wait = resolve('outerCollider')
    inner, inner_wait = resolve('innerCollider')
    flags = int(bool(data.get('showOnEnable'))) | (int(outer_wait) << 1) | (int(inner_wait) << 2)
    return animator, outer, inner, flags


def dream_animators(objs):
    return {row['dream_platform'][0] for row in objs if row.get('dream_platform') and row['dream_platform'][0]}


def uses_spawn_blood(rf):
    """True when a room FSM (export_room_fsms.room_fsms rows) runs SpawnBlood or SpawnBloodTime."""
    return any(str(a.get('type', '')).startswith('SpawnBlood') for _g, _n, fsm, _s in rf
               for st in fsm.get('states', ()) for a in st.get('actions') or () if isinstance(a, dict))


def has_native_blood(manifest):
    return any(kind in row.get('components', {}) for row in manifest['inventory']
               for kind in ('InfectedBurstLarge', 'BreakableInfectedVine', 'HealthCocoon'))


def shop_stock_section(level, objs, fsms):
    if not any(action.get('params', {}).get('functionCall', {}).get('function') == 'BuildFromMasterList'
               for _, _, fsm, _ in fsms for state in fsm['states']
               for action in state.get('actions') or () if isinstance(action, dict)):
        return b''
    import export_enemy_particles as eep
    env, _ = eep.room_level(level)
    scene = next(asset for asset in env.files.values() if getattr(asset, 'name', '') == level)
    def components(owner):
        obj = scene.objects.get(owner)
        if not obj or obj.type.name != 'GameObject':
            return
        for entry in eep.tree(obj)['m_Component']:
            reader = scene.objects.get(entry['component']['m_PathID'])
            if reader:
                yield reader

    def stock_component(owner):
        for reader in components(owner):
            if reader.type.name == 'MonoBehaviour':
                script = reader.parse_monobehaviour_head().m_Script
                if script.m_PathID and script.deref_parse_as_object().m_ClassName == 'ShopMenuStock':
                    return reader

    records = []
    for owner in sorted({row['owner'] for row in objs}):
        if not stock_component(owner):
            continue
        for transform in components(owner):
            if transform.type.name not in ('Transform', 'RectTransform'):
                continue
            father = eep.tree(transform)['m_Father']
            parent = scene.objects.get(father['m_PathID']) if not father['m_FileID'] else None
            master = stock_component(eep.tree(parent)['m_GameObject']['m_PathID']) if parent else None
            if master:
                stock = eep.tree(master)['stock']
                records.append(struct.pack('<II', owner, len(stock)) + b''.join(
                    struct.pack('<IQ', item['m_FileID'], item['m_PathID']) for item in stock))
            break
    return b'HSM2' + struct.pack('<I', len(records)) + b''.join(records) if records else b''


def pooled_candidates(objs):
    """Every object of the pooled prefab copies, grouped by asset file: [(asset, [(path id, owner)])] (room_prefab_pool
    rows carry source = (asset, path id of the GameObject)). A copy's emitter may be its root (Dust Hit Plume R, no
    FSM) or any child; objects without a ParticleSystem are skipped when read."""
    out = {}
    for o in objs:
        if o.get('source'):
            asset, local = o['source']
            out.setdefault(asset, []).append((local, o['owner']))
    return sorted(out.items())


def _pooled_records(records, pooled):
    """HRC1 / HRG1 / HRR1 records of pooled prefab copies (tag and collider offset, Rigidbody2D, Recoil), read from
    each prefab's asset file; after the level's, in owner order (pooled ids are above every level id)."""
    out = []
    for asset, pairs in pooled:
        out += records(asset, pairs)
    return sorted(out, key=lambda r: r[0])


def activator_section(fsms):
    groups = {}
    for slot, (owner, _, fsm, _) in enumerate(fsms):
        if 'fsm_activator' in fsm:
            staggered, order = fsm['fsm_activator']
            groups.setdefault(owner, (staggered, []))[1].append((order, slot))
    if not groups:
        return b''
    data = bytearray(struct.pack('<4sI', b'HFA1', len(groups)))
    for owner, (staggered, targets) in groups.items():
        data += struct.pack('<IB3xI', owner, staggered, len(targets))
        data += struct.pack(f'<{len(targets)}I', *(slot for _, slot in sorted(targets)))
    return bytes(data)


def event_register_section(objs, fsms):
    slots = {fsm.get('component_id'): slot for slot, (_, _, fsm, _) in enumerate(fsms)
             if fsm.get('component_id') is not None}
    records = []
    for row in sorted(objs, key=lambda item: item['owner']):
        for target, event in row.get('event_registers', ()):
            slot = 0xffffffff if not target else slots.get(target)
            if slot is None:
                continue
            name = event.encode('utf-8') + b'\0'
            records.append((row['owner'], slot, name))
    if not records:
        return b''
    data = bytearray(struct.pack('<4sI', b'HVR1', len(records)))
    for owner, slot, name in records:
        data += struct.pack('<III', owner, slot, len(name)) + name
    return bytes(data)
def tail_sections(level, objs, rf, work, joined=(), *, burst_blood=False):
    """(bytes after the object records, particle bank {file: bytes}) of a room-FSM room's room-objects.bin, read from
    the original level: HRE1 particle emitters below FSM objects (plus the blood splatter when its FSMs run SpawnBlood,
    tools/psp/export_enemy_particles.py), then HRC1 / HRG1 / HRR1 / HRA1 (tools/psp/export_room_components.py), then HRT1 / HRS1.
    Pooled prefab copies (ids from room_prefab_pool.BASE) are not in the level file: their emitters (False Knight
    barrel Dust Trail / Bits) are read from the prefab's asset file. The builder
    (tools/convert_scenes.py) and tools/psp/regen_room_tables.py both write it, so both give the same table.
    joined: the room's additive levels [(level, base, end)] (tools/psp/additive_levels.py); owners in [base, end) are
    read from that level and their records moved by base."""
    import room_prefab_pool as rpp
    import export_enemy_particles as eep
    import export_room_components as erc
    import export_room_health as erh
    if joined:
        tail, bank = _joined_tail(level, objs, rf, work, joined, burst_blood)
        return activator_section(rf) + tail, bank
    emitters, bank = b'', {}
    deaths = eep.death_prefabs(level)
    hits = eep.hit_prefabs(level)
    every = particle_candidates(objs)
    candidates = [o for o in every if o < rpp.BASE]
    pooled = pooled_candidates(objs)
    level_owners = [o['owner'] for o in objs if o['owner'] < rpp.BASE]
    infected = erh.infected_effects(level, [(owner, owner) for owner in level_owners])
    journals = erh.journal_effects(level, [(owner, owner) for owner in level_owners])
    for asset, pairs in pooled:
        infected += erh.infected_effects(asset, pairs)
        journals += erh.journal_effects(asset, [(owner, local) for local, owner in pairs])
    blood = burst_blood or uses_spawn_blood(rf) or any(not (row[3] & 1) for row in infected)
    if candidates or blood or pooled or deaths or hits:
        section, mats, _live, sizes = eep.section_sizes(level, candidates, blood=blood, pooled=pooled,
                                                       manual=touch_bursts(objs), deaths=deaths, hits=hits)
        if mats:
            emitters = section
            bank = eep.bank_files(mats, sizes, work)

    def packed(tag, struct_, records):
        recs = list(records(level, level_owners)) + _pooled_records(records, pooled)
        return tag + struct.pack('<I', len(recs)) + b''.join(struct_.pack(*r) for r in recs) if recs else b''
    comps = (packed(b'HRC1', erc.RECORD, erc.records) +
             packed(b'HRG1', erc.FALL, lambda asset, owners: erc.fall_records(asset, owners, erc.rubble_owners(objs))) +
             packed(b'HRR1', erc.RECOIL, erc.recoil_records) + erc.anim_section(level, level_owners, dream_animators(objs)) +
             erc.dream_audio_section(level, objs) + erc.flip_audio_section(level, objs))
    # HRT1 / HRS1 (tools/psp/export_room_sources.py): track triggers and AudioSource clips, after the other sections as
    # patch_room_components.py --sources appends them (AudioPlayInState, CheckTrackTriggerCount, export_fsm_audio).
    import export_room_sources as ers
    sources = b''.join(ers.sections(level, level_owners))
    journal = (b'HRJ1' + struct.pack('<I', len(journals)) + b''.join(struct.pack('<IIIII', *row) for row in sorted(journals))) if journals else b''
    return activator_section(rf) + emitters + comps + sources + event_register_section(objs, rf) + erh.pack_infected_effects(infected) + journal + shop_stock_section(level, objs, rf), bank


def touch_bursts(objs):
    return {row['owner']: row['touch_emitter'] for row in objs if row.get('touch_emitter')}


def _joined_tail(level, objs, rf, work, joined, burst_blood):
    """tail_sections() for a room with additive levels: each section holds the primary level's records, then each
    additive level's, read from that level with its own ids and moved by its base."""
    import room_prefab_pool as rpp
    import export_enemy_particles as eep
    import export_room_components as erc
    import export_room_sources as ers
    import export_room_health as erh

    def split(owners):
        own = [o for o in owners if o < rpp.BASE and not any(b <= o < e for _l, b, e in joined)]
        more = [(lvl, [o - b for o in owners if b <= o < e], b) for lvl, b, e in joined]
        return own, more
    emitters, bank = b'', {}
    cand, cmore = split(particle_candidates(objs))
    pooled = pooled_candidates(objs)
    own, more = split([o['owner'] for o in objs])
    infected = erh.infected_effects(level, [(owner, owner) for owner in own])
    journals = erh.journal_effects(level, [(owner, owner) for owner in own])
    for lvl, owners, base in more:
        infected += erh.infected_effects(lvl, [(owner, owner + base) for owner in owners])
        journals += erh.journal_effects(lvl, [(owner + base, owner) for owner in owners])
    for asset, pairs in pooled:
        infected += erh.infected_effects(asset, pairs)
        journals += erh.journal_effects(asset, [(owner, local) for local, owner in pairs])
    blood = burst_blood or uses_spawn_blood(rf) or any(not (row[3] & 1) for row in infected)
    if cand or blood or pooled or any(o for _l, o, _b in cmore):
        section, mats, _live, sizes = eep.section_sizes(level, cand, blood=blood, joined=cmore, pooled=pooled)
        if mats:
            emitters = section
            bank = eep.bank_files(mats, sizes, work)

    def gather(records, move):
        out = list(records(level, own))
        for lvl, o, b in more:
            out += [move(r, b) for r in records(lvl, o)]
        return out
    first = lambda r, b: (r[0] + b,) + tuple(r[1:])  # noqa: E731
    comps = b''
    recs = gather(erc.records, first) + _pooled_records(erc.records, pooled)
    if recs:
        comps += b'HRC1' + struct.pack('<I', len(recs)) + b''.join(erc.RECORD.pack(*r) for r in recs)
    recs = gather(erc.fall_records, first) + _pooled_records(erc.fall_records, pooled)
    if recs:
        comps += b'HRG1' + struct.pack('<I', len(recs)) + b''.join(erc.FALL.pack(*r) for r in recs)
    recs = gather(erc.recoil_records, first) + _pooled_records(erc.recoil_records, pooled)
    if recs:
        comps += b'HRR1' + struct.pack('<I', len(recs)) + b''.join(erc.RECOIL.pack(*r) for r in recs)
    recs = gather(erc.anim_records, lambda r, b: (r[0] + b, r[1], r[2], [(t + b, k, s) for t, k, s in r[3]]))
    comps += erc.pack_anim_records(recs)
    tracks, sources = ers.records(level, own)
    for lvl, o, b in more:
        t, s = ers.records(lvl, o)
        tracks += [(x[0] + b,) + tuple(x[1:]) for x in t]
        sources += [(x[0] + b,) + tuple(x[1:]) for x in s]
    srcs = b''.join(ers.pack_sections(tracks, sources))
    journal = (b'HRJ1' + struct.pack('<I', len(journals)) +
               b''.join(struct.pack('<IIIII', *row) for row in sorted(journals))) if journals else b''
    return emitters + comps + srcs + event_register_section(objs, rf) + erh.pack_infected_effects(infected) + journal, bank


def particle_candidates(objs):
    """Table objects below an object that runs an FSM (flags 2): enemy particle emitters are its children."""
    parent = {o['owner']: o['parent'] for o in objs}
    fsm = {o['owner'] for o in objs if o['flags'] & 2}
    cleanup = {o['owner'] for o in objs if o.get('gameplay', (0,))[0] & 48}
    dust = {emitter for o in objs if 'centipede' in o for emitter in o['centipede'][-3:-1]}
    dust.update(emitter for o in objs if o.get('flip_platform') for emitter in o['flip_platform'][-2:])
    out = []
    for o in objs:
        if o['owner'] in cleanup or o['owner'] in dust or o.get('touch_emitter'):
            out.append(o['owner']); continue
        p, seen = o['parent'], set()
        while p and p not in seen:
            if p in fsm or p in cleanup:
                out.append(o['owner']); break
            seen.add(p); p = parent.get(p, 0)
    return out


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('scene', type=Path)
    a.add_argument('--fsm-owners', type=Path)
    a.add_argument('--out', type=Path, required=True)
    a.add_argument('--json', type=Path)
    a.add_argument('--no-particles', action='store_true', help='leave out the HRE1 particle emitter section')
    args = a.parse_args(argv)
    objs = objects(args.scene, fsm_owners(args.fsm_owners))
    emitters, bank = b'', {}
    candidates = particle_candidates(objs)
    import export_enemy_particles as eep
    if candidates and not args.no_particles:
        vis = json.loads((args.scene / 'visuals/room-visuals-map.json').read_text(encoding='utf-8'))
        section, mats, live, sizes = eep.section_sizes('level' + scene_level(vis), candidates, manual=touch_bursts(objs))
        if mats:
            emitters = section
            bank = eep.bank_files(mats, sizes, args.out.parent / '.enemy-particles-work')
            print(f'{args.out}: {struct.unpack_from("<I", section, 4)[0]} particle emitters, {live} live particles, '
                  f'textures {mats}')
    # The room's particle texture bank beside its tables (removed when the room has no emitters).
    args.out.parent.mkdir(parents=True, exist_ok=True)
    eep.write_bank(args.out.parent, bank)
    # HRC1 (tools/psp/export_room_components.py): tags, component flags and box offsets FSMs ask about.
    import export_room_components as erc
    vis_map = json.loads((args.scene / "visuals/room-visuals-map.json").read_text(encoding="utf-8"))
    lvl_name = "level" + scene_level(vis_map)
    owners = [o["owner"] for o in objs]
    import export_room_health as erh
    all_health_owners = {ident(item["go"]) for item in vis_map["inventory"] + vis_map.get("mesh_renderer_audit", [])}
    health_owners = {row[0] for row in erh.health(args.scene, all_health_owners)}
    fall_owners = sorted(set(owners) | health_owners)
    comps = erc.section(lvl_name, owners, gameplay=False) + erc.fall_section(lvl_name, fall_owners, erc.rubble_owners(objs)) + erc.recoil_section(lvl_name, owners) + erc.anim_section(lvl_name, owners, dream_animators(objs))
    comps += erc.dream_audio_section(lvl_name, objs) + erc.flip_audio_section(lvl_name, objs)
    gate_records = erc.bank_gate_records(args.out.read_bytes()) if args.out.is_file() else b''
    blob = pack(objs, emitters + comps, gameplay=erc.gameplay_section(objs, gate_records))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(blob)
    if args.json:
        args.json.write_text(json.dumps(objs, indent=1, ensure_ascii=False), encoding='utf-8')
    count = lambda bit: sum(1 for o in objs if o['flags'] & bit)
    print(f'{args.out}: {len(objs)} objects, {len(blob)} B; fsm {count(2)}, renderer {count(4)} (tk2d {count(8)}), '
          f'collider {count(16)}, active {count(1)}, C# deactivator {sum(o.get("component_off", 0) & 1 for o in objs)} (probes {sum((o.get("component_off", 0) >> 1) & 1 for o in objs)}, alert ranges {sum((o.get("component_off", 0) >> 2) & 1 for o in objs)}, sight {sum((o.get("component_off", 0) >> 3) & 1 for o in objs)})')
    return 0


if __name__ == '__main__':
    sys.exit(main())
