"""Export every PlayMaker FSM of one room (templated FSMs included) into an HFT1 table and audit it.

General room approach (docs/psp/best-port-plan.md section 3, option 2): instead of hand-porting one object at a
time, the builder writes all FSMs of the room and reports every action type the PSP FSM runtime does not run yet,
so an unported object shows up at build time instead of silently missing in the game.

Templated FSMs: like fsm_extract.template_fsm in the public HK3DS (github.com/silviognotti/HK3DS, MIT; notice in
tools/psp/export_gate_fsms.py), the template's states, events and start state run with the component's own variable
values. Templates come from --templates (JSON per '<asset file>-<path id>.json' plus '<level>-externals.json').

    python -I tools/psp/export_room_fsms.py <scene object dir> --level level76 --templates <dir> \
        --out room-fsms.bin [--audit audit.json] [--supported include/fsm_table.hpp include/scene_gate_fsms.hpp]
"""
import argparse
import json
import os
import re
import struct
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from compile_fsm_table import Table  # noqa: E402
from export_gate_fsms import decode_fsm, objref  # noqa: E402


def load_templates(directory, level):
    if not directory:
        return [], {}
    directory = Path(directory)
    externals_path = directory / f'{level}-externals.json'
    externals = json.loads(externals_path.read_text(encoding='utf-8')) if externals_path.is_file() else []
    templates = {p.stem: p for p in directory.glob('*.json') if not p.stem.endswith('-externals')}
    # A checkout whose _private/fsm-templates holds only the *-externals.json files (task worktrees) has no
    # templates: every templated FSM (npc_control, Geo Rock, Bench Control...) would be dropped without an error,
    # and the written table loses NPC talk and more (Crossroads_ShamanTemple, 12-20). Refuse instead.
    if directory.is_dir() and not templates and any(directory.glob('*-externals.json')):
        raise FileNotFoundError(f'{directory} has no FSM templates, only externals files: copy _private/fsm-templates '
                                'from a full checkout before exporting room FSMs')
    return externals, templates


def name_assets(value, externals):
    """{"go", "file"} references -> {"go", "asset": file name}: a FileID indexes the externals of the file the FSM
    was serialized in (the level for its own FSMs, the template's asset file for templates), so it is resolved here,
    where that file is known. Unknown externals keep the index under "file"."""
    if isinstance(value, dict):
        if 'go' in value and 'file' in value and isinstance(value['file'], int):
            fid = value['file']
            if 0 < fid <= len(externals):
                return {'go': value['go'], 'asset': externals[fid - 1]}
            return dict(value)
        return {k: name_assets(v, externals) for k, v in value.items()}
    if isinstance(value, list):
        return [name_assets(v, externals) for v in value]
    return value


# AudioClips, TransitionToAudioSnapshot's AudioMixerSnapshot and ApplyMusicCue's MusicCue: assets, never scene objects
# (Room_Ouiji's shade FSM template named Shade mixer snapshots 3856 / 3868 by FileID 0 only, so the runtime could not
# resolve them; Hive_05 Hive Knight Control names its MusicCue sharedassets389:95 the same way).
AUDIO_CLIP_KEYS = ('audioClip', 'oneShotClip', 'audioClips', 'snapshot', 'musicCue')


def name_template_clips(value, own_asset):
    """AudioClip parameters of a template FSM that point into the template's own file (FileID 0, a bare {"go"}) ->
    {"go", "asset": own_asset}. An asset file cannot reference scene objects, so FileID 0 there is the file itself;
    only clip parameters are named, because a bare prefab {"go"} is a game pool the runtime resolves (spawnPrefab)."""
    def clip(v):
        if isinstance(v, dict) and 'go' in v and 'file' not in v and 'asset' not in v and own_asset:
            return {'go': v['go'], 'asset': own_asset}
        return v
    if isinstance(value, dict):
        out = {}
        for k, v in value.items():
            if k in AUDIO_CLIP_KEYS:
                out[k] = [clip(x) for x in v] if isinstance(v, list) else clip(v)
            else:
                out[k] = name_template_clips(v, own_asset)
        return out
    if isinstance(value, list):
        return [name_template_clips(v, own_asset) for v in value]
    return value


