"""Inventory serialized field usage in the original game data.

Run with the builder's Python and UnityPy. Unknown defaults and unverified port
paths are reported separately: a string match is not evidence of coverage.
"""
import argparse
from collections import Counter, defaultdict
import csv
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(Path(__file__).resolve().parent))

DEFAULTS = {'Recoil': {'freezeInPlace': False, 'preventRecoilUp': False,
                       'recoilSpeedBase': 15.0, 'recoilDuration': 0.5,
                       'stopVelocityXWhenRecoilingUp': True},
            'HealthManager': {'ignoreAcid': False}}

PORT_PATHS = {
    'Recoil': ('tools/psp/export_room_components.py:recoil_records', 'include/room_fsms.hpp:HRR1',
               ('freezeInPlace', 'preventRecoilUp', 'recoilSpeedBase', 'recoilDuration')),
    'AudioSource': ('tools/psp/export_room_sources.py:placed_section', 'psp/src/audio_scene.cpp:HRS2',
                    ('m_Volume', 'm_Pitch', 'MinDistance', 'MaxDistance', 'Loop', 'rolloffMode',
                     'rolloffCustomCurve.m_Curve')),
}
PARTIAL_PORT_PATHS = {
    **{('ParticleSystem', field):
       ('tools/psp/export_enemy_particles.py:pack (HRE1 emitters)', consumer)
       for field, consumer in {
           'looping': 'include/enemy_particles.hpp:emitStep',
           'lengthInSec': 'include/enemy_particles.hpp:emitStep',
           'playOnAwake': 'include/room_fsms.hpp:respawn; include/enemy_particles.hpp:reset',
           'EmissionModule.enabled': 'include/enemy_particles.hpp:emitStep',
       }.items()},
    **{('Rigidbody2D', field):
       ('tools/psp/export_room_components.py:fall_records (room FSM owners)', 'include/room_fsms.hpp:HRG1')
       for field in ('m_BodyType', 'm_GravityScale')},
    **{('Rigidbody2D', field):
       ('tools/psp/room_prefab_pool.py:visual (HRPD body extras)', 'include/room_fsms.hpp:HRPD debris physics')
       for field in ('m_Mass', 'm_AngularDamping')},
    **{('DamageHero', field):
       ('tools/psp/room_prefab_pool.py:visual (HRPV pooled visuals)', 'src/tutorial.cpp:syncPoolEffects -> RoomFlow::damageHero (types 1-5)')
       for field in ('damageDealt', 'hazardType')},
    **{('ObjectBounce', field):
       ('tools/psp/export_room_components.py:fall_records (owners with Rigidbody2D)', 'include/room_fsms.hpp:HRG1')
       for field in ('bounceFactor', 'speedThreshold', 'sendFSMEvent')},
    ('AudioSource', 'panLevelCustomCurve.m_Curve'):
        ('tools/psp/export_room_sources.py:placed_section (first key value only)', 'psp/src/audio_scene.cpp:HRS2'),
    ('AudioSource', 'm_PlayOnAwake'):
        ('tools/psp/export_room_sources.py:records (HRS1); placed_section (HRS2 selection only)',
         'include/room_fsms.hpp:playSourcesOnAwake (room entry)'),
    ('Recoil', 'stopVelocityXWhenRecoilingUp'): ('not exported', 'not read (also unused in original)'),
    ('HealthManager', 'ignoreAcid'):
        ('tools/convert_scenes.py:metadata (placed spawns); tools/psp/export_room_health.py:HRH1 (table owners)',
         'src/scene_enemies.cpp; src/greenpath_enemy.cpp; include/room_fsms.hpp (other prefab paths unverified)'),
}
UNUSED_ORIGINAL_FIELDS = {('Recoil', 'stopVelocityXWhenRecoilingUp')}
EXPORTED_NOT_READ_FIELDS = {('AudioSource', 'm_PlayOnAwake')}
def prefab_folder(visuals):
    """Where a room's spawned prefabs are read: <visuals>/prefabs, or $HKPSP_ROOM_PREFABS/<scene> (the --out folder of
    export_room_prefabs.py) when that room is there, so new exports can be tried without touching the source exports."""
    import os
    visuals = Path(visuals)
    root = os.environ.get('HKPSP_ROOM_PREFABS')
    if root:
        roots = (Path(root), Path(root) / 'prefabs')
        if visuals.name == 'visuals':
            for candidate in roots:
                scene_folder = candidate / visuals.parent.name
                if (scene_folder / 'manifest.json').is_file():
                    return scene_folder
        # Export folders have other names than their rooms (crossroads-04-room): the level number decides.
        from room_fsm_scenes import ROOM_FSM_SCENES
        first = next(visuals.glob('level*-*.json'), None)
        level = first.name.split('-', 1)[0] if first else ''
        for scene in (name for name, value in ROOM_FSM_SCENES.items() if value == level):
            for candidate in roots:
                if (candidate / scene / 'manifest.json').is_file():
                    return candidate / scene
    return visuals / 'prefabs'


