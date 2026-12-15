"""Source-backed initial tk2d artwork sharing the room sprite/owner pipeline."""
import hashlib
import json
from pathlib import Path

# Gates whose visibility and collider a runtime gate FSM owns (battle-gate-fsms.bin, HFT1). Their
# serialized closed pose is static room art; the game hides it once the FSM opens the gate.
# Crossroads_ShamanTemple Bone Gate2144: the PSP drew no gate at all (user 2026-11-29).
# The three temple Shamans (Meeting 1835, Trapped 2080, Killed Blocker 2861) are drawn the same way: their
# room FSMs switch them on and off (SetMeshRenderer, DestroySelf); without them the PSP showed no Shaman before
# the talk and never the second one (user 2026-11-30).
FSM_GATES = {'Abyss_19': frozenset({'level343-2558.json'}),
             'Crossroads_ShamanTemple': frozenset({'level76-2144.json', 'level76-1835.json', 'level76-2080.json',
                                                  'level76-2861.json'}),
             # Sly Dazed (Room_ruinhouse): his room FSMs run the rescue (Tk2dPlayAnimation, talk, SetScale).
             'Room_ruinhouse': frozenset({'level20-26.json'}),
             # Fungus2_05 Battle Gates: BG Control plays Opened/Close/Open clips (the PSP hid them while open).
             'Fungus2_05': frozenset({'level169-645.json', 'level169-31.json'}),
             # Fungus1_31 bench Toll Gates: their Toll Gate FSM opens them after payment (Gate Open, then removes
             # itself); RouteTolls hides both owners once opened. Without this the PSP drew no gates (user 2026-12-07).
             'Fungus1_31': frozenset({'level158-2280.json', 'level158-2713.json'}),
             # Mines_33 Toll Gates, the same Toll Gate FSM; RouteTolls hides them once paid.
             'Mines_33': frozenset({'level272-398.json', 'level272-548.json'})}


def fsm_gates(mapping):
    owned = set(FSM_GATES.get(mapping.get('scene'), ()))
    # In a room on the room FSM runtime the Geo Rock FSM runs each rock (hits, geo, Broken clip, collider), so its
    # serialized pose is room art like the gates above; the native GeoRock actor only exists in King's Pass.
    from room_fsm_scenes import ROOM_FSM_SCENES
    if mapping.get('scene') in ROOM_FSM_SCENES:
        owned |= {r['go'] for r in mapping.get('mesh_renderer_audit', []) if 'GeoRock' in (r.get('components') or {})}
    return owned


def runtime_owned(components, load=None):
    # These classes own destruction, persistence or hazard state. Their visuals
    # must come from the matching runtime actor rather than static room art.
    if any(k.startswith('NPC') or k in {
        'HealthManager', 'DialogueBox', 'ShopMenuStock', 'DamageHero',
        'EnemyDeathEffects', 'JellyEgg', 'GeoRock', 'Breakable',
        'PersistentBoolItem', 'PersistentIntItem',
    } for k in components):
        return True
    for ref in components.get('PlayMakerFSM', ()):
        if load is None:
            raise ValueError('FSM ownership requires source data')
        fsm = load(ref).get('m_Structure', {}).get('fsm', {})
        # These FSMs own NPC lifecycle or runtime mesh visibility, which the
        # static artwork activation compiler cannot preserve.
        if fsm.get('name', '').casefold() in {
                'npc_control', 'conversation control', 'mantis gate'}:
            return True
        actions = {action.rsplit('.', 1)[-1]
                   for state in fsm.get('states', ())
                   for action in state.get('actionData', {}).get('actionNames', ())}
        if actions & {'DestroySelf', 'SetMeshRenderer'}:
            return True
    return False



def merge(mapping, source):
    path = source / 'tk2d/manifest.json'
    if not path.is_file():
        return []
    supplement = json.loads(path.read_text())
    anchor = hashlib.sha256((source / 'room-visuals-map.json').read_bytes()).hexdigest()
    if (supplement['build'], supplement['scene'], supplement['room_manifest_sha256']) != (
            mapping['build'], mapping['scene'], anchor):
        raise ValueError('Changed tk2d room anchors')
    def load(ref):
        return json.loads((source / ref).read_bytes())
    from scene_levers import controllers
    declared = {(a['owner'],a['gate']) for a in supplement.get('levers', [])}
    pairs = [p for p in controllers(mapping, load) if (p['lever']['go'],p['gate']['go']) in declared]
    if len(pairs) != len(declared):
        raise ValueError('Changed source lever controller')
    controlled = {p[k]['go'] for p in pairs for k in ('lever','gate')} | fsm_gates(mapping)
    # Enemies the room's own FSMs run (tools/export_room_fsm_actor_art.py): their hierarchy is FSM art, not native.
    actors = set(supplement.get('fsm_actors', []))
    lifecycle = {entry['owner'] for entry in supplement.get('lifecycle_animators', ())}
    from room_fsm_scenes import ROOM_FSM_SCENES
    recovered = set(supplement.get('recovered_owners', ()))
    persistent_visuals = {owner for owner, components in supplement.get('owner_components', {}).items()
                          if 'PersistentBoolItem' in components}
    rows = [row for row in supplement['inventory']
            if row['go'] not in recovered or mapping['scene'] in ROOM_FSM_SCENES or
            any(owner in persistent_visuals for owner in row['owners'])]
    for row in rows:
        if row['go'] in lifecycle:
            row['_include_inactive'] = True
        if actors & set(row['owners']) or row['go'] in lifecycle:
            row['_fsm_actor'] = True
            continue
        hierarchy = [supplement['owner_components'].get(owner, {})
                     for owner in row['owners'] if owner not in controlled]
        if (row['go'] not in controlled and runtime_owned(row['components'], load)) or any(runtime_owned(c, load) for c in hierarchy):
            raise ValueError('Runtime-owned tk2d mesh; re-extract the supplement: ' + row['_tk2d_mesh'])
    for name, sha in supplement['source_sha256'].items():
        if Path(name).is_absolute() or '..' in Path(name).parts:
            raise ValueError('Invalid tk2d dependency path')
        mapping['source_sha256']['tk2d/' + name] = sha
    mapping['inventory'].extend(rows)
    mapping['sprites'].update(supplement['sprites'])
    mapping.setdefault('owner_components', {}).update(supplement['owner_components'])
    return rows


def decode(atlas, sprite):
    from convert_hero import decode_sprite
    return decode_sprite(atlas, sprite['_tk2d_definition'])