def name_own_spawns(states, own_asset):
    """The prefab of a spawn action in an FSM that lives in an asset file (a template or a spawned prefab), named by a
    bare {"go"} (FileID 0) -> {"go", "asset": own_asset}: "Corpse Big Fly 1" creates "Corpse Big Fly Burster" of its own
    sharedassets40 (Gruz Mother's babies), which no pool could find without the file name (2026-12-25)."""
    for state in states or ():
        for action in state.get('actions') or ():
            if action.get('type') not in ('CreateObject', 'SpawnObjectFromGlobalPool'):
                continue
            target = (action.get('params') or {}).get('gameObject')
            if isinstance(target, dict) and target.get('go') and not {'file', 'asset', 'var', 'owner'} & target.keys():
                action['params']['gameObject'] = {'go': target['go'], 'asset': own_asset}
    return states


def template_externals(directory, asset):
    p = Path(directory) / f'{asset}-externals.json' if directory else None
    return json.loads(p.read_text(encoding='utf-8')) if p and p.is_file() else []


class MissingFsmTemplate(ValueError):
    def __init__(self, room, owner, name, file_id, path_id):
        super().__init__(f'{room}: missing FSM template {file_id}:{path_id} for {name} (owner {owner})')
        self.owner = owner
        self.file_id, self.path_id = file_id, path_id


def boss_loaders(level, scene, variants=None):
    from export_enemy_particles import room_level, tree
    environment, _source = room_level(level)
    objects = next(asset.objects for asset in environment.files.values() if getattr(asset, 'name', '') == level)
    for component in objects.values():
        if component.type.name != 'MonoBehaviour' or scene.encode() not in component.get_raw_data():
            continue
        data = tree(component)
        if not data or data.get('sceneNameToLoad') != scene or not data.get('m_Enabled') or 'extraBoolTests' not in data:
            continue
        alternate = data.get('altSceneNameToLoad')
        if variants and scene in variants and alternate in variants:
            data = dict(data, overlayRange=variants[scene], alternateOverlayRange=variants[alternate])
        owner = data['m_GameObject']['m_PathID']
        action = {'type': 'SceneAdditiveLoadConditional', 'params': data}
        yield owner, tree(objects[owner])['m_Name'], {'fsm': action['type'], 'start': 'Load',
              'states': [{'name': 'Load', 'actions': [action]}]}, 'own'


def event_senders(level):
    """SendPlaymakerEventOnEnable of a level: OnEnable broadcasts eventName to every FSM (the defeated False Knight's
    room opens Battle Gate 2 with it), as an FSM of one state."""
    from export_enemy_particles import room_level, tree
    environment, _source = room_level(level)
    objects = next(asset.objects for asset in environment.files.values() if getattr(asset, 'name', '') == level)
    for component in objects.values():
        if component.type.name != 'MonoBehaviour':
            continue
        data = tree(component)
        if not isinstance(data, dict) or not data.get('m_Enabled') or not data.get('eventName') or \
                {key for key in data if not key.startswith('m_')} != {'eventName'}:
            continue
        owner = data['m_GameObject']['m_PathID']
        action = {'type': 'SendEventByName', 'enabled': True, 'params': {
            'eventTarget': {'target': 4, 'fsmName': '', 'go': {'owner': True}, 'children': False, 'exclude': False},
            'sendEvent': data['eventName'], 'delay': 0, 'everyFrame': False}}
        yield owner, tree(objects[owner])['m_Name'], {'fsm': 'SendPlaymakerEventOnEnable', 'start': 'Enable',
              'states': [{'name': 'Enable', 'actions': [action]}]}, 'own'


def lookup_names(fsm):
    fields = {'FindGameObject': 'objectName', 'FindChild': 'childName', 'GetChild': 'childName'}
    variables = fsm.get('variables') or {}
    lookups = []
    for state in fsm['states']:
        for action in state.get('actions', ()):
            if not action.get('enabled', True):
                continue
            kind = action['type']
            params = action.get('params') or {}
            if kind in fields:
                lookups.append(params.get(fields[kind]))
    names = set()
    visited = set()
    while lookups:
        value = lookups.pop()
        if isinstance(value, str) and value:
            names.add(value)
        elif isinstance(value, dict) and (name := value.get('var')) and name not in visited:
            visited.add(name)
            variable = variables.get(name, {})
            if variable.get('type') == 'string':
                lookups.append(variable.get('value'))
    return names

