"""Additive scene levels that join a room's FSM and object tables (False Knight's level48 in Crossroads_10).

A room's tables index objects by their GameObject path id (owner). An additive level has its own path-id space, its own
externals list (FileID -> asset) and lives in visuals/<level>/ of the room export. Each exporter reads the additive level
on its own, with that level's externals, and shifts every scene owner and scene reference by the level's base:
one above the largest path id of the primary export, so the joined ids stay small (the runtime sizes per-owner vectors by
the largest owner) and never meet a primary id.

Legacy in-room levels retain their existing handling. Other boss overlays are joined from the matching
standalone source export produced by export_steam_route.py.
"""
import json
import re
from pathlib import Path

# scene -> additive level folders under visuals/ joined into the room tables.
ADDITIVE = {
    'Crossroads_10': ('level48',),
    'Fungus1_04': ('level133',),
    'Deepnest_East_Hornet': ('level325',),
    'Mines_18': ('level261',),
    'Fungus3_23': ('level209',),
    'Grimm_Main_Tent': ('level392',),
    'Ruins2_11': ('level126',),
    'RestingGrounds_02': ('level238',),
    'Cliffs_02': ('level232',),
    'Fungus3_40': ('level221',),
    'Fungus3_archive_02': ('level229',),
    'Ruins2_03': ('level115',),
    'Fungus2_15': ('level180',),
}
_ID = re.compile(r'-(\d+)\.json$')
_LEVEL = re.compile(r'level\d+$')
_RESEARCH = Path(__file__).resolve().parents[2] / '_private/research/crossroads-scenes'


def scene_of(visuals):
    """The scene a visuals folder (or its export root) belongs to, from the shared source map."""
    visuals = Path(visuals)
    root = visuals.parent if visuals.name == 'visuals' else visuals
    manifest = root / 'visuals/room-visuals-map.json'
    if manifest.is_file():
        scene = json.loads(manifest.read_text(encoding='utf-8')).get('scene')
        if scene:
            return scene[:-5] if scene.endswith('_boss') and scene[:-5] in ADDITIVE else scene
    import eastern_rooms
    for scene in ADDITIVE:
        src = eastern_rooms.scene_source(scene)
        if Path(src).name == root.name:
            return scene
    return root.name


def boss_folder(scene, root=_RESEARCH):
    return root / (scene + '_boss') / 'visuals'


def exported_boss(visuals, scene):
    return exported_variant(visuals, scene, '_boss')


def exported_variant(visuals, scene, suffix):
    visuals = Path(visuals)
    name = scene + suffix
    folders = [visuals.parent.parent / name / 'visuals', _RESEARCH / name / 'visuals']
    manifest = visuals / 'room-visuals-map.json'
    if manifest.is_file() and json.loads(manifest.read_text(encoding='utf-8')).get('scene') == name:
        folders.append(visuals)
    for folder in dict.fromkeys(folders):
        manifest = folder / 'room-visuals-map.json'
        if not manifest.is_file():
            terrain = folder.parent / 'terrain/terrain-map.json'
            if not terrain.is_file():
                continue
            record = json.loads(terrain.read_text(encoding='utf-8'))
            level = record.get('additive_level')
            if level is None:
                names = {path.name.split('-', 1)[0] for path in terrain.parent.glob('level*-*.json')}
                level = next(iter(names)) if len(names) == 1 else None
                if level is None and suffix == '_boss' and len(ADDITIVE.get(scene, ())) == 1:
                    level = ADDITIVE[scene][0]
            if level is not None:
                return level, terrain.parent
            continue
        record = json.loads(manifest.read_text(encoding='utf-8'))
        level = record.get('additive_level')
        if level is None:
            names = {path.split('-', 1)[0] for path in record.get('source_sha256', {})
                     if re.fullmatch(r'level\d+-\d+\.json', path)}
            if len(names) != 1 or record.get('scene') != name:
                continue
            level = names.pop()
        if record.get('scene') != name or not isinstance(level, str) or not _LEVEL.fullmatch(level):
            raise ValueError(f'Invalid additive scene receipt: {manifest}')
        return level, folder
    return None


def variant_name(folder):
    for filename in ('room-visuals-map.json', 'terrain-map.json'):
        receipt = folder / filename
        if receipt.is_file():
            return json.loads(receipt.read_text(encoding='utf-8')).get('scene', '')
    return ''


