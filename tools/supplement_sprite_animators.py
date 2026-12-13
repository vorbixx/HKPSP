"""Usage: python -I tools/supplement_sprite_animators.py <Scene>:<level> ...  (needs HKPSP_ASSETRIPPER)

Mecanim Animators that drive a SpriteRenderer's sprite (m_Sprite PPtr curve on the object itself), for the room-FSM
scenes in tools/room_fsm_scenes.py. The shared Shiny Item prefab serializes a 1x1 empty sprite and shows its glint
only through such an Animator, so the PSP art had nothing to draw for pickups that room FSMs hand out.

Writes visuals/sprite-animators.json ({renderer, go, fps, loop, seconds, frames: [{time, sprite}]}) and adds the
frame sprites and textures to room-visuals-map.json; tools/room_fsm_animation.py bakes them like tk2d clips.
Only the first clip of each controller is read: the Animators found so far have one state.
"""
import json, shutil, sys, gc
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from assetripper_client import ROOT
from extract_crawler import Export, write_asset
from extract_world_switch_session import run
from eastern_rooms import scene_source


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
    # FSM-driven sprite renderers only (room FSMs own their visibility; static decor keeps its baked pose).
    rows = [r for r in m['inventory'] if r.get('go') and 'SpriteRenderer' in r.get('components', {}) and 'PlayMakerFSM' in r.get('components', {})]
    print('==', scene, level, 'sprite renderers', len(rows), flush=True)
    anchor = json.loads((V / rows[0]['go']).read_text(encoding='utf-8'))['m_Name'] if rows else None
    found, failed = [], []
    def extractor(client, source, output):
        hits = [x for x in client.search(anchor) if x['type'] == 'GameObject' and x['collection'] == level]
        if not hits: print('  no anchor', flush=True); return
        coll = hits[0]['path']['C']; e = Export(client, V)
        sprites = m.setdefault('sprites', {}); textures = {}
        for r in rows:
            go_id = int(r['go'].rsplit('-', 1)[1].split('.')[0])
            # The visuals map's component list omits Animator (no native kind for it): read the object's components.
            try:
                go, _ = e.fetch(coll, go_id)
                animator = None
                for item in go['m_Components']:
                    data, _, _ = e.resolve(coll, item['m_Component'])
                    if 'm_Controller' in data and 'm_Avatar' in data: animator = data; break
            except Exception as x:
                failed.append((r['go'], 'components ' + str(x)[:60])); continue
            if not animator or not animator['m_Controller'].get('m_PathID'): continue
            try:
                controller, _, cc = e.resolve(coll, animator['m_Controller'])
                clips = controller.get('m_AnimationClips') or []
                if not clips: continue
                clip, clip_key, clc = e.resolve(cc, clips[0])
                curves = [c for c in clip.get('m_PPtrCurves', []) if c['m_Attribute'] == 'm_Sprite' and not c['m_Path']]
                if len(curves) != 1: continue
                frames = []
                for key in curves[0]['m_Curve']:
                    sprite, sk, sc = e.resolve(clc, key['m_Value'])
                    if sprite['m_SpriteAtlas']['m_PathID']: raise ValueError('SpriteAtlas sprite')
                    if sk not in sprites:
                        _, tk, tc = e.resolve(sc, sprite['m_RD']['m_Texture'])
                        if tk not in textures:
                            target = tk.removesuffix('.json') + '.png'
                            if not (V / target).is_file():
                                raw = client.request('/Assets/Image', Path=json.dumps({'C': tc, 'D': sprite['m_RD']['m_Texture']['m_PathID']}), Extension='png')
                                write_asset(V / target, raw)
                            textures[tk] = target
                        sprites[sk] = textures[tk]
                    frames.append(dict(time=float(key['m_Time']), sprite=sk))
                mc = clip['m_MuscleClip']
                found.append(dict(renderer=r['renderer'], go=r['go'], clip=clip_key, fps=float(clip['m_SampleRate']),
                                  loop=bool(mc['m_LoopTime']), seconds=float(mc['m_StopTime']), frames=frames))
            except Exception as x:
                failed.append((r['go'], str(x)[:80]))
    if rows:
        try:
            run(58421, ROOT / '_private/minimum-obstacles/sprite-animator-session', scene=scene, level=int(level[5:]),
                extractor=extractor)
        except Exception as x:
            print('  session failed', str(x)[:160], flush=True)
            # Player builds (HKPSP_STRICT=1, set by export_steam_extras.py) stop here: a skipped session leaves
            # rooms without their supplements and the build would otherwise mark the job finished.
            if __import__('os').environ.get('HKPSP_STRICT') == '1':
                raise
    (V / 'sprite-animators.json').write_text(json.dumps(found, indent=1), encoding='utf-8')
    if found:
        bak = mp.with_name('room-visuals-map.before-sprite-animators.json')
        if not bak.exists(): shutil.copy2(mp, bak)
        old_bytes = mp.read_bytes()
        mp.write_text(json.dumps(m), encoding='utf-8')
        reanchor_tk2d(V, old_bytes)
    print('  animators', len(found), [(f['go'], len(f['frames']), f['fps']) for f in found][:8], 'failed', failed[:5], flush=True)
    shutil.rmtree(ROOT / '_private/minimum-obstacles' / f'{scene.lower()}-input', ignore_errors=True)
    gc.collect()