SPAWN_FIELDS = {'gameObject', 'gameObjects', 'prefab', 'prefabs', 'prefabObject', 'objectToSpawn', 'spawnObject'}
POOL_TYPES = {'ObjectPool', 'PersonalObjectPool', 'GlobalObjectPool'}
NATIVE_SPAWN_FIELDS = {
    'EnemyDeathEffects': {'corpsePrefab', 'journalUpdateMessagePrefab', 'dreamEssenceCorpseGetPrefab',
                          'deathWaveInfectedPrefab', 'deathWaveInfectedSmallPrefab',
                          'deathPuffMedPrefab', 'deathPuffLargePrefab'},
    'HeroController': {'acidDeathPrefab', 'spikeDeathPrefab'},
}
KNIGHT_SPAWN_IDS = {4832, 5396, 5568, 7224}
ROOM_NATIVE_FLING_IDS = {4328, 5736}
ROOM_NATIVE_FLING_ACTIONS = {'FlingObjectsFromGlobalPool', 'FlingObjectsFromGlobalPoolTime',
                             'FlingFlashingGeo', 'SpawnRandomObjects', 'SpawnRandomObjectsV2'}
BLOOD_ACTIONS = {'SpawnBlood', 'SpawnBloodTime'}
DIRECT_ROOM_SPAWNS = {'CreateObject', 'SpawnObjectFromGlobalPool'}
TIMED_ROOM_SPAWNS = {'SpawnObjectFromGlobalPoolOverTime', 'SpawnObjectFromGlobalPoolOverTimeV2'}


def implicit_spawn_target(source, kind):
    if kind in BLOOD_ACTIONS:
        defaults = source.file('resources.assets').objects[26104]
        return source.reference(defaults.assets_file, defaults.read_typetree()['bloodSplatterParticle'])
    return None


def native_spawn_path(asset, path_id, context, action):
    if not context.startswith('@') and action in DIRECT_ROOM_SPAWNS:
        if (asset, path_id) in {('sharedassets6.assets', 446), ('sharedassets6.assets', 491),
                                ('resources.assets', 4251)}:
            return 'include/room_fsms.hpp:CreateObject item message'
        if asset == 'sharedassets27.assets' and path_id in {718, 795}:
            return 'src/tutorial.cpp:TutorialSession::RoomFsmBridge::createEnemy'
    if (asset == 'resources.assets' and path_id in KNIGHT_SPAWN_IDS and context == '@knight'
            and action in {'SpawnObjectFromGlobalPool', 'SpawnObjectFromGlobalPoolOverTime'}):
        return 'src/tutorial.cpp:TutorialSession::KnightFsmBridge::spawnPrefab'
    if (asset == 'resources.assets' and path_id in ROOM_NATIVE_FLING_IDS and not context.startswith('@')
            and action in ROOM_NATIVE_FLING_ACTIONS):
        return 'src/tutorial.cpp:TutorialSession::RoomFsmBridge::fling'
    return None


def is_spawn_action(kind):
    return kind not in {'FlingObject', 'FlingObjects', 'SpawnFromPool'} and (
        kind in {'CreateObject', 'CreatePoolObjects'} or kind.startswith(('Spawn', 'Fling', 'Instantiate')))


def references(value, variables, seen=frozenset()):
    if isinstance(value, dict):
        if value.get('go'):
            yield value
        elif value.get('var') and value['var'] not in seen:
            for candidate in variables.get(value['var'], ()):
                yield from references(candidate, variables, seen | {value['var']})
    elif isinstance(value, list):
        for item in value:
            yield from references(item, variables, seen)


def unity_pointers(value):
    if isinstance(value, dict):
        if set(value) == {'m_FileID', 'm_PathID'}:
            if value['m_PathID']:
                yield value
        else:
            for child in value.values():
                yield from unity_pointers(child)
    elif isinstance(value, list):
        for child in value:
            yield from unity_pointers(child)