def variant_ranges(visuals, joined):
    names = {level: variant_name(folder) for level, folder, _ in joined}
    if any(name.endswith('_boss_defeated') for name in names.values()):
        scene = scene_of(visuals)
        boss = exported_boss(visuals, scene)
        if boss:
            names[boss[0]] = scene + '_boss'
    return {names[level]: [base, end(folder, base)] for level, folder, base in joined
            if names[level].endswith(('_boss', '_boss_defeated'))}


def has_fsms(folder, level):
    """Whether an additive level contains an authored FSM component for its level asset."""
    for path in Path(folder).glob(f'{level}-*.json'):
        try:
            data = json.loads(path.read_text(encoding='utf-8'))
        except (OSError, ValueError):
            continue
        structure = data.get('m_Structure') if isinstance(data, dict) else None
        fsm = structure.get('fsm') if isinstance(structure, dict) else None
        if isinstance(fsm, dict) and 'states' in fsm:
            return True
    return False


def levels(visuals):
    """[(level, folder, base)] of the additive levels joined for this visuals folder; [] for every other room."""
    visuals = Path(visuals)
    if visuals.name != 'visuals':
        visuals = visuals / 'visuals'
    scene = scene_of(visuals)
    entries = [(name, visuals / name) for name in ADDITIVE.get(scene, ())]
    boss = exported_boss(visuals, scene)
    if boss:
        entry_names = dict(entries)
        if boss[0] not in entry_names and not (visuals / boss[0]).is_dir():
            entries.append(boss)
        elif boss[0] in entry_names and entry_names[boss[0]].is_dir() \
                and not has_fsms(entry_names[boss[0]], boss[0]):
            entries = [(name, boss[1] if name == boss[0] else folder) for name, folder in entries]
        defeated = exported_variant(visuals, scene, '_boss_defeated')
        if defeated and defeated[0] not in dict(entries):
            entries.append(defeated)
    if not entries:
        return []
    base = primary_base(visuals)
    out = []
    for name, folder in entries:
        if not folder.is_dir():
            boss = exported_boss(visuals, scene)
            if not boss or boss[0] != name:
                raise FileNotFoundError(f'additive level {name} missing under {visuals}')
            folder = boss[1]
        out.append((name, folder, base))
        base = end(folder, base)
    return out


def max_path_id(folder):
    best = 0
    for p in Path(folder).glob('*-*.json'):
        m = _ID.search(p.name)
        if m:
            best = max(best, int(m.group(1)))
    return best


def primary_base(visuals):
    """One above the largest path id of the primary export (visuals/, terrain/, tk2d/ beside it)."""
    visuals = Path(visuals)
    folders = [visuals] + [visuals.parent / d for d in ('terrain', 'tk2d') if (visuals.parent / d).is_dir()]
    return max(max_path_id(d) for d in folders) + 1


def shift_unity(value, base):
    """A Unity JSON object with every same-file reference ({"m_FileID": 0, "m_PathID": n}, n != 0) moved by base."""
    if isinstance(value, dict):
        if 'm_PathID' in value and int(value.get('m_FileID') or 0) == 0 and value['m_PathID']:
            return dict(value, m_PathID=int(value['m_PathID']) + base)
        return {k: shift_unity(v, base) for k, v in value.items()}
    if isinstance(value, list):
        return [shift_unity(v, base) for v in value]
    return value


def shift_fsm(value, base):
    """A decoded FSM with its scene object references ({"go": n} with no asset and FileID 0) moved by base."""
    if isinstance(value, dict):
        if 'go' in value and 'asset' not in value and int(value.get('file') or 0) == 0 and isinstance(value['go'], int) \
                and value['go']:
            return dict(value, go=value['go'] + base)
        return {k: shift_fsm(v, base) for k, v in value.items()}
    if isinstance(value, list):
        return [shift_fsm(v, base) for v in value]
    return value


def end(folder, base):
    """One above the largest id the level takes once moved to base."""
    return base + max(max_path_id(folder), max_path_id(folder.parent / 'terrain') if folder.name == 'visuals' else 0) + 1


def shift_row(row, base):
    """An export_room_objects row of the level moved to base: its owner, parent, renderer and collider ids, and the
    further solid colliders of the object (HRX1)."""
    out = dict(row)
    for k in ('owner', 'parent', 'renderer', 'collider'):
        if out.get(k):
            out[k] = out[k] + base
    if out.get('extra'):
        out['extra'] = [c + base for c in out['extra']]
    if out.get('gameplay'):
        flags, animator, targets, *speeds = out['gameplay']
        out['gameplay'] = (flags, animator + base if animator else 0,
                           tuple(target + base for target in targets), *speeds)
    return out


