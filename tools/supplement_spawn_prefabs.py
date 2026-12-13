"""Usage: python -I tools/supplement_spawn_prefabs.py <Scene>:<level> ...  (needs HKPSP_ASSETRIPPER)

Prefabs a room's FSMs create at run time (CreateObject / SpawnObjectFromGlobalPool on an asset in another file),
exported with their hierarchy, components and FSM components into <room visuals>/prefabs/. The Shaman temple's spell
cutscene creates the sleeping Shaman Trapped at the door this way.

A FileID indexes the externals of the file an FSM was serialized in, so this also writes
_private/fsm-templates/<asset file>-externals.json for every asset file the level depends on; export_room_fsms uses
them to name the asset of a template FSM's references ({"go", "asset"}).
prefabs/manifest.json: {"<asset>:<path id>": {"key": asset json, "name", "tree": [{go, name, active, depth, components}]}}.
"""
import json, shutil, sys, gc
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'psp'))
from assetripper_client import ROOT
from extract_crawler import Export
from extract_world_switch_session import run
from eastern_rooms import scene_source
from write_asset_externals import externals as asset_externals

SPAWNERS = ('CreateObject', 'SpawnObjectFromGlobalPool', 'SpawnObjectFromGlobalPoolOverTime', 'SpawnObjectFromGlobalPoolOverTimeV2',
            'FlingObjectsFromGlobalPool', 'FlingObjectsFromGlobalPoolVel', 'FlingObjectsFromGlobalPoolTime')
TEMPLATES = ROOT / '_private/fsm-templates'


def spawn_refs(scene, level):
    import importlib, export_room_fsms as erf
    importlib.reload(erf)
    # The room's own export (scene_source): additive levels joined into its tables (tools/psp/additive_levels.py) add
    # their spawners too (Crossroads_10 level48: False Knight shockwaves, barrels).
    found, _ = erf.room_fsms(ROOT / scene_source(scene) / 'visuals', level, TEMPLATES)
    return fsm_spawn_refs(found)


def fsm_spawn_refs(found, own=None):
    """(sorted [(asset, path id)], unresolved) of the prefabs these decoded FSMs create. own: the asset file the FSMs
    were serialized in, for its bare (FileID 0) references (a prefab FSM naming a prefab of its own file)."""
    refs, unresolved = set(), set()
    for _go, _name, fsm, _src in found:
        # A spawner may name its prefab through a GameObject variable that SetGameObject fills (Blocker Control
        # Goop / Roller set Projectile to the goop or Spawn Roller v2 before Fire spawns it).
        spawn_vars = set()
        for st in fsm['states']:
            for a in st['actions']:
                if a.get('type') in SPAWNERS:
                    g = (a.get('params') or {}).get('gameObject') or {}
                    if isinstance(g, dict) and g.get('var'):
                        spawn_vars.add(g['var'])
        for st in fsm['states']:
            for a in st['actions']:
                p = a.get('params') or {}
                if a.get('type') in SPAWNERS:
                    g = p.get('gameObject') or {}
                elif a.get('type') == 'SetGameObject' and (p.get('variable') or {}).get('var') in spawn_vars:
                    g = p.get('gameObject') or {}
                else:
                    continue
                if isinstance(g, dict) and g.get('asset') and g.get('go'):
                    refs.add((g['asset'], int(g['go'])))
                elif own and isinstance(g, dict) and g.get('go') and not g.get('file') and not g.get('var'):
                    refs.add((own, int(g['go'])))
                elif isinstance(g, dict) and g.get('file'):
                    unresolved.add((g['file'], int(g['go'])))
    return sorted(refs), sorted(unresolved)