def pool_fields(kind, tree):
    if kind.rsplit('.', 1)[-1] in POOL_TYPES:
        return (field for field in tree if not field.startswith('m_'))
    return (field for field in sorted(NATIVE_SPAWN_FIELDS.get(kind, ())) if field in tree)


ROOM_POOL_FLING_ACTIONS = {'FlingObjectsFromGlobalPool', 'FlingFlashingGeo',
                           'SpawnRandomObjects', 'SpawnRandomObjectsV2'}


def packaged_spawns(path, *, owner_section=None, required_owners=None):
    if not path.is_file():
        return set()
    data = path.read_bytes()
    magic, count = struct.unpack_from('<4sI', data)
    if magic != b'HRS1' or len(data) < 8 + count * 56:
        raise ValueError(f'Invalid spawn table: {path}')
    tail = 8 + count * 56
    section_owners = set()
    if owner_section is not None:
        sizes = {b'HRPV': 88, b'HRPD': 148, b'HRPE': 80, b'HRPO': 32, b'HRPS': 12}
        offset = tail
        while offset < len(data):
            if len(data) - offset < 8:
                raise ValueError(f'Truncated spawn section: {path}')
            tag, records = struct.unpack_from('<4sI', data, offset)
            size = sizes.get(tag)
            offset += 8
            if size is None or offset + records * size > len(data):
                raise ValueError(f'Invalid spawn section {tag!r}: {path}')
            if tag == owner_section:
                section_owners.update(struct.unpack_from('<I', data, offset + index * size)[0]
                                      for index in range(records))
            offset += records * size
    return {(name.split(b'\0', 1)[0].decode('utf-8'), path_id)
            for name, path_id, owner in struct.iter_unpack('<48sII', data[8:tail])
            if (owner_section is None or owner in section_owners)
            and (required_owners is None or owner in required_owners)}


def packaged_fling_sections(scenes, rooms):
    result = {}
    for room in rooms:
        path = scenes / room / 'room-spawns.bin'
        orbs = packaged_spawns(path, owner_section=b'HRPO')
        rock = ('resources.assets', 7254)
        debris = {rock} & packaged_spawns(path, owner_section=b'HRPD')
        if debris:
            bodies = packaged_falls(path.with_name('room-objects.bin'))
            debris &= packaged_spawns(path, owner_section=b'HRPD', required_owners=bodies)
        result[room] = dict.fromkeys(orbs, 'HRPO') | dict.fromkeys(debris, 'HRPD + HRG1')
    return result


def package_evidence(scenes, rooms):
    return {room: packaged_spawns(scenes / room / 'room-spawns.bin')
            for room in rooms if (scenes / room / 'scene.bin').is_file()}


def missing_packaged_spawns(scenes, packaged):
    tables, direct, _ = packaged_spawn_findings(scenes, packaged)
    return tables, direct


def packaged_spawn_findings(scenes, packaged):
    from export_fsm_audio import parse_table

    missing = defaultdict(Counter)
    indirect = Counter()
    tables = []
    for room, spawns in sorted(packaged.items()):
        table = scenes / room / 'room-fsms.bin'
        if not table.is_file():
            continue
        tables.append(room)
        for action, params in parse_table(table.read_bytes(), enabled_only=True):
            if not is_spawn_action(action):
                continue
            params = params or {}
            if action in DIRECT_ROOM_SPAWNS:
                target = params.get('gameObject')
                if isinstance(target, dict) and target.get('asset') and target.get('go'):
                    asset, path_id = target['asset'], target['go']
                    if (asset, path_id) not in spawns and not native_spawn_path(asset, path_id, room, action):
                        missing[asset, path_id][room] += 1
                continue
            literals = {(ref['asset'], ref['go']) for field in SPAWN_FIELDS & params.keys()
                        for ref in references(params[field], {}) if ref.get('asset')}
            for asset, path_id in literals:
                indirect[room, action, asset, path_id] += 1
    direct_rows = [{'asset': asset, 'id': path_id, 'rooms': dict(rooms)}
                   for (asset, path_id), rooms in sorted(missing.items())]
    fling_sections = packaged_fling_sections(scenes, {key[0] for key in indirect if key[1] in ROOM_POOL_FLING_ACTIONS})
    indirect_rows = [spawn_use(asset, path_id, room, action, count, packaged, fling_sections=fling_sections) |
                     {'asset': asset, 'id': path_id}
                     for (room, action, asset, path_id), count in sorted(indirect.items())]
    return tables, direct_rows, indirect_rows