def _collider_type(j):
    if 'm_Size' in j:
        return 'BoxCollider2D'
    if 'm_Radius' in j:
        return 'CircleCollider2D'
    pts = j.get('m_Points')
    return 'PolygonCollider2D' if isinstance(pts, dict) else 'EdgeCollider2D' if isinstance(pts, list) else None


def maps(folder, level):
    """(visuals map, terrain map) for an additive level's flat export. The visuals map is the export's own
    room-visuals-map.json; the terrain map lists every Collider2D the way the room exporter writes terrain-map.json
    (type, collider, go, transform chain, owners, per-owner components keyed by Unity type or script class name)."""
    folder = Path(folder)
    visual_map = folder / 'room-visuals-map.json'
    if visual_map.is_file():
        vis = json.loads(visual_map.read_text(encoding='utf-8'))
    else:
        vis = json.loads((folder / 'terrain-map.json').read_text(encoding='utf-8'))
        # A terrain-only additive export has collider inventory but no renderers. Keep its
        # metadata for lifecycle scans, but do not feed colliders into the visual inventory.
        vis = dict(vis, inventory=[], mesh_renderer_audit=[])
    terrain = folder.parent / 'terrain/terrain-map.json'
    if folder.name == 'visuals' and terrain.is_file():
        ground = json.loads(terrain.read_text(encoding='utf-8'))
        if ground.get('scene') != vis.get('scene'):
            raise ValueError(f'Additive terrain does not match {folder}')
        return vis, ground
    cache = {}

    def read(key):
        if key not in cache:
            p = folder / key
            cache[key] = json.loads(p.read_text(encoding='utf-8')) if p.is_file() else None
        return cache[key]

    def key(pid):
        return f'level{level}-{pid}.json'

    def script_class(j):
        ref = j.get('m_Script') or {}
        fid, pid = int(ref.get('m_FileID') or 0), int(ref.get('m_PathID') or 0)
        if not pid:
            return None
        for p in folder.glob(f'*-{pid}.json'):
            if fid and p.name.startswith('level'):
                continue
            s = read(p.name) or {}
            if 'm_ClassName' in s:
                return s['m_ClassName']
        return None

    def components(go_key):
        g = read(go_key) or {}
        out = {'GameObject': [go_key]}
        for c in g.get('m_Components') or g.get('m_Component') or []:
            ref = c.get('component', c.get('m_Component', c)) if isinstance(c, dict) else None
            if not isinstance(ref, dict) or ref.get('m_FileID') or not ref.get('m_PathID'):
                continue
            k = key(ref['m_PathID'])
            j = read(k) or {}
            kind = ('Transform' if 'm_Father' in j else _collider_type(j) if 'm_Offset' in j else
                    script_class(j) if 'm_Script' in j else
                    'Rigidbody2D' if 'm_BodyType' in j else 'SpriteRenderer' if 'm_Sprite' in j else
                    'MeshRenderer' if 'm_Materials' in j else None)
            if kind:
                out.setdefault(kind, []).append(k)
        return out

    def lineage(go_key):
        chain, owners = [], []
        while go_key and go_key not in owners:
            owners.append(go_key)
            t = next((k for k in components(go_key).get('Transform', ())), None)
            if not t:
                break
            chain.append(t)
            father = int(((read(t) or {}).get('m_Father') or {}).get('m_PathID') or 0)
            go_key = key(int(((read(key(father)) or {}).get('m_GameObject') or {}).get('m_PathID') or 0)) \
                if father else None
        return chain, owners

    inventory = []
    for p in sorted(folder.glob(f'level{level}-*.json'), key=lambda q: int(q.stem.rsplit('-', 1)[1])):
        j = read(p.name) or {}
        kind = _collider_type(j) if 'm_Offset' in j and 'm_GameObject' in j else None
        if not kind:
            continue
        go = key(int(j['m_GameObject'].get('m_PathID') or 0))
        chain, owners = lineage(go)
        inventory.append(dict(type=kind, collider=p.name, go=go, chain=chain, owners=owners,
                              components=[components(o) for o in owners], material=None))
    return vis, dict(inventory=inventory)
