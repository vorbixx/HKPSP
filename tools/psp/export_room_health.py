"""Room HealthManager table (HRH2): hp, Godhome scale fields and invincibility of room objects.

Layout, little endian: 'HRH2', u32 n, then n records of u32 owner, i32 hp, i32 level1, i32 level2, i32 level3, u8 invincible, u8 flags (1: hasSpecialDeath,
HealthManager.Die then sends ZERO HP and takes a NonFatalHit instead of dying: False Knight; 2–4: hit flash; 8: ignoreAcid),
u8 pad[2]; then optionally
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


def _vis(scene):
    """The visuals folder of a room export, or an additive level's flat export itself (tools/psp/additive_levels.py)."""
    scene = Path(scene)
    return scene / 'visuals' if (scene / 'visuals').is_dir() else scene


def _joined(scene):
    """[(level folder, base, end)] of the additive levels joined into this room's tables."""
    import additive_levels
    vis = Path(scene) / 'visuals'
    if not vis.is_dir():
        return []
    return [(f, b, additive_levels.end(f, b)) for _l, f, b in additive_levels.levels(vis)]


def _move(link, base):
    return (link & KILLED_LINK) | ((link & ~KILLED_LINK) + base)


def journal_key(value):
    result = 2166136261
    for char in value.encode('utf-8'):
        result = ((result ^ char) * 16777619) & 0xffffffff
    return result


HIT_PREFABS = {
    'InfectedEnemyEffects': ('hitFlashOrangePrefab', 'hitPuffPrefab'),
    'EnemyHitEffectsArmoured': ('dustHit',),
    'EnemyHitEffectsBlackKnight': ('hitFlashOrange', 'hitPuffLarge'),
    'EnemyHitEffectsGhost': ('ghostHitPt', 'slashEffectGhost1', 'slashEffectGhost2'),
    'EnemyHitEffectsShade': ('hitFlashBlack', 'hitShade', 'slashEffectGhostDark1', 'slashEffectGhostDark2',
                             'slashEffectShade'),
    'EnemyHitEffectsUninfected': ('uninfectedHitPt', 'slashEffectGhost1', 'slashEffectGhost2'),
}


def hit_prefab_refs(assets, level, owners=None):
    return component_prefab_refs(assets, level, HIT_PREFABS, owners)


def component_prefab_refs(assets, level, fields_by_script, owners=None, details=False):
    source = assets.file(level)
    scripts = {}
    readers = source.objects.values() if owners is None else (
        source.objects.get(entry['component']['m_PathID'])
        for owner in owners for entry in source.objects[owner].read_typetree()['m_Component'])
    for reader in readers:
        if reader is None or reader.type.name != 'MonoBehaviour':
            continue
        header = reader.parse_monobehaviour_head()
        script = header.m_Script
        key = (script.m_FileID, script.m_PathID)
        if key not in scripts:
            scripts[key] = assets.script_class(source, {'m_Script': dict(zip(('m_FileID', 'm_PathID'), key))})
        fields = fields_by_script.get(scripts[key])
        if not fields or not header.m_Enabled:
            continue
        data = reader.read_typetree()
        for field in fields:
            ref = data.get(field) or {}
            if ref.get('m_PathID'):
                file_id = ref['m_FileID']
                asset = source.externals[file_id - 1].path.split('/')[-1] if file_id else level
                yield (asset, ref['m_PathID'], data) if details else (asset, ref['m_PathID'])


_JOURNAL_DEFAULTS = None


