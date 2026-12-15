"""Supplement saved room artwork with hash-anchored, non-actor tk2d meshes.

Run under validation-lock.ps1 -Exclusive. Source assets remain private. Runtime
activation, collision, animation clocks and progression are not changed here.
"""
import argparse
import copy
import hashlib
import json
from pathlib import Path

from assetripper_client import Client, ROOT
from extract_crawler import Export, write_asset


from room_tk2d_artwork import fsm_gates, runtime_owned
from scene_levers import controllers
from psp.export_room_components import animator_owner


def owned_fsm_clips(parts, read, owner):
    from psp.export_gate_fsms import decode_fsm
    clips = set()
    for ref in parts.get('PlayMakerFSM', ()):
        component = read(ref)
        fsm = component.get('m_Structure', {}).get('fsm')
        if not component.get('m_Enabled', 1) or not fsm or not fsm.get('states'):
            continue
        decoded = decode_fsm(fsm, owner)
        strings = {var['value'] for var in decoded['variables'].values()
                   if isinstance(var.get('value'), str) and var['value']}
        for state in decoded['states']:
            for action in state['actions']:
                if not action.get('enabled', True) or not action['type'].startswith('Tk2dPlay'):
                    continue
                target = action['params'].get('gameObject') or {}
                if not (target.get('owner') or target.get('var') == 'Self'):
                    continue
                clip = action['params'].get('clipName')
                if isinstance(clip, str) and clip:
                    clips.add(clip)
                elif isinstance(clip, dict) and 'var' in clip:
                    clips.update(strings)
    return clips


def lifecycle_animators(mapping, read, platform_clips=None):
    result = {touch['tk2d_owner'] for touch in mapping.get('touch_shakes', ()) if 'tk2d_owner' in touch}
    result.update(drop_platform_clips(mapping, read) if platform_clips is None else platform_clips)
    for row in mapping.get('mesh_renderer_audit', ()):
        parts = row['components']
        if parts.get('BigCentipede') or parts.get('BigCentipedeSection'):
            result.add(row['go'])
        for ref in parts.get('DeactivateAfter2dtkAnimation', ()):
            component = read(ref)
            if not component.get('m_Enabled', 1):
                continue
            level = row['go'].rsplit('-', 1)[0]
            owner = animator_owner(component, lambda pid: read(f'{level}-{pid}.json'))
            if owner:
                result.add(f'{level}-{owner}.json')
            elif parts.get('tk2dSpriteAnimator'):
                result.add(row['go'])
    return result


def drop_platform_clips(mapping, read):
    result = {}
    for row in mapping.get('mesh_renderer_audit', ()):
        level = row['go'].rsplit('-', 1)[0]
        for ref in row['components'].get('DropPlatform', ()):
            component = read(ref)
            if not component.get('m_Enabled', 1):
                continue
            owner = animator_owner(component, lambda path: read(f'{level}-{path}.json'))
            if owner:
                data = component.get('m_Structure', component)
                result.setdefault(f'{level}-{owner}.json', set()).update(
                    data[field] for field in ('idleAnim', 'dropAnim', 'raiseAnim') if data.get(field))
    return result


def platform_animation_clips(mapping, read, source):
    result = drop_platform_clips(mapping, read)
    terrain = source.parent / 'terrain'
    inventory = terrain / 'terrain-map.json'
    if not inventory.is_file():
        return result
    def read_component(key):
        path = terrain / key
        return read(key) or (json.loads(path.read_bytes()) if path.is_file() else {})
    for row in json.loads(inventory.read_bytes())['inventory']:
        level = row['go'].rsplit('-', 1)[0]
        for group in row.get('components', ()):
            for ref in (group or {}).get('BridgeLever', ()):
                component = read_component(ref)
                if not component.get('m_Enabled', 1):
                    continue
                data = component.get('m_Structure', component)
                result.setdefault(row['go'], set()).update(('Lever Hit', 'Lever Activated'))
                def link(pointer):
                    return read_component(f"{level}-{pointer['m_PathID']}.json")
                for pointer in data['sections']:
                    section = link(pointer)['m_Structure']
                    for field, clips in (('sectionAnim', ('Bridge Rise', 'Bridge Activated')),
                                         ('fenceAnim', ('Fence Rise', 'Fence Activated'))):
                        owner = link(section[field])['m_GameObject']['m_PathID']
                        result.setdefault(f'{level}-{owner}.json', set()).update(clips)
            for ref in (group or {}).get('FlipPlatform', ()):
                component = read_component(ref)
                if not component.get('m_Enabled', 1):
                    continue
                owner = animator_owner(component, lambda path: read_component(f'{level}-{path}.json'))
                if owner:
                    result.setdefault(f'{level}-{owner}.json', set()).update((
                        'Idle Up', 'Glimmer Up', 'Shake Up', 'Flip Down 1', 'Flip Down 2',
                        'Idle Down', 'Flip Up 1', 'Flip Up 1N', 'Flip Up 2'))
    return result


