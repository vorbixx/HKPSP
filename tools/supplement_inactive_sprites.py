"""Usage: python -I tools/supplement_inactive_sprites.py <Scene>:<level> ...  (needs HKPSP_ASSETRIPPER)

Fill the sprite of renderers whose visuals map lists sprite=None although the renderer references one
(serialized-inactive owners that FSMs activate later, e.g. the temple's Vengeful Spirit orb). One AssetRipper
session per room; writes sprite JSON + texture PNG into the room's visuals dir and updates room-visuals-map.json."""
import json, shutil, sys, gc
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from assetripper_client import ROOT
from extract_crawler import Export, write_asset
from extract_world_switch_session import run
from eastern_rooms import scene_source
RES = ROOT / '_private/research/crossroads-scenes'

def reanchor_tk2d(visuals, old_bytes):
    """The tk2d supplement pins room-visuals-map.json by hash; move the pin when only this tool changed the map."""
    import hashlib
    p = visuals / 'tk2d/manifest.json'
    if not p.is_file():
        return
    t = json.loads(p.read_text(encoding='utf-8'))
    if t.get('room_manifest_sha256') == hashlib.sha256(old_bytes).hexdigest():
        t['room_manifest_sha256'] = hashlib.sha256((visuals / 'room-visuals-map.json').read_bytes()).hexdigest()
        p.write_text(json.dumps(t, indent=1), encoding='utf-8')

for arg in sys.argv[1:]:
    scene, level = arg.split(':')
    V = ROOT / scene_source(scene) / 'visuals'; mp = V / 'room-visuals-map.json'
    m = json.loads(mp.read_text(encoding='utf-8'))
    todo = []
    for r in m['inventory']:
        if r['sprite'] is not None: continue
        p = V / r['renderer']
        if not p.is_file(): continue
        s = json.loads(p.read_text(encoding='utf-8')).get('m_Sprite') or {}
        if s.get('m_PathID'): todo.append((r, s))
    anchor = json.loads((V / todo[0][0]['go']).read_text(encoding='utf-8'))['m_Name'] if todo else None
    print('==', scene, level, 'renderers to fill', len(todo), 'anchor', anchor, flush=True)
    if not todo: continue
    bak = mp.with_name('room-visuals-map.before-sprite-supplement.json')
    if not bak.exists(): shutil.copy2(mp, bak)
    filled = [0]; failed = []
    def extractor(client, source, output):
        rows = [x for x in client.search(anchor) if x['type'] == 'GameObject' and x['collection'] == level]
        if not rows: print('  no anchor', flush=True); return
        coll = rows[0]['path']['C']; e = Export(client, V)
        sprites = m.setdefault('sprites', {}); textures = {}
        for r, ref in todo:
            try:
                sprite, sk, sc = e.resolve(coll, ref)
                if sk not in sprites:
                    tex, tk, tc = e.resolve(sc, sprite['m_RD']['m_Texture'])
                    if tk not in textures:
                        target = tk.removesuffix('.json') + '.png'
                        if not (V / target).is_file():
                            raw = client.request('/Assets/Image', Path=json.dumps({'C': tc, 'D': sprite['m_RD']['m_Texture']['m_PathID']}), Extension='png')
                            write_asset(V / target, raw)
                        textures[tk] = target
                    sprites[sk] = textures[tk]
                r['sprite'] = sk; filled[0] += 1
            except Exception as x:
                failed.append((r['renderer'], str(x)[:80]))
    try:
        run(58421, ROOT / '_private/minimum-obstacles/sprite-supplement-session', scene=scene, level=int(level[5:]),
            extractor=extractor)
    except Exception as x:
        print('  session failed', str(x)[:160], flush=True)
        # Player builds (HKPSP_STRICT=1, set by export_steam_extras.py) stop here: a skipped session leaves
        # rooms without their supplements and the build would otherwise mark the job finished.
        if __import__('os').environ.get('HKPSP_STRICT') == '1':
            raise
    if filled[0]:
        old_bytes = mp.read_bytes(); mp.write_text(json.dumps(m), encoding='utf-8'); reanchor_tk2d(V, old_bytes)
    print('  filled', filled[0], 'failed', len(failed), failed[:5], flush=True)
    shutil.rmtree(ROOT / '_private/minimum-obstacles' / f'{scene.lower()}-input', ignore_errors=True)
    gc.collect()