def journal_effects(level, owners):
    from export_room_prefabs import Assets, CORPSE_SCRIPTS
    global _JOURNAL_DEFAULTS
    assets = Assets()
    if _JOURNAL_DEFAULTS is None:
        # The game's own PlayerData defaults (resources.assets, component 24542): kills<Name> counts down from here.
        _JOURNAL_DEFAULTS = assets.file('resources.assets').objects[24542].read_typetree()['pd']
    source = assets.file(level)
    rows = {}
    for global_owner, local_owner in owners:
        obj = source.objects.get(local_owner)
        if not obj:
            continue
        for entry in obj.read_typetree().get('m_Component', []):
            reader = source.objects.get(entry.get('component', {}).get('m_PathID'))
            if reader is None or reader.type.name != 'MonoBehaviour':
                continue
            data = reader.read_typetree()
            if assets.script_class(source, data) not in CORPSE_SCRIPTS:
                continue
            name = str(data.get('playerDataName') or '').strip()
            if not name or global_owner in rows:
                continue
            rows[global_owner] = (journal_key('killed' + name), journal_key('kills' + name),
                                  journal_key('newData' + name), int(_JOURNAL_DEFAULTS.get('kills' + name, 0)))
    return sorted((owner, *keys) for owner, keys in rows.items())