def _original_additive_fsms(level, seen, records):
    """Add missing additive PlayMakerFSM records directly from the original level asset."""
    if not re.fullmatch(r'level\d+', level):
        return 0
    from export_enemy_particles import room_level, tree
    environment, _ = room_level(level)
    asset = next((file for file in environment.files.values() if getattr(file, 'name', '') == level), None)
    if asset is None:
        return 0
    objects = asset.objects
    added = 0
    for reader in objects.values():
        if reader.type.name != 'MonoBehaviour':
            continue
        data = tree(reader)
        if isinstance(data, dict) and isinstance(data.get('fsm'), dict) and 'm_Structure' not in data:
            data = dict(data, m_Structure={key: value for key, value in data.items()
                                        if key not in ('m_GameObject', 'm_Enabled', 'm_Script', 'm_Name')})
        structure = data.get('m_Structure') if isinstance(data, dict) else None
        if not isinstance(structure, dict) or not isinstance(structure.get('fsm'), dict):
            continue
        component_name = f'{level}-{reader.path_id}.json'
        if component_name in seen:
            continue
        owner = int((data.get('m_GameObject') or {}).get('m_PathID') or 0)
        if not owner:
            continue
        owner_name = f'{level}-{owner}.json'
        owner_reader = objects.get(owner)
        if owner_reader is not None and owner_name not in seen:
            owner_data = tree(owner_reader)
            components = []
            for item in owner_data.get('m_Component', ()):
                reference = item.get('component') if isinstance(item, dict) else None
                if isinstance(reference, dict):
                    components.append({'m_Component': reference})
            records[owner_name] = dict(m_Name=owner_data.get('m_Name', '?'),
                                       m_IsActive=owner_data.get('m_IsActive', True),
                                       m_Components=components)
            seen[owner_name] = Path(owner_name)
        records[component_name] = data
        seen[component_name] = Path(component_name)
        added += 1
    return added