def extract(client, source, *, only_owners=None, fsm_actors=(), auto_animators=(), animation_clips=None, out=None):
    """fsm_actors: GameObject keys of enemies the room's own FSMs run (Fungus2_04 Shroom Turrets): their hierarchy is
    exported like any tk2d mesh instead of being rejected as runtime-owned, so the room FSM runtime can draw them.
    out: write the supplement there instead of <source>/tk2d (a comparison run)."""
    source = source.resolve()
    if not any(source.is_relative_to(root.resolve()) for root in
               (ROOT / '_private/research', ROOT / '_private/minimum-obstacles',
                ROOT / '_private/minimum-world-quests')):
        raise ValueError('Expected a saved private scene visual export')
    raw = (source / 'room-visuals-map.json').read_bytes()
    mapping = json.loads(raw)
    output = Path(out) if out else source / 'tk2d'
    output.mkdir(parents=True, exist_ok=True)
    recovered, recovered_owners = {}, set()
    if fsm_actors and hasattr(client, 'mesh_rows'):
        known = {row['go'] for row in mapping.get('mesh_renderer_audit', ())}
        rows, recovered = client.mesh_rows(set(fsm_actors) - known, output)
        mapping.setdefault('mesh_renderer_audit', []).extend(rows)
        recovered_owners.update(row['go'] for row in rows)

    def read(name):
        path = source / name
        if not path.is_file() and name in recovered:
            path = output / name
        return json.loads(path.read_bytes()) if path.is_file() else {}

    pairs = controllers(mapping, read)
    controlled = {p[k]['go'] for p in pairs for k in ('lever','gate')} | fsm_gates(mapping)
    actors = set(fsm_actors)
    platform_clips = platform_animation_clips(mapping, read, source)
    lifecycle = lifecycle_animators(mapping, read, platform_clips)
    if only_owners is not None:
        only_owners = set(only_owners) | lifecycle
    rows = [r for r in mapping.get('mesh_renderer_audit', [])
            if 'tk2dSprite' in r['components'] and
            (only_owners is None or r['go'] in only_owners)]
    previous = json.loads((output / 'manifest.json').read_bytes()) if only_owners and (output / 'manifest.json').is_file() else None
    # AssetRipper's server, or tools/psp/unity_tk2d_source.py reading the original assets with UnityPy (--unitypy).
    export = client.export(output) if hasattr(client, 'export') else Export(client, output)
    export.hashes.update(recovered)
    entries, sprites, owners, rejected, animators = [], {}, {}, [], []
    fsm_animators = []

    def save(name, data):
        raw = json.dumps(data, indent=2).encode()
        write_asset(output / name, raw)
        export.hashes[name] = hashlib.sha256(raw).hexdigest()
        return 'tk2d/' + name

    def local(key):
        if key in mapping['source_sha256']:
            expected = mapping['source_sha256'][key]
            if key in export.hashes and export.hashes[key] != expected:
                raise ValueError('Changed tk2d source anchor: ' + key)
            return key
        return 'tk2d/' + key

    collections = {}
    for row in rows:
        name = row['go'].rsplit('-', 1)[0]
        if name not in collections:
            hits = [r for r in client.search(row['name'])
                    if r['collection'] == name and r['type'] == 'GameObject']
            if not hits:
                raise ValueError('Load original scene collection: ' + name)
            collections[name] = hits[0]['path']['C']
        collection = collections[name]
        parts = row['components']
        renderer = read(row['renderer'])
        tk = read(parts['tk2dSprite'][0])['m_Structure']
        chain, owner_chain, actor = [], [], False
        row_owners = {}
        transform_key = parts['Transform'][0]
        tc = collection
        active = bool(renderer['m_Enabled'])
        while True:
            transform, key = export.fetch(tc, int(Path(transform_key).stem.rsplit('-', 1)[1]))
            chain.append(local(key))
            go, go_key, gc = export.resolve(tc, transform['m_GameObject'])
            owner_chain.append(local(go_key))
            components = export.components(gc, transform['m_GameObject']['m_PathID'])
            row_owners[local(go_key)] = {k: [local(v) for v in values] for k, values in components.items()}
            if go_key not in controlled:
                actor |= runtime_owned(components, lambda ref: json.loads((output / ref).read_bytes()))
            active &= bool(go['m_IsActive'])
            if not transform['m_Father']['m_PathID']:
                break
            _, transform_key, tc = export.resolve(tc, transform['m_Father'])
            if local(transform_key) in chain:
                raise ValueError('Cyclic tk2d transform')
        # Under an enemy the room's FSMs run, the whole hierarchy (body, child effects) is the FSM runtime's to draw.
        if actors & set(owner_chain) or row['go'] in lifecycle:
            actor = False
        if actor:
            rejected.append(dict(renderer=row['renderer'], reason='Actor/runtime-owned hierarchy'))
            continue
        collection_data, collection_key, cc = export.resolve(collection, tk['collection'])
        data = collection_data['m_Structure']
        sprite_id = tk['_spriteId']
        definition = copy.deepcopy(data['spriteDefinitions'][sprite_id])
        if not definition['positions'] or not definition['uvs']:
            rejected.append(dict(renderer=row['renderer'], reason='Empty source sprite definition'))
            continue
        if definition['complexGeometry'] or len(definition['positions']) != 4:
            raise ValueError('Unsupported tk2d room mesh: ' + definition['name'])
        material_id = definition['materialId']
        texture, texture_key, texture_collection = export.resolve(cc, data['textures'][material_id])
        png = texture_key.removesuffix('.json') + '.png'
        if png not in export.hashes:
            image = client.request('/Assets/Image', Path=json.dumps(
                {'C': texture_collection, 'D': data['textures'][material_id]['m_PathID']}), Extension='png')
            write_asset(output / png, image)
            export.hashes[png] = hashlib.sha256(image).hexdigest()
        definition['materialId'] = 0  # The selected source texture is now explicit.
        sprite_name = collection_key.removesuffix('.json') + '-sprite-' + str(sprite_id) + '.json'
        sprite = save(sprite_name, {'_tk2d_definition': definition, 'm_PixelsToUnits': 1})
        sprites[sprite] = 'tk2d/' + png
        materials = []
        for ref in renderer['m_Materials']:
            if ref['m_PathID']:
                _, key, _ = export.resolve(collection, ref)
                materials.append(local(key))
        normalized = copy.deepcopy(renderer)
        normalized.update(m_Color={'m_' + c.upper(): tk['_color'][c] for c in 'rgba'},
                          m_FlipX=False, m_FlipY=False)
        normalized_key = save(row['renderer'].removesuffix('.json') + '-sprite-renderer.json', normalized)
        scale_key = save(row['renderer'].removesuffix('.json') + '-sprite-scale.json', dict(
            m_LocalPosition=dict(m_X=0, m_Y=0, m_Z=0),
            m_LocalRotation=dict(m_X=0, m_Y=0, m_Z=0, m_W=1),
            m_LocalScale={'m_' + c.upper(): tk['_scale'][c] for c in 'xyz'}))
        owners.update(row_owners)
        entries.append(dict(renderer=normalized_key, go=row['go'], active=active,
                            chain=[scale_key] + chain, owners=owner_chain, sprite=sprite,
                            materials=materials, components=row_owners[owner_chain[0]], _tk2d_mesh=row['renderer']))
        recovered_actor = row['go'] in recovered_owners or row['go'] in auto_animators
        clips = (owned_fsm_clips(parts, read, row['go'])
                 if row['go'] in actors and not recovered_actor and parts.get('tk2dSpriteAnimator') else set())
        if (recovered_actor or clips) and parts.get('tk2dSpriteAnimator'):
            animator = read(parts['tk2dSpriteAnimator'][0])['m_Structure']
            _, library, _ = export.resolve(collection, animator['library'])
            fsm_animators.append(dict(owner=row['go'], library='tk2d/' + library,
                                      default_clip=animator['defaultClipId'],
                                      play_automatically=bool(animator['playAutomatically'])))
            if clips:
                fsm_animators[-1]['clips'] = sorted(clips)
        if row['go'] in lifecycle and parts.get('tk2dSpriteAnimator'):
            animator = read(parts['tk2dSpriteAnimator'][0])['m_Structure']
            _, library, _ = export.resolve(collection, animator['library'])
            animators.append(dict(owner=row['go'], library='tk2d/' + library, clips=sorted(platform_clips.get(row['go'], ())),
                                  default_clip=animator['defaultClipId'], lifecycle=True,
                                  play_automatically=bool(animator['playAutomatically'])))
    bouncers = []
    for row in rows:
        if 'BounceShroom' not in row['components']:
            continue
        collection = collections[row['go'].rsplit('-',1)[0]]
        animator = json.loads((source / row['components']['tk2dSpriteAnimator'][0]).read_bytes())['m_Structure']
        _, library, _ = export.resolve(collection, animator['library'])
        script = json.loads((source / row['components']['BounceShroom'][0]).read_bytes())['m_Structure']
        bouncers.append(dict(owner=row['go'],library='tk2d/'+library,
                             idle=script['idleAnim'],bounce=script['bounceAnim']))
    levers = []
    for pair in pairs:
        gate = pair['gate']
        if only_owners is not None and gate['go'] not in only_owners and pair['lever']['go'] not in only_owners:
            continue
        collection = collections[gate['go'].rsplit('-',1)[0]]
        animator = json.loads((source / gate['components']['tk2dSpriteAnimator'][0]).read_bytes())['m_Structure']
        _, library, _ = export.resolve(collection, animator['library'])
        entry=dict(owner=pair['lever']['go'],gate=gate['go'],library='tk2d/' + library)
        if pair['pillar']:
            switch=pair['lever']
            animator=json.loads((source/switch['components']['tk2dSpriteAnimator'][0]).read_bytes())['m_Structure']
            _, switch_library, _=export.resolve(collection,animator['library'])
            entry.update(pillar=True,switch_library='tk2d/'+switch_library)
        levers.append(entry)
    manifest = dict(build=mapping['build'], scene=mapping['scene'],levers=levers,bouncers=bouncers,
                    room_manifest_sha256=hashlib.sha256(raw).hexdigest(),
                    inventory=entries, sprites=sprites, owner_components=owners,
                    source_sha256=export.hashes, rejected=rejected,
                    fsm_actors=sorted(actors | set((previous or {}).get('fsm_actors', []))),
                    limitations=['Serialized initial tk2d pose; runtime clip/state animation remains separate.'])
    if previous:
        manifest['inventory'] = [r for r in previous['inventory'] if r['go'] not in only_owners] + entries
        for field in ('sprites', 'owner_components', 'source_sha256'):
            manifest[field] = {**previous[field], **manifest[field]}
        manifest['levers'] = [r for r in previous.get('levers', []) if r['owner'] not in only_owners] + levers
        manifest['bouncers'] = [r for r in previous.get('bouncers', []) if r['owner'] not in only_owners] + bouncers
        for field in ('fsm_animators', 'fsm_sprites'):
            if field in previous:
                manifest[field] = previous[field]
        animators = [entry for entry in previous.get('lifecycle_animators', ())
                     if entry['owner'] not in only_owners] + animators
    recovered_owners.update(row['go'] for row in entries if row['go'] in auto_animators)
    if recovered_owners:
        manifest['recovered_owners'] = sorted(recovered_owners | set((previous or {}).get('recovered_owners', ())))
    if fsm_animators:
        prior = {row['owner']: row for row in manifest.get('fsm_animators', ())}
        for row in fsm_animators:
            if row['owner'] in (animation_clips or {}):
                row['clips'] = sorted(animation_clips[row['owner']] | set(prior.get(row['owner'], {}).get('clips', ())))
        refreshed = {row['owner'] for row in fsm_animators}
        manifest['fsm_animators'] = [row for row in manifest.get('fsm_animators', ())
                                     if row['owner'] not in refreshed] + fsm_animators
    if animators:
        manifest['lifecycle_animators'] = animators
    write_asset(output / 'manifest.json', json.dumps(manifest, indent=2).encode())
    print(json.dumps(dict(scene=mapping['scene'], tk2d_sprites=len(sprites),
                          tk2d_renderers=len(entries), rejected=len(rejected))), flush=True)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--source', type=Path, action='append', required=True)
    p.add_argument('--port', type=int, default=58291)
    p.add_argument('--unitypy', action='store_true', help='read the original assets with UnityPy, no AssetRipper server')
    p.add_argument('--out', type=Path, help='with one --source: write the supplement here instead of <source>/tk2d')
    a = p.parse_args()
    if a.unitypy:
        import sys
        sys.path.insert(0, str(ROOT / 'tools/psp'))
        from unity_tk2d_source import UnityClient
    for source in a.source:
        extract(UnityClient(source) if a.unitypy else Client(a.port), source, out=a.out)