def infected_effects(level, owners):
    if not owners:
        return []
    from export_room_prefabs import Assets
    assets = Assets()
    source = assets.file(level)
    rows = []
    scripts = {}
    for local, owner in owners:
        obj = source.objects.get(local)
        if not obj or obj.type.name != 'GameObject':
            continue
        for component in obj.read_typetree()['m_Component']:
            reader = source.objects.get(component['component']['m_PathID'])
            if not reader or reader.type.name != 'MonoBehaviour':
                continue
            data = reader.read_typetree()
            ref = data.get('m_Script', {})
            key = (ref.get('m_FileID'), ref.get('m_PathID'))
            if key not in scripts:
                scripts[key] = assets.script_class(source, data)
            kind = scripts[key]
            if kind not in HIT_PREFABS or not data.get('m_Enabled', True):
                continue
            origin = data['effectOrigin']
            infected = kind == 'InfectedEnemyEffects'
            armoured = kind == 'EnemyHitEffectsArmoured'
            shade = kind == 'EnemyHitEffectsShade'
            ghost = kind == 'EnemyHitEffectsGhost'
            uninfected = kind == 'EnemyHitEffectsUninfected'
            def sound(field):
                audio = data[field]
                clip = audio['Clip']
                file_id = clip['m_FileID']
                asset = source.externals[file_id - 1].path.split('/')[-1] if file_id else level
                return (asset.encode('ascii'), int(clip['m_PathID']), float(audio['PitchMin']),
                        float(audio['PitchMax']), float(audio['Volume']))
            audio = sound('impactAudio' if infected else 'hollowShadeStartled' if shade else 'enemyDamage')
            player = data['audioSourcePrefab' if infected else 'audioPlayerPrefab']
            player_file_id = player['m_FileID']
            player_file = assets.file(source.externals[player_file_id - 1].path.split('/')[-1]) if player_file_id else source
            voice = player_file.objects.get(player['m_PathID'])
            flags = int(not infected or bool(data['noBlood']))
            flags |= 4 if armoured else 16 if shade else 32 if ghost else 64 if uninfected else 8 if not infected else 0
            if uninfected and not data.get('sendDamageFlashEvent', True):
                flags |= 128
            if voice and player_file.name == 'resources.assets' and voice.read_typetree().get('m_GameObject', {}).get('m_PathID') == 4126:
                flags |= 2
            prefabs = []
            for name in HIT_PREFABS[kind]:
                pointer = data[name]
                file_id = pointer['m_FileID']
                prefab_asset = source.externals[file_id - 1].path.split('/')[-1] if file_id else level
                prefabs.extend((prefab_asset.encode('ascii'), int(pointer['m_PathID'])))
            if armoured:
                target = data['armourHit']
                target_id = target['m_PathID']
                prefabs[:0] = [b'', int(target_id + owner - local) if target_id and not target['m_FileID'] else 0]
            if ghost or uninfected:
                prefabs[:0] = [b'', 0]
            prefabs += [b'', 0] * (5 - len(prefabs) // 2)
            extra_audio = sound('heroDamage') if shade else (b'', 0, 1, 1, 1)
            rows.append((owner, float(origin['x']), float(origin['y']), flags, *audio, *prefabs, *extra_audio))
            break
    return rows


def pack_infected_effects(rows):
    return (b'HRI2' + struct.pack('<I', len(rows)) +
            b''.join(struct.pack('<IffI32sIfff' + '32sI' * 5 + '32sIfff', *row) for row in sorted(rows))) if rows else b''


def health(scene, owners):
    """[(owner, hp, invincible)] for every owner in `owners` that carries a HealthManager."""
    joined = _joined(scene)
    if joined:
        rows = _health(scene, {o for o in owners if not any(b <= o < e for _f, b, e in joined)})
        for f, b, e in joined:
            local = {o - b for o in owners if b <= o < e}
            source_health = (_health_rows(_vis(f), ((ident(item['go']), item)
                             for item in _visual_items(_vis(f)) if ident(item['go']) in local))
                            if Path(f).resolve() == Path(scene).resolve() else _health(f, local))
            rows += [(o + b, hp, inv, l1, l2, l3) for o, hp, inv, l1, l2, l3 in source_health]
        return sorted(rows)
    return _health(scene, owners)


def _health(scene, owners):
    vis = _vis(scene)
    manifest = vis / 'room-visuals-map.json'
    if not manifest.is_file():
        manifest = vis / 'terrain-map.json'
    m = json.loads(manifest.read_text(encoding='utf-8'))
    items = [(ident(item['go']), item) for item in m['inventory'] + m.get('mesh_renderer_audit', [])
             if ident(item['go']) in owners]
    return _health_rows(vis, items + _unlisted_health(vis, owners - {go for go, _item in items}))


def _unlisted_health(vis, owners):
    """Inventory items for owners with a HealthManager that no renderer or collider entry lists: the first Mantis Lord
    of level180 has its colliders on children only, so it had no health row and died of one hit."""
    found = {}
    for path in vis.glob('level*-*.json'):
        level, _, number = path.stem.rpartition('-')
        if not number.isdigit() or int(number) not in owners:
            continue
        data = json.loads(path.read_text(encoding='utf-8'))
        for entry in (data.get('m_Components') or []) if isinstance(data, dict) else []:
            component = vis / f"{level}-{(entry.get('m_Component') or {}).get('m_PathID')}.json"
            if component.is_file() and b'"hpScale"' in component.read_bytes():
                found[int(number)] = level
                break
    if not found:
        return []
    from export_room_prefabs import Assets
    assets = Assets()
    items = []
    for go, level in sorted(found.items()):
        source = assets.file(level)
        components = {}
        for entry in source.objects[go].read_typetree()['m_Component']:
            path_id = entry['component']['m_PathID']
            reader = source.objects.get(path_id)
            if reader is None or reader.type.name != 'MonoBehaviour':
                continue
            script = reader.parse_monobehaviour_head().m_Script
            name = assets.script_class(source, {'m_Script': dict(m_FileID=script.m_FileID, m_PathID=script.m_PathID)})
            components.setdefault(name, []).append(f'{level}-{path_id}.json')
        items.append((go, dict(go=f'{level}-{go}.json', components=components)))
    return items


def pooled_health(scene, objects):
    """Export each pooled copy's serialized health under its own room owner."""
    from component_fields import prefab_folder
    folder = prefab_folder(_vis(scene))
    manifest = folder / 'manifest.json'
    if not manifest.is_file():
        return []
    entries = json.loads(manifest.read_text(encoding='utf-8'))
    items = {(key.rsplit(':', 1)[0], ident(item['go'])): item
             for key, entry in entries.items() for item in entry['tree']}
    return _health_rows(folder, ((obj['owner'], items[obj['source']]) for obj in objects
                                if obj.get('source') in items))


def _health_rows(vis, items):
    out = {}
    for go, item in items:
        if go in out:
            continue
        components = item.get('components') or {}
        if isinstance(components, list):
            merged = {}
            for component in components:
                if isinstance(component, dict):
                    for key, refs in component.items():
                        merged.setdefault(key, []).extend(refs if isinstance(refs, list) else [refs])
            components = merged
        if not isinstance(components, dict):
            continue
        for ref in components.get('HealthManager') or []:
            p = vis / ref
            if not p.is_file():
                continue
            d = json.loads(p.read_text(encoding='utf-8'))
            component_owner = (d.get('m_GameObject') or {}).get('m_PathID')
            if component_owner and component_owner != ident(item['go']):
                continue
            s = d.get('m_Structure', d)
            # The hit-effect receiver's SpriteFlash (decompiled RecieveHitEffect): flags bits 1-2.
            comps = components
            flash = 0
            if comps.get('SpriteFlash'):
                flash = (1 if comps.get('EnemyHitEffectsArmoured') else
                         2 if comps.get('InfectedEnemyEffects') or comps.get('EnemyHitEffectsBlackKnight') else
                         3 if comps.get('EnemyHitEffectsUninfected') or comps.get('EnemyHitEffectsGhost') else 0)
            scale = s.get('hpScale') or {}
            out[go] = (go, int(s.get('hp', 0)), int(bool(s.get('invincible', False))) | (256 if s.get('hasSpecialDeath') else 0)
                       | (flash << 9) | (2048 if s.get('ignoreAcid') else 0),
                       int(scale.get('level1', 0)), int(scale.get('level2', 0)), int(scale.get('level3', 0)))
            break
    return [out[k] for k in sorted(out)]


def battle_links(scene, fsms=()):
    """[(enemy, battle scene object)] for every HealthManager in the room with a serialized battleScene; and
    [(enemy, target | KILLED_LINK)] for a serialized sendKilledToObject / sendKilledToName (Ruins1_09 Mage ->
    'Battle Scene'), which HealthManager.Die sends KILLED to. Names resolve over the visuals map and the FSM owners."""
    joined = _joined(scene)
    if joined:
        out = set(_battle_links(scene, [r for r in fsms if not any(b <= r[0] < e for _f, b, e in joined)]))
        for f, b, e in joined:
            own = [(r[0] - b,) + tuple(r[1:]) for r in fsms if b <= r[0] < e]
            out.update((g + b, _move(t, b)) for g, t in _battle_links(f, own))
        return sorted(out)
    return _battle_links(scene, fsms)


def _battle_links(scene, fsms=()):
    vis = _vis(scene)
    manifest = vis / 'room-visuals-map.json'
    if not manifest.is_file():
        manifest = vis / 'terrain-map.json'
    m = json.loads(manifest.read_text(encoding='utf-8'))
    names = {}
    for item in m['inventory'] + m.get('mesh_renderer_audit', []):
        if item.get('name') and item['name'] not in names:
            names[item['name']] = ident(item['go'])
    for row in fsms:
        if row[1] and row[1] not in names:
            names[row[1]] = row[0]
    out = set()  # HealthManager.Die serves both fields; the Enraged Guardian (Mines_32 157) has both set
    for item in m['inventory'] + m.get('mesh_renderer_audit', []):
        go = ident(item['go'])
        components = item.get('components') or {}
        if isinstance(components, list):
            merged = {}
            for component in components:
                if isinstance(component, dict):
                    for key, refs in component.items():
                        merged.setdefault(key, []).extend(refs if isinstance(refs, list) else [refs])
            components = merged
        if not isinstance(components, dict):
            continue
        for ref in components.get('HealthManager') or []:
            p = vis / ref
            if not p.is_file():
                continue
            d = json.loads(p.read_text(encoding='utf-8'))
            component_owner = (d.get('m_GameObject') or {}).get('m_PathID')
            if component_owner and component_owner != go:
                continue
            st = d.get('m_Structure', d)
            b = st.get('battleScene') or {}
            k = st.get('sendKilledToObject') or {}
            kn = st.get('sendKilledToName')
            if b.get('m_FileID', 1) == 0 and b.get('m_PathID'):
                out.add((go, int(b['m_PathID'])))
            if k.get('m_FileID', 1) == 0 and k.get('m_PathID'):
                out.add((go, int(k['m_PathID']) | KILLED_LINK))
            elif isinstance(kn, str) and kn and names.get(kn):
                out.add((go, names[kn] | KILLED_LINK))
    return sorted(out)


KILLED_LINK = 0x80000000  # HRB1 battle scene id flag: send KILLED to it instead of counting Battle Enemies


def fsm_battle_links(scene, fsms):
    """[(enemy, battle scene)] an arena's own FSM sets at Init: FindGameObject <name> into a variable, then
    SetBattleScene with that variable as target and the owner (GetOwner / Self) as battleScene (Fungus1_32 Moss Knight B).
    The enemy often runs natively and is not in the room object table, so FindGameObject finds nothing at run time;
    the scene object of that name is resolved here instead."""
    vis = _vis(scene)
    manifest = vis / 'room-visuals-map.json'
    if not manifest.is_file():
        manifest = vis / 'terrain-map.json'
    m = json.loads(manifest.read_text(encoding='utf-8'))
    names = {}
    for item in m['inventory'] + m.get('mesh_renderer_audit', []):
        n = item.get('name')
        if n and n not in names:
            names[n] = ident(item['go'])
    # Objects of joined additive levels, after the room's own (FindGameObject returns the first of a name) [H].
    for f, b, _e in _joined(scene):
        manifest = f / 'room-visuals-map.json'
        if not manifest.is_file():
            manifest = f / 'terrain-map.json'
        lm = json.loads(manifest.read_text(encoding='utf-8'))
        for item in lm['inventory'] + lm.get('mesh_renderer_audit', []):
            n = item.get('name')
            if n and n not in names:
                names[n] = ident(item['go']) + b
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


def boss_scene(scene):
    vis = _vis(scene)
    controller = None
    for path in vis.glob('level*-*.json'):
        raw = path.read_bytes()
        if b'"bossesDeadWaitTime"' not in raw or b'"heroSpawn"' not in raw:
            continue
        fields = json.loads(raw).get('m_Structure') or {}
        if not {'bosses', 'bossesDeadWaitTime', 'heroSpawn', 'endTransitionEvent'} <= fields.keys():
            continue
        if controller is not None:
            raise ValueError(f'{scene}: multiple BossSceneControllers')
        owners = []
        level = path.name.rsplit('-', 1)[0]
        for ref in fields['bosses'] or []:
            if not ref['m_PathID']:
                continue
            if ref['m_FileID']:
                raise ValueError(f'{path}: non-local boss HealthManager {ref}')
            health = json.loads((vis / f"{level}-{ref['m_PathID']}.json").read_bytes())
            owners.append(health['m_GameObject']['m_PathID'])
        controller = (fields['bossesDeadWaitTime'], sorted(set(owners)))
    return controller


def pack(rows, links=(), corpses=(), controller=None):
    data = bytearray(b'HRH2' + struct.pack('<I', len(rows)))
    for owner, hp, inv, level1, level2, level3 in rows:
        data += struct.pack('<IiiiiBB2x', owner, hp, level1, level2, level3, inv & 1, inv >> 8)
    if links:
        data += b'HRB1' + struct.pack('<I', len(links))
        for enemy, battle in links:
            data += struct.pack('<II', enemy, battle)
    if corpses:
        data += b'HRC1' + struct.pack('<I', len(corpses))
        for corpse in sorted(corpses):
            data += struct.pack('<IIIfff', *corpse)
    if controller is not None:
        wait, owners = controller
        data += b'HBG1' + struct.pack(f'<If{len(owners)}I', len(owners), wait, *owners)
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
    args.out.write_bytes(pack(rows, battle_links(args.scene), controller=boss_scene(args.scene)))
    print(f'{args.out}: {len(rows)} HealthManagers {[row[:2] for row in rows][:8]}')


if __name__ == '__main__':
    main()