def room_fsms(scene_dir, level='', templates_dir=None, *, read_bytes=Path.read_bytes, input_skips=None, prefab_asset=None, disabled_out=None, additive=False):
    """[(owner_id, owner_name, fsm_json, source)] for every FSM in the room; source is 'own' or 'template'.
    Also returns templated FSMs whose template is missing."""
    externals, templates = load_templates(templates_dir, level)
    found, missing = [], []
    # The scene export splits objects over visuals/, terrain/ and tk2d/ (and possibly more); an FSM on an object
    # exported only for terrain (Death Respawn Trigger, Title And Music) is still part of the room.
    scene_dir = Path(scene_dir)
    room_name = scene_dir.parent.name if scene_dir.name == 'visuals' else scene_dir.name
    folders = [scene_dir] + ([scene_dir.parent / d for d in ('terrain', 'tk2d') if (scene_dir.parent / d).is_dir()]
                             if scene_dir.name == 'visuals' else [])
    seen = {}
    records = {}
    lookup_owners = {}
    for d in folders:
        for q in d.glob('*-*.json'):
            asset = q.name.rsplit('-', 1)[0]
            # A joined level may share the room's own folder (Grimm_Main_Tent): the room's objects are not part of it
            # and must not be read a second time with the joined level's externals.
            if additive and asset != level and re.fullmatch(r'level\d+', asset):
                continue
            if prefab_asset is None or asset == prefab_asset:
                seen.setdefault(q.name, q)
    if additive:
        imported = _original_additive_fsms(level, seen, records)
        if imported:
            print(f'{room_name}: imported {imported} original FSMs for {level}', file=sys.stderr)
    def sibling(name):
        return seen.get(name)
    def object_json(path):
        if path is None:
            return None
        if path.name in records:
            return records[path.name]
        return json.loads(path.read_text(encoding='utf-8'))
    def object_bytes(path):
        if path.name in records:
            return json.dumps(records[path.name]).encode('utf-8')
        return read_bytes(path)
    parents = {}  # GameObject path id -> (its Transform file, the father Transform path id)
    triggers, controllers, activators = [], {}, {}
    for p in sorted(seen.values(), key=lambda q: q.name):
        try:
            raw = object_bytes(p)
            if b'"m_Father"' not in raw and b'"m_Structure"' not in raw and b'"m_Name"' not in raw and b'\\' not in raw:
                continue
            j = json.loads(raw.decode('utf-8'))
            if not prefab_asset and isinstance(j, dict) and 'm_Name' in j and 'm_IsActive' in j:
                try:
                    collection, owner = p.stem.rsplit('-', 1)
                    if not level or collection == level:
                        lookup_owners.setdefault(j['m_Name'], set()).add(int(owner))
                except (IndexError, ValueError):
                    pass
        except (OSError, ValueError) as error:
            reason = type(error).__name__
            if input_skips is not None:
                input_skips[reason] += 1
            message = f'{room_name}: skipped room object {p.name} ({reason})'
            if os.environ.get('HKPSP_STRICT') == '1':
                raise ValueError(message) from error
            print(message, file=sys.stderr)
            continue
        if isinstance(j, dict) and 'm_Father' in j and 'm_GameObject' in j:
            parents[int(j['m_GameObject'].get('m_PathID') or 0)] = (p, int(j['m_Father'].get('m_PathID') or 0))
        s = j.get('m_Structure') if isinstance(j, dict) else None
        if isinstance(s, dict) and 'activateStaggered' in s and j.get('m_Enabled', 1):
            owner = j['m_GameObject']['m_PathID']
            obj = sibling(f"{p.name.rsplit('-', 1)[0]}-{owner}.json")
            # A sibling with the owner's id can be another asset's object (joined additive levels share ids).
            components = object_json(obj).get('m_Components') if obj else None
            if components is not None:
                activators[owner] = (bool(s['activateStaggered']),
                                     [item['m_Component']['m_PathID'] for item in components])
        f = s.get('fsm') if isinstance(s, dict) else None
        if (isinstance(f, dict) and 'm_PathID' in f and j.get('m_Enabled')
                and all(isinstance(s.get(key), str) for key in ('enterEvent', 'exitEvent'))):
            triggers.append((p, j['m_GameObject']['m_PathID'], f, s))
        if not (isinstance(f, dict) and 'states' in f):
            continue
        if 'category' in s and 'fsmTemplate' not in s:
            continue  # an FsmTemplate asset, run only through the components that use it
        go = int((j.get('m_GameObject') or {}).get('m_PathID') or 0)
        g = sibling(f"{p.name.rsplit('-', 1)[0]}-{go}.json")
        name = object_json(g).get('m_Name') if go and g else '?'
        source = 'own'
        ref = objref(s.get('fsmTemplate'))
        if ref:
            template = s['fsmTemplate']
            fid, pid = int(template.get('m_FileID') or 0), int(template.get('m_PathID') or 0)
            # FileID 0: a template serialized in the same file as the component (the Knight prefab's own
            # damages_enemy templates in resources.assets).
            key = (f'{externals[fid - 1]}-{pid}' if 0 < fid <= len(externals) else
                   f'{level}-{pid}' if fid == 0 and level else None)
            local_template = sibling(f'{level}-{pid}.json') if prefab_asset and fid == 0 else None
            # Same-file templates of spawned UI/effect prefabs live in resources.assets (export_fsm_templates_unitypy).
            template_path = local_template or templates.get(key) or (
                templates.get(f'resources.assets-{pid}') if fid == 0 and prefab_asset else None)
            if template_path is None:
                authored = any(state.get('actions') or state.get('transitions') or
                               state.get('actionData', {}).get('actionNames')
                               for state in f.get('states', []))
                if authored:
                    decoded = decode_fsm(f, name, scene=scene_dir.parent.name if scene_dir.name == 'visuals' else scene_dir.name)
                    decoded = name_assets(decoded, externals)
                    decoded['component_id'] = int(p.stem.split('-', 1)[1])
                    found.append((go, name, decoded, source))
                    controllers[p.name] = (go, decoded['fsm'])
                    continue
                missing.append(dict(owner=go, name=name, template=[fid, pid], key=key, level=level))
                if os.environ.get('HKPSP_STRICT') == '1':
                    raise MissingFsmTemplate(room_name, go, name, fid, pid)
                continue
            tj = json.loads(template_path.read_text(encoding='utf-8'))
            # A template exported as a whole FsmTemplate asset keeps its FSM under m_Structure.
            tf = tj['fsm'] if 'fsm' in tj else tj['m_Structure']['fsm']
            # Template states/events/start with this component's variable values (HK3DS fsm_extract).
            f = dict(tf, name=f.get('name') or tf.get('name'), variables=f.get('variables') or tf.get('variables'))
            if local_template is None:
                source = 'template'
        decoded = decode_fsm(f, name, scene=scene_dir.parent.name if scene_dir.name == 'visuals' else scene_dir.name)
        if source == 'template':
            # States and actions come from the template's asset file; variables from this level's component.
            asset_ext = template_externals(templates_dir, key.rsplit('-', 1)[0])
            decoded['states'] = name_template_clips(name_assets(decoded['states'], asset_ext), key.rsplit('-', 1)[0])
            decoded['variables'] = name_assets(decoded.get('variables'), externals)
            name_own_spawns(decoded['states'], key.rsplit('-', 1)[0])
        else:
            decoded = name_assets(decoded, externals)
            if prefab_asset:
                name_own_spawns(decoded.get('states'), prefab_asset)
        decoded['component_id'] = int(p.stem.split('-', 1)[1])
        if not j.get('m_Enabled', 1):
            decoded['component_disabled'] = True
        found.append((go, name, decoded, source))
        controllers[p.name] = (go, decoded['fsm'])
    if not prefab_asset:
        names_by_fsm = [lookup_names(fsm) for _, _, fsm, _ in found]
        names = set().union(*names_by_fsm)
        if not additive:
            names = {action['params']['objectName']
                     for _, _, fsm, _ in found for state in fsm['states']
                     for action in state.get('actions', ())
                     if action['type'] == 'FindGameObject' and action.get('enabled', True)
                     and isinstance((action.get('params') or {}).get('objectName'), str)
                     and action['params']['objectName']} - lookup_owners.keys()
        if names and re.fullmatch(r'level\d+', level):
            from export_enemy_particles import room_level
            environment, _ = room_level(level)
            asset = next(file for file in environment.files.values() if getattr(file, 'name', '') == level)
            for reader in asset.objects.values():
                if reader.type.name == 'GameObject' and (name := reader.read().m_Name) in names:
                    lookup_owners.setdefault(name, set()).add(reader.path_id)
        for (_, _, fsm, _), names in zip(found, names_by_fsm):
            fsm['lookup_owners'] = sorted({owner for name in names
                                          for owner in lookup_owners.get(name, ())})
    disabled_components = []
    for owner, _, decoded, _ in found:
        component_disabled = decoded.pop('component_disabled', False)
        if component_disabled and owner in activators:
            staggered, order = activators[owner]
            decoded['fsm_activator'] = (staggered, order.index(decoded['component_id']))
        elif component_disabled:
            if disabled_out is not None:
                disabled_out.append((owner, decoded['fsm']))
    for path, owner, reference, component in triggers:
        prefix = path.name.rsplit('-', 1)[0]
        if reference.get('m_FileID', 0):
            continue
        target = controllers.get(f'{prefix}-{reference["m_PathID"]}.json')
        if not target:
            continue
        target_owner, target_fsm = target
        actions = [{'type': 'SendTrigger2DEventByName', 'params': {
            'trigger': trigger, 'collideTag': 'Player', 'sendEvent': component[key],
            'eventTarget': {'target': 1, 'sceneOwner': target_owner, 'fsmName': target_fsm},
            'initialEnter': trigger == 0,
        }} for trigger, key in ((0, 'enterEvent'), (2, 'exitEvent')) if component[key]]
        if actions:
            go_file = sibling(f'{prefix}-{owner}.json')
            name = object_json(go_file).get('m_Name', '?') if go_file else '?'
            found.append((owner, name, {'fsm': f'Trigger Events {path.stem}', 'start': 'Listen',
                         'states': [{'name': 'Listen', 'actions': actions}]}, 'own'))
    # Runtime snapshots can include authored FSMs below objects whose names end in '(Clone)'. Keep those owners
    # when their source records are present; the object exporter applies its reachability and size guards later.
    t2go = {}
    for go_id, (tp, _f) in parents.items():
        t2go[int(tp.name.rsplit('-', 1)[1][:-5])] = go_id
    def name_of(go_id):
        g = sibling(f"{prefix}-{go_id}.json") if prefix else None
        try:
            return object_json(g).get('m_Name') or '' if g else ''
        except (OSError, ValueError):
            return ''
    # The scene's own file (levelN), the prefix of most exported objects; shared assets sit beside it.
    import collections
    prefix = level or (collections.Counter(n.rsplit('-', 1)[0] for n in seen).most_common(1) or [('', 0)])[0][0]
    # Additive levels joined into this room's tables (tools/psp/additive_levels.py: False Knight's level48), each read
    # with its own externals and moved to its base. A template's states point into the template's asset, so only its
    # variables (this component's, scene references) move.
    if scene_dir.name == 'visuals':
        import additive_levels
        joined = additive_levels.levels(scene_dir)
        variants = additive_levels.variant_ranges(scene_dir, joined)
        primary_names = {span[0]: name for name, span in variants.items() if name.endswith('_boss')}
        for lvl, folder, base in joined:
            if folder.resolve() == scene_dir.resolve() and level == lvl:
                continue
            if level and base in primary_names:
                found.extend(boss_loaders(level, primary_names[base], variants))
            elif folder.name == 'visuals' and level and additive_levels.variant_name(folder) not in variants:
                found.extend(boss_loaders(level, additive_levels.scene_of(folder)))
            nested_disabled = [] if disabled_out is not None else None
            more, gone = room_fsms(folder, lvl, templates_dir, input_skips=input_skips, disabled_out=nested_disabled,
                                   additive=True)
            if disabled_out is not None:
                disabled_out.extend((owner + base, name) for owner, name in nested_disabled)
            if re.fullmatch(r'level\d+', lvl):
                more = [*more, *event_senders(lvl)]
            for go, name, fsm, src in more:
                fsm = additive_levels.shift_fsm(fsm, base) if src == 'own' else \
                    dict(fsm, variables=additive_levels.shift_fsm(fsm.get('variables'), base))
                fsm['lookup_owners'] = [owner + base for owner in fsm.get('lookup_owners', ())]
                found.append((go + base, name, fsm, src))
            missing += [dict(m, owner=m['owner'] + base, level=m.get('level', lvl)) for m in gone]
    found.sort(key=lambda x: x[0])
    return found, missing


