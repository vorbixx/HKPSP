"""Usage: python -I tools/supplement_fsm_animators.py <Scene>:<level> ...  (needs HKPSP_ASSETRIPPER)

Export the tk2dSpriteAnimation libraries of the tk2d room objects in a room-FSM scene (tools/room_fsm_scenes.py)
into its tk2d supplement, so the art converter can bake the clips the room FSMs play (Tk2dPlayAnimation) and the
game can animate those objects like the original game's live objects. Records them in tk2d/manifest.json as fsm_animators.
"""
import json, shutil, sys, gc
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from assetripper_client import ROOT
from extract_crawler import Export
from extract_world_switch_session import run
from eastern_rooms import scene_source

def fsm_clips(scene, level, owners):
    """Clip names the room FSMs of each owner can play on it: Tk2dPlayAnimation* literals and the string values of
    FSM variables (clip names passed through variables, e.g. the Shaman's Turn Anim Name)."""
    sys.path.insert(0, str(Path(__file__).resolve().parent / 'psp'))
    import export_room_fsms as erf
    from room_fsm_scenes import ROOM_FSM_SCENES  # noqa: F401
    found, _ = erf.room_fsms(ROOT / '_private/research/crossroads-scenes' / scene / 'visuals', level,
                             ROOT / '_private/fsm-templates')
    names = {o: set() for o in owners}
    for go, _name, fsm, _src in found:
        if go not in names: continue
        strings = {v.get('value') for v in (fsm.get('variables') or {}).values() if isinstance(v.get('value'), str)}
        for st in fsm['states']:
            for a in st['actions']:
                if not a.get('type', '').startswith('Tk2dPlay'): continue
                target = a['params'].get('gameObject') or {}
                if not (target.get('owner') or target.get('var') == 'Self'): continue
                clip = a['params'].get('clipName')
                if isinstance(clip, str): names[go].add(clip)
                elif isinstance(clip, dict) and 'var' in clip: names[go] |= {s for s in strings if s}
    return names


clips_only = '--clips-only' in sys.argv
for arg in [a for a in sys.argv[1:] if a != '--clips-only']:
    scene, level = arg.split(':')
    V = ROOT / scene_source(scene) / 'visuals'; mp = V / 'tk2d/manifest.json'
    if not mp.is_file():
        print('==', scene, 'no tk2d supplement'); continue
    m = json.loads(mp.read_text(encoding='utf-8'))
    rows = [r for r in m['inventory'] if 'tk2dSpriteAnimator' in r['components']]
    print('==', scene, level, 'tk2d objects with animators', len(rows), flush=True)
    if not rows: continue
    if clips_only:
        ident = lambda k: int(k.rsplit('-', 1)[1].split('.')[0])
        names = fsm_clips(scene, level, {ident(a['owner']) for a in m.get('fsm_animators', [])})
        for a in m.get('fsm_animators', []): a['clips'] = sorted(names[ident(a['owner'])])
        mp.write_text(json.dumps(m, indent=1), encoding='utf-8')
        print('  ', [(a['owner'], a['clips']) for a in m.get('fsm_animators', [])], flush=True)
        continue
    anchor = json.loads((V / rows[0]['go']).read_text(encoding='utf-8'))['m_Name']
    result = []
    def extractor(client, source, output):
        hits = [x for x in client.search(anchor) if x['type'] == 'GameObject' and x['collection'] == level]
        if not hits: print('  no anchor', flush=True); return
        coll = hits[0]['path']['C']; e = Export(client, V / 'tk2d')
        for r in rows:
            key = r['components']['tk2dSpriteAnimator'][0]
            path = V / key if (V / key).is_file() else V / 'tk2d' / key
            animator = json.loads(path.read_text(encoding='utf-8'))['m_Structure']
            try:
                _, lib, _ = e.resolve(coll, animator['library'])
                result.append(dict(owner=r['go'], library='tk2d/' + lib, default_clip=animator.get('defaultClipId', 0),
                                   play_automatically=bool(animator.get('playAutomatically'))))
            except Exception as x:
                print('  fail', r['go'], str(x)[:100], flush=True)
        m.setdefault('source_sha256', {}).update(e.hashes)
    try:
        run(58421, ROOT / '_private/minimum-obstacles/fsm-animator-session', scene=scene, level=int(level[5:]),
            extractor=extractor)
    except Exception as x:
        print('  session failed', str(x)[:160], flush=True)
        # Player builds (HKPSP_STRICT=1, set by export_steam_extras.py) stop here: a skipped session leaves
        # rooms without their supplements and the build would otherwise mark the job finished.
        if __import__('os').environ.get('HKPSP_STRICT') == '1':
            raise
    if result:
        names = fsm_clips(scene, level, {int(r['owner'].rsplit('-', 1)[1].split('.')[0]) for r in result})
        for r in result: r['clips'] = sorted(names[int(r['owner'].rsplit('-', 1)[1].split('.')[0])])
        m['fsm_animators'] = result; mp.write_text(json.dumps(m, indent=1), encoding='utf-8')
    print('  animators', len(result), sorted({r['library'] for r in result}), flush=True)
    shutil.rmtree(ROOT / '_private/minimum-obstacles' / f'{scene.lower()}-input', ignore_errors=True)
    gc.collect()