def packaged_spawn_report(scenes, rooms):
    tables, missing, indirect = (packaged_spawn_findings(scenes, package_evidence(scenes, rooms))
                                 if scenes else ([], [], []))
    return {'direct_spawn_tables_audited': len(tables),
            'direct_spawn_rooms_audited': tables,
            'prefabs_referenced_but_not_exported': len(missing) if tables else None,
            'missing_packaged_direct_spawns': missing,
            'indirect_literal_spawn_uses': indirect,
            'common_spawn_evidence': common_spawn_evidence(scenes.parent) if scenes else None}


def common_spawn_evidence(data):
    from export_fsm_audio import parse_table

    tables = []
    uses = Counter()
    unresolved = Counter()
    for context, name, home in (('@knight', 'knight-fsms.bin', 'resources.assets'),
                                ('@global', 'global-fsms.bin', None)):
        path = data / name
        if not path.is_file():
            continue
        tables.append(name)
        for action, params in parse_table(path.read_bytes(), enabled_only=True):
            if not is_spawn_action(action):
                continue
            params = params or {}
            literals = {(ref.get('asset') or home, ref['go'], not ref.get('asset'))
                        for field in SPAWN_FIELDS & params.keys() for ref in references(params[field], {})}
            resolved = {(asset, path_id, bare) for asset, path_id, bare in literals if asset}
            if not resolved or literals != resolved:
                unresolved[context, action] += 1
            for asset, path_id, bare in resolved:
                uses[context, action, asset, path_id, bare] += 1
    rows = []
    for (context, action, asset, path_id, bare), count in sorted(uses.items()):
        row = spawn_use(asset, path_id, context, action, count, {})
        if not bare:
            row['native_spawn_path'] = row['runtime_code_path'] = None
        rows.append(row | {'asset': asset, 'id': path_id, 'bare_reference': bare})
    return {'tables': tables, 'literal_uses': rows,
            'unresolved_actions': [{'context': context, 'action': action, 'count': count}
                                   for (context, action), count in sorted(unresolved.items())]}


def check_spawn_baseline(report, baseline):
    scope = 'direct_spawn_rooms_audited'
    metric = 'prefabs_referenced_but_not_exported'
    if not isinstance(baseline, dict) or not report[scope] or report[scope] != baseline.get(scope):
        raise ValueError('package coverage baseline has a different room FSM scope')
    current, previous = report[metric], baseline.get(metric)
    if any(type(count) is not int or count < 0 for count in (current, previous)):
        raise ValueError('package coverage baseline requires measured spawn counts')
    if current > previous:
        raise ValueError(f'{metric} increased from {previous} to {current}')


def exporter_skip_report(paths, rooms):
    report = {}
    for path in paths:
        audit = json.loads(path.read_text(encoding='utf-8'))
        key = audit['exporter']
        if key in report:
            raise ValueError(f'duplicate skip audit: {key}')
        skips = [entry for entry in audit['skips'] if entry['room'] in rooms]
        report[key] = {'count': len(skips), 'entries': skips}
    return report


def packaged_object_section(path, target):
    if not path.is_file():
        return None, set()
    from export_enemy_particles import HEAD, FLOATS, SAMPLES

    data = path.read_bytes()
    sizes = {b'HRB1': 16, b'HRB2': 20, b'HRL1': 8, b'HRX1': 8, b'HRT1': 8,
             b'HRS1': 48, b'HRC1': 16, b'HRG1': 20,
             b'HRE1': HEAD.size + 4 * (FLOATS + 5 * SAMPLES)}
    record_size = {b'HRO2': 76, b'HRO3': 84}.get(data[:4])
    if len(data) < 8 or record_size is None:
        raise ValueError(f'Invalid room object table: {path}')
    object_count = struct.unpack_from('<I', data, 4)[0]
    object_end = 8 + record_size * object_count
    if object_end > len(data):
        raise ValueError(f'Truncated room object table: {path}')
    offset = object_end
    while offset + 8 <= len(data):
        tag, count = struct.unpack_from('<4sI', data, offset)
        offset += 8
        if tag == target:
            stride = sizes[tag]
            if count > (len(data) - offset) // stride:
                raise ValueError(f'Truncated object section {tag!r}: {path}')
            owners = {struct.unpack_from('<I', data, offset + stride * index)[0] for index in range(count)}
            flags_offset = 40 if data[:4] == b'HRO2' else 48
            pooled = {struct.unpack_from('<I', data, pos)[0] for pos in range(8, object_end, record_size)
                      if data[pos + flags_offset] & 128}
            return owners, pooled
        if tag == b'HRP1':
            for _ in range(count):
                if offset + 8 > len(data):
                    raise ValueError(f'Truncated outlines: {path}')
                offset += 8 + 8 * struct.unpack_from('<H', data, offset + 4)[0]
        elif tag in sizes:
            offset += sizes[tag] * count
        else:
            return None, set()
    if offset != len(data):
        raise ValueError(f'Truncated room object table: {path}')
    return set(), set()