def pack_room_fsms(found, table, disabled_components=()):
    """Pack room FSM owners, disabled component records, and the shared table."""
    owners = [go for go, _, _, _ in found]
    valid = {(owner, name) for owner, _, fsm, _ in found for name in (fsm.get('fsm'),)}
    disabled_components = [(owner, name) for owner, name in disabled_components if (owner, name) in valid]
    if len(disabled_components) > len(owners):
        raise ValueError('disabled FSM component count exceeds packed FSM count')
    disabled = b''.join(struct.pack('<I32s', owner, name.encode('ascii', errors='replace')[:31])
                        for owner, name in disabled_components)
    return (b'HRF3' + struct.pack(f'<I{len(owners)}I', len(owners), *owners) +
            struct.pack('<I', len(disabled_components)) + disabled + table.pack())


EXACT_RE = re.compile(r'strcmp\(\s*type\s*,\s*"([A-Za-z0-9]+)"')
PREFIX_RE = re.compile(r'strncmp\(\s*type\s*,\s*"([A-Za-z0-9]+)"')


STUB_RE = re.compile(r'strcmp\(type, "([A-Za-z0-9_]+)"\)\) return true;')


def stub_actions(text):
    """Action types the runtime accepts but does nothing with: every strcmp of the name sits in a one-line
    `if (!strcmp(type, "X")) return true;` or in the long OR list of accepted no-ops right before RoomFsms records an
    unsupported type. A name also compared anywhere else has a real handler (CreateObject: room prefabs) and is not a
    stub. Stubs used to count as supported, so rooms whose FSMs hit them (SetBattleScene: arena gates never opened)
    were reported as complete."""
    # A one-liner whose comment line right above ends in [no-op port] is a port: the decompiled action changes no
    # state the PSP keeps (PreBuildTK2DSprites builds a tk2d mesh the PSP never draws), so it is not a stub.
    prev_line = lambda i: text[text.rfind(chr(10), 0, text.rfind(chr(10), 0, i)) + 1:text.rfind(chr(10), 0, i)]
    spans = [m.span() for m in STUB_RE.finditer(text) if not prev_line(m.start()).rstrip().endswith('[no-op port]')]
    end = text.find('unsupported_.push_back(type)')
    if end > 0:
        ret = text.rfind('return true;', 0, end)
        start = text.rfind(chr(10) + '        if (', 0, ret)
        if start > 0:
            spans.append((start, ret))
    inside = lambda i: any(x <= i < y for x, y in spans)
    seen = {}

    for m in re.finditer(r'strcmp\(type, "([A-Za-z0-9_]+)"\)', text):
        seen[m.group(1)] = seen.get(m.group(1), True) and inside(m.start())
    return {n for n, stub in seen.items() if stub}


