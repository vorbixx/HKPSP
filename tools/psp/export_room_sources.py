"""Room object components read by the room FSMs' audio and track-trigger actions: the 'HRT1' and 'HRS1' sections of
room-objects.bin, read straight from the original level (UnityPy, as tools/psp/export_room_components.py does).

  'HRT1', u32 k, then k records of u32 owner, u32 ignoreLayers (LayerMask bits): the objects with a
  TrackTriggerObjects component (CheckTrackTriggerCount counts what overlaps them; AddTrackTrigger adds one at run time).
  'HRS1', u32 k, then k records of u32 owner, char asset[32] (NUL padded), u32 clip path id, u8 loop, u8 playOnAwake,
  u8 pad[2], f32 volume: the first AudioSource of each object that has a clip. The clip is AudioSource.m_Resource in
  this Unity version (m_audioClip stays null); asset is the file holding it (the level itself for FileID 0), as the FSM
  tables name clips ({go, asset}, include/fsm_audio.hpp). AudioPlayInState plays it.

Only objects with a record are listed; a section with no record is not written. Usage (prints the records):
    python -I tools/psp/export_room_sources.py <levelN> <owner> ...
"""
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'tools/psp'))

TRACK = struct.Struct('<II')
SOURCE = struct.Struct('<I32sIBBxxf')
PLACED = struct.Struct('<II8f4B')


def scene_levels(game):
    import UnityPy
    env = UnityPy.load(str(game / 'globalgamemanagers'))
    settings = next(obj for obj in env.objects if obj.type.name == 'BuildSettings').read_typetree()
    return {Path(path).stem: game / f'level{number}' for number, path in enumerate(settings['scenes'])}


def placed_sources(level, direct=()):
    """Enabled play-on-awake sources, including objects outside the FSM owner set."""
    import UnityPy
    import numpy as np
    env = UnityPy.load(str(level))
    scene = next(iter(env.files.values()))
    result = []
    for obj in scene.objects.values():
        if obj.type.name != 'AudioSource':
            continue
        source = obj.read_typetree()
        owner = source['m_GameObject']['m_PathID']
        if owner in direct:
            result.append((None, owner, (0, 0, 0), source))
        if not (source['m_Enabled'] and source['m_PlayOnAwake']) or source['Mute']:
            continue
        clip = source.get('m_audioClip') or {}
        if not clip.get('m_PathID'):
            clip = source.get('m_Resource') or {}
        if not clip.get('m_PathID'):
            continue
        owner = source['m_GameObject']['m_PathID']
        game_object = scene.objects[owner].read_typetree()
        transform = game_object['m_Component'][0]['component']['m_PathID']
        position = np.zeros(3)
        while transform:
            node = scene.objects[transform].read_typetree()
            if not scene.objects[node['m_GameObject']['m_PathID']].read_typetree()['m_IsActive']:
                break
            position *= [node['m_LocalScale'][axis] for axis in 'xyz']
            rotation = node['m_LocalRotation']
            axis = np.array([rotation[key] for key in 'xyz'])
            position += 2 * np.cross(axis, np.cross(axis, position) + rotation['w'] * position)
            position += [node['m_LocalPosition'][axis] for axis in 'xyz']
            transform = node['m_Father']['m_PathID']
        else:
            fid = clip['m_FileID']
            asset = scene.externals[fid - 1].path.split('/')[-1] if fid else level.name
            result.append(((asset, clip['m_PathID']), owner, position, source))
    return result


def placed_section(sources, slots):
    body = bytearray()
    count = 0
    for ref, owner, position, source in sources:
        if ref is not None and ref not in slots:
            continue
        curve = source['rolloffCustomCurve']['m_Curve'] if source['rolloffMode'] == 2 else []
        blend = source['panLevelCustomCurve']['m_Curve']
        body.extend(PLACED.pack(owner, slots[ref] if ref is not None else 0xffffffff, *position,
                                0 if source['Mute'] else source['m_Volume'], source['m_Pitch'],
                                source['MinDistance'], source['MaxDistance'], blend[0]['value'] if blend else 0,
                                source['Loop'], source['rolloffMode'], len(curve), 0))
        for key in curve:
            body.extend(struct.pack('<4f', *(key[field] for field in ('time', 'value', 'inSlope', 'outSlope'))))
        count += 1
    return struct.pack('<4sI', b'HRS2', count) + body if count else b''


def records(level, owners):
    """([(owner, ignoreLayers)], [(owner, asset, path id, loop, playOnAwake, volume)]) for the given owners."""
    import export_enemy_particles as eep
    env, src = eep.room_level(level)
    files = {getattr(x, 'name', ''): x for x in env.files.values()}
    f = files[level]
    names = {}

    def external(fid):
        return level if fid == 0 else f.externals[fid - 1].path.split('/')[-1]

    def script_name(mono):
        ref = eep.script_ref(mono)
        fid, pid = int(ref.get('m_FileID', 0)), int(ref.get('m_PathID', 0))
        if not pid:
            return ''
        ext = external(fid)
        if ext not in files:
            env.load_file(str(src / ext))
            files.update({getattr(x, 'name', ''): x for x in env.files.values()})
        host = files.get(ext)
        key = (ext, pid)
        if key not in names:
            o = host.objects.get(pid) if host else None
            names[key] = eep.tree(o).get('m_ClassName', '') if o else ''
        return names[key]

    tracks, sources = [], []
    for owner in owners:
        go = f.objects.get(owner)
        if not go or go.type.name != 'GameObject':
            continue
        have_source = have_track = False
        for c in eep.tree(go)['m_Component']:
            o = f.objects.get(c['component']['m_PathID'])
            if not o:
                continue
            if o.type.name == 'AudioSource' and not have_source:
                a = eep.tree(o)
                clip = a.get('m_audioClip') or {}
                if not int(clip.get('m_PathID', 0)):
                    clip = a.get('m_Resource') or {}
                pid = int(clip.get('m_PathID', 0))
                if pid:
                    have_source = True
                    sources.append((owner, external(int(clip.get('m_FileID', 0))), pid, int(bool(a.get('Loop'))),
                                    int(bool(a.get('m_PlayOnAwake'))), float(a.get('m_Volume', 1.0))))
            elif o.type.name == 'MonoBehaviour' and not have_track and script_name(o) == 'TrackTriggerObjects':
                have_track = True
                bits = (eep.tree(o).get('ignoreLayers') or {}).get('m_Bits', 0)
                tracks.append((owner, int(bits) & 0xffffffff))
    return tracks, sources


def sections(level, owners):
    """(HRT1 bytes, HRS1 bytes); either is b'' when it has no record."""
    return pack_sections(*records(level, owners))


def pack_sections(tracks, sources):
    """(HRT1 bytes, HRS1 bytes) of the given records; either is b'' when it has none."""
    t = (b'HRT1' + struct.pack('<I', len(tracks)) + b''.join(TRACK.pack(*r) for r in tracks)) if tracks else b''
    s = (b'HRS1' + struct.pack('<I', len(sources)) +
         b''.join(SOURCE.pack(o, a.encode('ascii'), p, l, w, v) for o, a, p, l, w, v in sources)) if sources else b''
    return t, s


if __name__ == '__main__':
    lvl, own = sys.argv[1], [int(x) for x in sys.argv[2:]]
    tr, so = records(lvl, own)
    for r in tr:
        print('track', r)
    for r in so:
        print('source', r)
