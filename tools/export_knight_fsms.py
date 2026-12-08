"""Usage: python -I tools/export_knight_fsms.py  (needs HKPSP_ASSETRIPPER; runs one AssetRipper session)

Export every PlayMaker FSM on the Knight prefab (resources.assets, tag Player, layer 9) and its whole hierarchy
(Spell Control, Nail Arts, Dream Nail, Superdash, charm and spell children...) into _private/knight-fsms/, with the
hierarchy, the components of each object, and the externals list of resources.assets so references resolve.
manifest.json: {"objects": [{go, name, active, depth, parent, components}], "fsms": [{component, go, object, name,
states, template}]}. Templates the FSMs use are exported next to them.
"""
import json, shutil, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from assetripper_client import ROOT
from extract_crawler import Export
from extract_world_switch_session import run

OUT = ROOT / '_private/knight-fsms'


def extractor(client, source, output):
    OUT.mkdir(parents=True, exist_ok=True)
    rows = [r for r in client.search('Knight') if r['type'] == 'GameObject' and r['name'] == 'Knight'
            and r['collection'] == 'resources.assets']
    knight = [r for r in rows if (lambda d: d.get('m_TagString') == 'Player' and d.get('m_Layer') == 9)(
        json.loads(client.asset(r['path'])))]
    if len(knight) != 1:
        raise ValueError(f'Expected one tagged Knight in resources.assets, found {len(knight)}')
    coll = knight[0]['path']['C']; e = Export(client, OUT)
    _, deps = e.collection(coll)
    (OUT / 'resources.assets-externals.json').write_text(json.dumps([deps[k][1] for k in sorted(deps) if k > 0]))
    objects, fsms = [], []
    def walk(c, go_id, depth, parent):
        parts = e.components(c, go_id); go = e.cache[parts['GameObject'][0]]
        objects.append(dict(go=parts['GameObject'][0], name=go['m_Name'], active=go['m_IsActive'], depth=depth,
                            parent=parent, components=parts))
        for key in parts.get('PlayMakerFSM', []):
            s = e.cache[key].get('m_Structure') or {}
            f = s.get('fsm') or {}
            template = s.get('fsmTemplate') or {}
            entry = dict(component=key, go=parts['GameObject'][0], object=go['m_Name'], name=f.get('name'),
                         states=len(f.get('states') or []), template=None)
            if template.get('m_PathID'):
                try:
                    _, tk, _ = e.resolve(c, template); entry['template'] = tk
                except Exception as x:
                    entry['template'] = 'unresolved: ' + str(x)[:60]
            fsms.append(entry)
        for t in parts.get('Transform', []):
            for ch in e.cache[t].get('m_Children', []):
                tr, _tk, tc = e.resolve(c, ch); walk(tc, tr['m_GameObject']['m_PathID'], depth + 1, parts['GameObject'][0])
    walk(coll, knight[0]['path']['D'], 0, None)
    # Prefabs the Knight's own FSMs spawn (Spell Control's Fireball, Shade Soul, focus effects...): their FSMs and
    # components carry the spell rules (damage, size). FileIDs of own FSMs index resources.assets' externals.
    sys.path.insert(0, str(Path(__file__).resolve().parent / 'psp'))
    from export_gate_fsms import decode_fsm
    # Spawned prefabs spawn more (Fireball Top -> Fireball): follow them until no new prefab appears.
    prefabs, done, scanned = [], set(), 0
    while scanned < len(fsms):
        refs = set()
        for f in fsms[scanned:]:
            if f['template']: continue
            d = decode_fsm(e.cache[f['component']]['m_Structure']['fsm'], f['object'])
            for st in d['states']:
                for a in st['actions']:
                    if a.get('type') in ('CreateObject', 'SpawnObjectFromGlobalPool', 'SpawnObjectFromGlobalPoolOverTime'):
                        g = (a.get('params') or {}).get('gameObject') or {}
                        if isinstance(g, dict) and g.get('go') and f['component'].startswith('resources.assets'):
                            refs.add((int(g.get('file') or 0), int(g['go']), f['object'], f['name']))
        scanned = len(fsms)
        for fid, pid, owner, fsm_name in sorted(refs):
            if (fid, pid) in done: continue
            done.add((fid, pid))
            try:
                root, key, pc = e.resolve(coll, {'m_FileID': fid, 'm_PathID': pid})
                if 'm_Components' not in root and 'm_Component' not in root: continue
                start = len(objects)
                walk(pc, pid, 0, None)
                prefabs.append(dict(key=key, name=root['m_Name'], spawned_by=f'{owner}/{fsm_name}', objects=len(objects) - start))
            except Exception as x:
                prefabs.append(dict(key=f'{fid}:{pid}', error=str(x)[:80], spawned_by=f'{owner}/{fsm_name}'))
    print('spawned prefabs', [(p.get('name'), p.get('spawned_by')) for p in prefabs], flush=True)
    # tk2d animation libraries of the exported animators (clip frames and fps: Knight Hatchling Hatch / Burst /
    # Tele End durations drive KnightHatchling's coroutines).
    libraries = []
    for ob in objects:
        for key in ob['components'].get('tk2dSpriteAnimator', []):
            lib = (e.cache[key].get('m_Structure') or {}).get('library') or {}
            if not lib.get('m_PathID'): continue
            try:
                _, lk, _ = e.resolve(coll, lib)
                if lk not in libraries: libraries.append(lk)
                ob.setdefault('libraries', []).append(lk)
            except Exception as x:
                ob.setdefault('libraries', []).append('unresolved: ' + str(x)[:60])
    print('animation libraries', len(libraries), flush=True)
    (OUT / 'manifest.json').write_text(json.dumps(dict(objects=objects, fsms=fsms, prefabs=prefabs), indent=1), encoding='utf-8')
    print('Knight objects', len(objects), 'FSMs', len(fsms), flush=True)
    for f in fsms: print('  ', f['object'], '|', f['name'], f['states'], 'states', 'template' if f['template'] else '', flush=True)


if __name__ == '__main__':
    run(58421, ROOT / '_private/minimum-obstacles/knight-session', scene='Tutorial_01', level=6,
        extractor=extractor)
    shutil.rmtree(ROOT / '_private/minimum-obstacles/tutorial_01-input', ignore_errors=True)