def packaged_blood(path):
    from export_enemy_particles import BLOOD, SPLASH

    owners, _ = packaged_object_section(path, b'HRE1')
    return None if owners is None else {BLOOD, SPLASH} <= owners


def packaged_falls(path):
    owners, pooled = packaged_object_section(path, b'HRG1')
    return (owners or set()) & pooled


def spawn_use(asset, path_id, room, action, count, packaged, blood_sections=None, fling_sections=None):
    in_table = (asset, path_id) in packaged[room] if room in packaged else None
    native = native_spawn_path(asset, path_id, room, action)
    exporter = 'tools/psp/room_spawns.py:pack (HRS1)' if in_table else None
    packaged_exporter = exporter
    runtime = native
    if not runtime and in_table and action in DIRECT_ROOM_SPAWNS:
        runtime = 'include/room_fsms.hpp:CreateObject / SpawnObjectFromGlobalPool'
    if not runtime and in_table and action in TIMED_ROOM_SPAWNS and not room.startswith('@'):
        runtime = f'include/room_fsms.hpp:{action}'
    section = (fling_sections or {}).get(room, {}).get((asset, path_id))
    if in_table and action in ROOM_POOL_FLING_ACTIONS and section:
        packaged_exporter = exporter = f'tools/psp/room_spawns.py:pack (HRS1 + {section})'
        runtime = 'include/room_fsms.hpp:flingRoomPool'
    if (asset, path_id) == ('resources.assets', 7991) and not room.startswith('@') and action in BLOOD_ACTIONS:
        exporter = 'tools/psp/export_enemy_particles.py:blood_records (HRE1)'
        if blood_sections and blood_sections.get(room) is True:
            packaged_exporter = exporter
        runtime = 'include/room_fsms.hpp:SpawnBlood / SpawnBloodTime'
    return {'room': room, 'action': action, 'count': count, 'in_room_spawn_table': in_table,
            'exporter': packaged_exporter,
            'exporter_code_path': exporter, 'runtime_code_path': runtime, 'native_spawn_path': native}


def field_values(value, prefix=''):
    if isinstance(value, dict) and set(value) != {'m_FileID', 'm_PathID'} and value:
        for key, child in value.items():
            yield from field_values(child, f'{prefix}.{key}' if prefix else key)
    elif prefix:
        yield prefix, value


def field_paths(kind, field):
    exporter, runtime, covered = PORT_PATHS.get(kind, ('', '', ()))
    return PARTIAL_PORT_PATHS.get((kind, field), (exporter, runtime) if field in covered else ('unknown', 'unknown'))


class Inventory:
    def __init__(self):
        self.samples = Counter()
        self.non_default = Counter()
        self.rooms = defaultdict(set)
        self.prefab_samples = Counter()
        self.errors = Counter()
        self.spawns = defaultdict(Counter)
        self.unresolved_actions = Counter()

    def add(self, room, kind, tree):
        defaults = DEFAULTS.get(kind, {})
        for field, value in field_values(tree):
            key = kind, field
            self.samples[key] += 1
            self.rooms[key].add(room)
            if field in defaults and value != defaults[field]:
                self.non_default[key] += 1

    def write(self, output):
        with (output / 'field-coverage.csv').open('w', encoding='utf-8', newline='') as handle:
            writer = csv.writer(handle)
            writer.writerow(('type', 'field', 'samples', 'rooms', 'prefab_samples', 'non_default', 'exporter', 'runtime'))
            for kind, field in sorted(self.samples):
                key = kind, field
                export_path, read_path = field_paths(kind, field)
                writer.writerow((*key, self.samples[key], len(self.rooms[key] - {'@global', '@knight'}), self.prefab_samples[key],
                                 self.non_default[key] if field in DEFAULTS.get(kind, {}) else 'unknown',
                                 export_path, read_path))

    def field_gap_report(self):
        missing_export, unread, unknown_export, unknown_runtime = [], [], 0, 0
        for key in sorted(self.samples):
            kind, field = key
            exporter, runtime = field_paths(kind, field)
            if key not in UNUSED_ORIGINAL_FIELDS:
                if exporter == 'unknown' or (exporter == 'not exported' and field not in DEFAULTS.get(kind, {})):
                    unknown_export += 1
                elif exporter == 'not exported' and self.non_default[key]:
                    missing_export.append(key)
            if runtime == 'unknown' and exporter != 'not exported':
                unknown_runtime += 1
            elif key in EXPORTED_NOT_READ_FIELDS:
                unread.append(key)
        return {'fields_used_but_not_exported': len(missing_export) if not unknown_export else None,
                'fields_exported_but_not_read': len(unread) if not unknown_runtime else None,
                'verified_fields_used_but_not_exported': missing_export,
                'verified_fields_exported_but_not_read': unread,
                'fields_with_unknown_export_gap': unknown_export,
                'fields_with_unknown_runtime_gap': unknown_runtime}


