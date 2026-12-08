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


def records(level, owners):
    """([(owner, ignoreLayers)], [(owner, asset, path id, loop, playOnAwake, volume)]) for the given owners."""
    import export_enemy_particles as eep
    env, src = eep.environment()
    env.load_file(str(src / level))
    files = {getattr(x, 'name', ''): x for x in env.files.values()}
    f = files[level]
    names = {}

    def external(fid):
        return level if fid == 0 else f.externals[fid - 1].path.split('/')[-1]

    def script_name(mono):
        ref = mono.read_typetree().get('m_Script') or {}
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
            names[key] = o.read_typetree().get('m_ClassName', '') if o else ''
        return names[key]

    tracks, sources = [], []
    for owner in owners:
        go = f.objects.get(owner)
        if not go or go.type.name != 'GameObject':
            continue
        have_source = have_track = False
        for c in go.read_typetree()['m_Component']:
            o = f.objects.get(c['component']['m_PathID'])
            if not o:
                continue
            if o.type.name == 'AudioSource' and not have_source:
                a = o.read_typetree()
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
                bits = (o.read_typetree().get('ignoreLayers') or {}).get('m_Bits', 0)
                tracks.append((owner, int(bits) & 0xffffffff))
    return tracks, sources


def sections(level, owners):
    """(HRT1 bytes, HRS1 bytes); either is b'' when it has no record."""
    tracks, sources = records(level, owners)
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