def supported_actions(headers):
    """(exact names, prefixes, stubs) the runtime compares action types against (strcmp / strncmp); stubs are the
    accepted no-ops (stub_actions), reported apart from the working types."""
    exact, prefixes, stubs, implemented = set(), set(), set(), set()
    for h in headers:
        text = Path(h).read_text(encoding='utf-8')
        names, local_stubs = set(EXACT_RE.findall(text)), stub_actions(text)
        exact.update(names); prefixes.update(PREFIX_RE.findall(text)); stubs.update(local_stubs)
        implemented.update(names - local_stubs)
    return exact, prefixes, stubs - implemented


def audit(found, missing, supported):
    used, owners = Counter(), {}
    parameter_skips = Counter()
    for go, name, fsm, _ in found:
        parameter_skips.update(row['reason'] for row in fsm.get('parameter_skips', ()))
        for st in fsm['states']:
            for a in st['actions']:
                t = a.get('type') if isinstance(a, dict) else str(a)
                used[t] += 1
                owners.setdefault(t, set()).add(name)
    exact, prefixes, *rest = supported
    stubs = rest[0] if rest else set()
    unsupported = {t: n for t, n in used.items()
                   if t not in exact and not any(t.startswith(s) for s in prefixes)}
    stubbed = {t: n for t, n in used.items() if t in stubs and t not in unsupported}
    return dict(fsms=len(found), templated=sum(1 for x in found if x[3] == 'template'),
                missing_templates=missing, action_types=len(used), parameter_skips=dict(parameter_skips),
                supported_types=sorted(t for t in used if t not in unsupported and t not in stubbed),
                stubbed={t: dict(uses=n, owners=sorted(owners[t])[:8])
                         for t, n in sorted(stubbed.items(), key=lambda x: -x[1])},
                unsupported={t: dict(uses=n, owners=sorted(owners[t])[:8])
                             for t, n in sorted(unsupported.items(), key=lambda x: -x[1])})


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('scene_dir', type=Path)
    a.add_argument('--level', default='')
    a.add_argument('--templates', type=Path)
    a.add_argument('--out', type=Path, required=True)
    a.add_argument('--audit', type=Path)
    root = Path(__file__).resolve().parents[2]
    a.add_argument('--supported', nargs='*', type=Path,
                   default=[root / 'include/fsm_table.hpp', root / 'include/scene_gate_fsms.hpp'])
    args = a.parse_args(argv)
    object_skips = Counter()
    disabled_components = []
    found, missing = room_fsms(args.scene_dir, args.level, args.templates, input_skips=object_skips,
                               disabled_out=disabled_components)
    table = Table(share=True)
    for _, _, fsm, _ in found:
        table.add_fsm(fsm)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(pack_room_fsms(found, table, disabled_components))
    blob = table.pack()
    report = audit(found, missing, supported_actions(args.supported))
    report.update(room=args.scene_dir.parent.name if args.scene_dir.name == 'visuals' else args.scene_dir.name,
                  object_skips=dict(object_skips))
    report.update(bytes=len(blob) + 8 + 4 * len(found), states=len(table.states), actions=len(table.actions))
    if args.audit:
        args.audit.write_text(json.dumps(report, indent=1, ensure_ascii=False), encoding='utf-8')
    print(f"{args.out}: {report['fsms']} FSMs ({report['templated']} from templates, "
          f"{len(missing)} templates missing), {report['bytes']} B; action types {report['action_types']}, "
          f"runtime-supported {len(report['supported_types'])}, unsupported {len(report['unsupported'])}")
    return 0


if __name__ == '__main__':
    sys.exit(main())