class Original:
    def __init__(self, data):
        import UnityPy
        from managed_dlls import load_managed
        from watcher_unity import AlignedGenerator

        self.data = data
        self.env = UnityPy.Environment(path=str(data))
        generator = AlignedGenerator('6000.0.61f1')
        load_managed(generator, str(data / 'Managed'))
        self.env.typetree_generator = generator
        self.scripts = {}

    def file(self, name):
        for asset in self.env.files.values():
            if getattr(asset, 'name', None) == name:
                return asset
        return self.env.load_file(str(self.data / name))

    def clear(self):
        self.env.files.clear()

    @staticmethod
    def reference(asset, pointer):
        file_id = pointer['m_FileID']
        name = asset.name if file_id == 0 else asset.externals[file_id - 1].path.replace('\\', '/').rsplit('/', 1)[-1]
        return name, pointer['m_PathID']

    def object(self, reference):
        return self.file(reference[0]).objects.get(reference[1])

    def fsm_spawns(self, asset, tree, room, inventory):
        from export_gate_fsms import decode_actions, objref

        fsm = tree['fsm']
        template = tree.get('fsmTemplate')
        state_asset = asset
        states = fsm.get('states', [])
        variables = defaultdict(list)
        for field in ('gameObjectVariables', 'objectVariables'):
            for variable in (fsm.get('variables') or {}).get(field, []):
                ref = objref(variable.get('value'))
                if ref:
                    variables[variable['name']].append(self.fsm_ref(asset, ref))
        if template and template['m_PathID']:
            reader = self.object(self.reference(asset, template))
            state_asset = reader.assets_file
            states = reader.read_typetree()['fsm'].get('states', [])
        actions = [action for state in states for action in decode_actions(state['actionData']) if action['enabled']]
        for action in actions:
            params = action['params']
            if action['type'] == 'SetGameObject' and isinstance(params.get('variable'), dict):
                target = params['variable'].get('var')
                value = params.get('gameObject')
                if target and isinstance(value, dict):
                    variables[target].append(self.fsm_ref(state_asset, value))
        for action in actions:
            kind = action['type']
            if not is_spawn_action(kind):
                continue
            implicit = implicit_spawn_target(self, kind)
            if implicit is not None:
                inventory.spawns[implicit][room, kind] += 1
                continue
            fields = SPAWN_FIELDS & action['params'].keys()
            if not fields:
                inventory.unresolved_actions[room, kind, 'no recognized target parameter'] += 1
            for name in sorted(fields):
                refs = list(references(action['params'][name], variables))
                if not refs:
                    inventory.unresolved_actions[room, kind, name] += 1
                for ref in refs:
                    ref = self.fsm_ref(state_asset, ref)
                    inventory.spawns[ref['asset'], ref['go']][room, kind] += 1

    def fsm_ref(self, asset, value):
        if value.get('go') and not value.get('asset'):
            name, _ = self.reference(asset, {'m_FileID': value.get('file', 0), 'm_PathID': value['go']})
            return {'asset': name, 'go': value['go']}
        return value

    def hierarchy(self, root):
        pending, seen = [root], set()
        while pending:
            key = pending.pop()
            if key in seen:
                continue
            seen.add(key)
            reader = self.object(key)
            if reader is None or reader.type.name != 'GameObject':
                continue
            asset = reader.assets_file
            for entry in reader.read_typetree()['m_Component']:
                child = self.object(self.reference(asset, entry['component']))
                if child is None:
                    continue
                yield child
                if child.type.name in ('Transform', 'RectTransform'):
                    for transform in child.read_typetree()['m_Children']:
                        descendant = self.object(self.reference(child.assets_file, transform))
                        if descendant is not None:
                            pending.append(self.reference(descendant.assets_file,
                                                          descendant.read_typetree()['m_GameObject']))

    def global_roots(self):
        from export_global_fsms import COLLECTIONS, ROOTS

        for name in COLLECTIONS:
            asset = self.file(name)
            targets = set(ROOTS) | ({'Knight'} if name == 'resources.assets' else set())
            for reader in asset.objects.values():
                if reader.type.name == 'GameObject':
                    object_name = reader.read_typetree()['m_Name']
                    if object_name in targets:
                        yield (name, reader.path_id), '@knight' if object_name == 'Knight' else '@global'

    def script(self, asset, pointer):
        key = self.reference(asset, pointer)
        if key not in self.scripts:
            script = self.file(key[0]).objects[key[1]].read_typetree()
            self.scripts[key] = '.'.join(filter(None, (script['m_Namespace'], script['m_ClassName'])))
        return self.scripts[key]

    def scene_levels(self):
        for reader in self.file('globalgamemanagers').objects.values():
            if reader.type.name == 'BuildSettings':
                return {Path(scene.replace('\\', '/')).stem: f'level{index}'
                        for index, scene in enumerate(reader.read_typetree()['scenes'])}
        raise ValueError('BuildSettings not found')

    def room(self, level, room, inventory):
        asset = self.file(level)
        component_ids = set()
        for reader in asset.objects.values():
            if reader.type.name == 'GameObject':
                component_ids.update(self.reference(asset, entry['component'])
                                     for entry in reader.read_typetree()['m_Component'])
        for name, path_id in sorted(component_ids):
            reader = self.file(name).objects.get(path_id)
            if reader is None:
                inventory.errors[room, 'missing component'] += 1
                continue
            self.component(reader, room, inventory, discover=True)
        self.clear()

    def component(self, reader, room, inventory, discover=False):
        kind = reader.type.name
        try:
            tree = reader.read_typetree()
            if kind == 'MonoBehaviour':
                kind = self.script(reader.assets_file, tree['m_Script'])
        except (ValueError, KeyError, RuntimeError, IndexError, EOFError, AssertionError) as error:
            inventory.errors[room, kind, type(error).__name__] += 1
            return
        inventory.add(room, kind, tree)
        if discover:
            for field in pool_fields(kind, tree):
                for pointer in unity_pointers(tree[field]):
                    key = self.reference(reader.assets_file, pointer)
                    target = self.object(key)
                    if target is None:
                        inventory.errors[room, f'{kind}.{field}', 'missing pool reference'] += 1
                    elif target.type.name == 'GameObject':
                        inventory.spawns[key][room, f'{kind}.{field}'] += 1
        if discover and kind == 'PlayMakerFSM':
            try:
                self.fsm_spawns(reader.assets_file, tree, room, inventory)
            except (ValueError, KeyError, RuntimeError, IndexError, EOFError, AssertionError, AttributeError) as error:
                inventory.errors[room, 'FSM spawn scan', type(error).__name__] += 1


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--game', type=Path)
    scope = parser.add_mutually_exclusive_group(required=True)
    scope.add_argument('--package-report', type=Path, help='audit packaged data/scenes without scanning originals')
    scope.add_argument('--scenes', type=Path, help='the packaged data/scenes directory')
    scope.add_argument('--all-rooms', action='store_true', help='use the all-rooms build selection')
    scope.add_argument('--room', action='append', help='limit an audit to one or more original scenes')
    parser.add_argument('--package-scenes', type=Path, help='compare selected rooms with a packaged data/scenes directory')
    parser.add_argument('--package-baseline', type=Path, help='fail if the direct spawn count rises against this report')
    parser.add_argument('--skip-audit', type=Path, action='append', default=[], help='include a named exporter skip report')
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args(argv)
    if args.package_baseline and not args.package_report:
        parser.error('--package-baseline requires --package-report')
    if args.package_report:
        scenes = args.package_report
        rooms = {path.parent.name for path in scenes.glob('*/scene.bin')}
        report = packaged_spawn_report(scenes, rooms)
        report['exporter_skips'] = exporter_skip_report(args.skip_audit, rooms)
        if args.package_baseline:
            try:
                check_spawn_baseline(report, json.loads(args.package_baseline.read_text(encoding='utf-8')))
            except (OSError, ValueError) as error:
                parser.exit(1, f'{error}\n')
        args.out.mkdir(parents=True, exist_ok=True)
        (args.out / 'package-spawn-coverage.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
        print(f"Direct spawn audit: {report['direct_spawn_tables_audited']} tables, "
              f"{report['prefabs_referenced_but_not_exported']} distinct targets missing")
        return
    if not args.game:
        parser.error('--game is required for the original census')
    if args.all_rooms:
        from export_steam_route import all_rooms
        rooms = {*all_rooms(), 'Tutorial_01'}
    elif args.scenes:
        rooms = {path.parent.name for path in args.scenes.glob('*/scene.bin')} | {'Tutorial_01'}
    else:
        rooms = set(args.room)
    source = Original(args.game / 'hollow_knight_Data')
    levels = source.scene_levels()
    source.clear()
    inventory = Inventory()
    for room in sorted(rooms):
        source.room(levels[room], room, inventory)
    if args.all_rooms or args.scenes:
        for root, context in source.global_roots():
            for reader in source.hierarchy(root):
                source.component(reader, context, inventory, discover=True)
        source.clear()
    prefab_rows = []
    package_scenes = args.package_scenes or args.scenes
    packaged = package_evidence(package_scenes, rooms) if package_scenes else {}
    fling_sections = packaged_fling_sections(package_scenes, packaged)
    blood_sections = {room: packaged_blood(package_scenes / room / 'room-objects.bin')
                      for (room, action) in inventory.spawns.get(('resources.assets', 7991), {})
                      if room in packaged and action in BLOOD_ACTIONS}
    previous_asset = None
    scanned = set()
    pending = sorted(inventory.spawns, reverse=True)
    while pending:
        name, path_id = pending.pop()
        if (name, path_id) in scanned:
            continue
        scanned.add((name, path_id))
        if name != previous_asset:
            source.clear()
            previous_asset = name
        reader = source.object((name, path_id))
        if reader is not None and reader.type.name == 'GameObject':
            prefab = Inventory()
            for component in source.hierarchy((name, path_id)):
                source.component(component, f'@prefab:{name}:{path_id}', prefab, discover=True)
            for target in sorted(prefab.spawns, reverse=True):
                if target not in inventory.spawns:
                    pending.append(target)
                inventory.spawns[target].update(prefab.spawns[target])
            inventory.errors.update(prefab.errors)
            inventory.unresolved_actions.update(prefab.unresolved_actions)
            inventory.samples.update(prefab.samples)
            inventory.prefab_samples.update(prefab.samples)
            inventory.non_default.update(prefab.non_default)
            fields = defaultdict(list)
            for kind, field in sorted(prefab.samples):
                fields[kind].append(field)
            prefab_rows.append({'asset': name, 'id': path_id, 'name': reader.read_typetree()['m_Name'],
                                'components': fields})
    prefab_rows.sort(key=lambda row: (row['asset'], row['id']))
    for row in prefab_rows:
        name, path_id = row['asset'], row['id']
        row['uses'] = [spawn_use(name, path_id, room, action, count, packaged, blood_sections, fling_sections)
                       for (room, action), count in sorted(inventory.spawns[name, path_id].items())]
    args.out.mkdir(parents=True, exist_ok=True)
    inventory.write(args.out)
    (args.out / 'spawned-prefab-coverage.json').write_text(json.dumps(prefab_rows, indent=2) + '\n', encoding='utf-8')
    summary = {'rooms': len(rooms), 'original_rooms_audited': sorted(rooms),
               'component_types_never_run': None, 'rooms_with_package_evidence': len(packaged),
               'types': len({kind for kind, _ in inventory.samples}),
               'fields': len(inventory.samples), 'fields_with_known_default': sum(
                   field in DEFAULTS.get(kind, {}) for kind, field in inventory.samples),
               'spawn_targets': len(prefab_rows), 'unresolved_spawn_targets': len(inventory.spawns) - len(prefab_rows),
               **packaged_spawn_report(package_scenes, rooms), **inventory.field_gap_report(),
               'exporter_skips': exporter_skip_report(args.skip_audit, rooms),
               'unresolved_spawn_actions': [{'context': context, 'count': count}
                                            for context, count in sorted(inventory.unresolved_actions.items())],
               'decode_errors': [{'context': context, 'count': count}
                                 for context, count in sorted(inventory.errors.items())]}
    (args.out / 'field-coverage-summary.json').write_text(json.dumps(summary, indent=2) + '\n', encoding='utf-8')
    print(f"{summary['rooms']} rooms, {summary['types']} types, {summary['fields']} fields, "
          f'{sum(inventory.errors.values())} component decode errors')


if __name__ == '__main__':
    main()
