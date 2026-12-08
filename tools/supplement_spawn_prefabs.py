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

SPAWNERS = ('CreateObject', 'SpawnObjectFromGlobalPool')
TEMPLATES = ROOT / '_private/fsm-templates'


def spawn_refs(scene, level):
    import importlib, export_room_fsms as erf
    importlib.reload(erf)
    found, _ = erf.room_fsms(ROOT / '_private/research/crossroads-scenes' / scene / 'visuals', level, TEMPLATES)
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
                elif isinstance(g, dict) and g.get('file'):
                    unresolved.add((g['file'], int(g['go'])))
    return sorted(refs), sorted(unresolved)


for arg in sys.argv[1:]:
    scene, level = arg.split(':')
    V = ROOT / scene_source(scene) / 'visuals'; out = V / 'prefabs'
    out.mkdir(parents=True, exist_ok=True)
    m = json.loads((V / 'room-visuals-map.json').read_text(encoding='utf-8'))
    anchor = json.loads((V / m['inventory'][0]['go']).read_text(encoding='utf-8'))['m_Name']
    manifest = {}
    def extractor(client, source, output):
        hits = [x for x in client.search(anchor) if x['type'] == 'GameObject' and x['collection'] == level]
        if not hits: print('  no anchor', flush=True); return
        coll = hits[0]['path']['C']; e = Export(client, out)
        _, deps = e.collection(coll)
        by_name = {}
        for i, (path, name) in deps.items():
            if i == 0: continue
            by_name[name] = path
            try:
                _, sub = e.collection(path)
                ext = [sub[k][1] for k in sorted(sub) if k > 0]
                (TEMPLATES / f'{name}-externals.json').write_text(json.dumps(ext), encoding='utf-8')
            except Exception as x:
                print('  externals fail', name, str(x)[:80], flush=True)
        refs, unresolved = spawn_refs(scene, level)
        print('==', scene, level, 'spawned prefabs', len(refs), 'unresolved', unresolved, flush=True)
        for asset, pid in refs:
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
    try:
        run(58421, ROOT / '_private/minimum-obstacles/prefab-session', scene=scene, level=int(level[5:]),
            extractor=extractor)
    except Exception as x: print('  session failed', str(x)[:160], flush=True)
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=1), encoding='utf-8')
    shutil.rmtree(ROOT / '_private/minimum-obstacles' / f'{scene.lower()}-input', ignore_errors=True)
    gc.collect()