for arg in sys.argv[1:]:
    # <Scene>:<level>, or <Scene>:<level>:<additive level> to open the session on an additive level's file (its
    # dependencies hold the prefabs its FSMs spawn); the FSMs searched are the room's joined tables either way.
    scene, level, *extra = arg.split(':')
    V = ROOT / scene_source(scene) / 'visuals'; out = V / 'prefabs'
    out.mkdir(parents=True, exist_ok=True)
    session_level = extra[0] if extra else level
    A = V / session_level if extra else V
    m = json.loads((A / 'room-visuals-map.json').read_text(encoding='utf-8'))
    anchor = json.loads((A / m['inventory'][0]['go']).read_text(encoding='utf-8'))['m_Name']
    # Merge: a second session (an additive level) keeps the prefabs the first one exported.
    manifest = json.loads((out / 'manifest.json').read_text(encoding='utf-8')) if (out / 'manifest.json').is_file() else {}
    def extractor(client, source, output):
        hits = [x for x in client.search(anchor) if x['type'] == 'GameObject' and x['collection'] == session_level]
        if not hits: print('  no anchor', flush=True); return
        coll = hits[0]['path']['C']; e = Export(client, out)
        _, deps = e.collection(coll)
        by_name = {}
        for i, (path, name) in deps.items():
            if i == 0: continue
            by_name[name] = path
            # The file's own externals, read from the original with UnityPy. An AssetRipper collection merges a level
            # with its sharedassets file, so its dependency list is not the file's FileID order (sharedassets48 lost
            # sharedassets33 and named every later FileID one file off, 2026-12-11).
            if name.endswith('.assets'):
                try:
                    (TEMPLATES / f'{name}-externals.json').write_text(json.dumps(asset_externals(name)), encoding='utf-8')
                except Exception as x:
                    print('  externals fail', name, str(x)[:80], flush=True)
        refs, unresolved = spawn_refs(scene, level)
        print('==', scene, level, 'spawned prefabs', len(refs), 'unresolved', unresolved, flush=True)
        for asset, pid in refs:
            if f'{asset}:{pid}' in manifest: continue
            try:
                path = by_name.get(asset)
                if path is None: print('  no collection', asset, flush=True); continue
                root, key = e.fetch(path, pid)
                if 'm_Components' not in root and 'm_Component' not in root:
                    print('  not a GameObject', asset, pid, flush=True); continue
                tree = []
                def walk(c, go_id, depth):
                    parts = e.components(c, go_id); go = e.cache[parts['GameObject'][0]]
                    tree.append(dict(go=parts['GameObject'][0], name=go['m_Name'], active=go['m_IsActive'], depth=depth,
                                     components=parts))
                    for t in parts.get('Transform', []):
                        for ch in e.cache[t].get('m_Children', []):
                            tr, _tk, tc = e.resolve(c, ch); walk(tc, tr['m_GameObject']['m_PathID'], depth + 1)
                walk(path, pid, 0)
                manifest[f'{asset}:{pid}'] = dict(key=key, name=tree[0]['name'], tree=tree)
                print('  prefab', asset, pid, tree[0]['name'], len(tree), 'objects', flush=True)
            except Exception as x:
                print('  fail', asset, pid, str(x)[:100], flush=True)
        # Prefabs the exported prefabs' own FSMs create (False Knight Shockwave Wave -> Shockwave Spurt): repeat until
        # no new reference appears. Their FSM components sit in prefabs/ like the room's.
        import export_room_fsms as erf
        done = set()
        while True:
            (out / 'manifest.json').write_text(json.dumps({k: v for k, v in manifest.items() if v}, indent=1), encoding='utf-8')
            nested = set()
            for asset in sorted({k.rsplit(':', 1)[0] for k in manifest} - done):
                done.add(asset)
                try:
                    found = erf.room_fsms(out, asset, TEMPLATES)[0]
                except Exception as x:
                    print('  prefab fsms fail', asset, str(x)[:80], flush=True); continue
                # Only the FSMs on this asset's prefab trees (the folder holds every exported prefab's components).
                gos = {int(n['go'].rsplit('-', 1)[1].split('.')[0]) for k, v in manifest.items()
                       if v and k.rsplit(':', 1)[0] == asset for n in v['tree']}
                found = [x for x in found if x[0] in gos]
                nested |= {r for r in fsm_spawn_refs(found, asset)[0] if f'{r[0]}:{r[1]}' not in manifest}
            if not nested:
                break
            for asset, pid in sorted(nested):
                path = by_name.get(asset)
                if path is None: print('  no collection', asset, flush=True); manifest[f'{asset}:{pid}'] = None; continue
                try:
                    root, key = e.fetch(path, pid)
                    tree = []
                    walk(path, pid, 0)
                    manifest[f'{asset}:{pid}'] = dict(key=key, name=tree[0]['name'], tree=tree)
                    print('  nested prefab', asset, pid, tree[0]['name'], len(tree), 'objects', flush=True)
                except Exception as x:
                    print('  nested fail', asset, pid, str(x)[:100], flush=True); manifest[f'{asset}:{pid}'] = None
        for k in [k for k, v in manifest.items() if not v]: del manifest[k]
    try:
        run(58421, ROOT / '_private/minimum-obstacles/prefab-session', scene=scene, level=int(session_level[5:]),
            extractor=extractor)
    except Exception as x:
        print('  session failed', str(x)[:160], flush=True)
        # Player builds (HKPSP_STRICT=1, set by export_steam_extras.py) stop here: a skipped session leaves
        # rooms without their supplements and the build would otherwise mark the job finished.
        if __import__('os').environ.get('HKPSP_STRICT') == '1':
            raise
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=1), encoding='utf-8')
    shutil.rmtree(ROOT / '_private/minimum-obstacles' / f'{scene.lower()}-input', ignore_errors=True)
    gc.collect()
