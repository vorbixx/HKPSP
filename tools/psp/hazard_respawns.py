"""Add the original levels' safe places to scenes/<room>/world-obstacles.bin.

    python tools/psp/hazard_respawns.py <data dir> [scene...]

After spikes or acid the Knight returns to the marker of the last HazardRespawnTrigger walked through. The room
exporter keeps one only when it has the marker's own component, so most were lost and the Knight went back to the
room's entrance. The triggers and markers are read here straight from the original levels (UnityPy, as
export_enemy_particles.py does). A place the file already holds stays as it is, so a second run changes nothing.
Run it before room_packs.py, which repeats this file's bytes.
"""
import os
import struct
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

HEAD, HAZARD, PLACE = struct.Struct('<4sII'), 24, struct.Struct('<6fI')
LIMIT = 128  # checkpoints of one room (tools/world_obstacles.py)
GAME_OBJECT, SCRIPT = struct.Struct('<iq'), struct.Struct('<iqB3xiq')


def tools_on_path():
    here = Path(__file__).resolve().parent
    for folder in (here, here.parent):
        if str(folder) not in sys.path:
            sys.path.insert(0, str(folder))


def level_scenes():
    """{scene name: 'levelN'} and the ids of the two scripts."""
    from export_enemy_particles import environment
    env, src = environment()
    env.load_file(str(src / 'globalgamemanagers'))
    env.load_file(str(src / 'globalgamemanagers.assets'))
    scenes, scripts = {}, set()
    for item in env.objects:
        if item.type.name == 'BuildSettings':
            tree = item.read_typetree()
            for number, path in enumerate(tree.get('scenes') or tree.get('levels')):
                scenes[path.rsplit('/', 1)[-1][:-6]] = f'level{number}'
        elif item.type.name == 'MonoScript':
            if item.read_typetree()['m_ClassName'] in ('HazardRespawnTrigger', 'HazardRespawnMarker'):
                scripts.add(item.path_id)
    if not scenes or len(scripts) < 2:
        raise SystemExit('hazard respawns: no scene list or scripts in the original game')
    return scenes, scripts


def places(level, scripts):
    """(rect, marker, flags) of every trigger that is on when the level loads."""
    tools_on_path()
    from export_enemy_particles import room_level
    env, src = room_level(level)
    asset = env.files.get(str(src / level)) or next(
        value for key, value in env.files.items() if key.replace('\\', '/').endswith('/' + level))
    behaviours = []
    for item in asset.objects.values():
        if item.type.name == 'MonoBehaviour':
            raw = item.get_raw_data()
            if len(raw) >= SCRIPT.size and SCRIPT.unpack_from(raw)[4] in scripts:
                behaviours.append(item)
    if not behaviours:
        return []
    triggers, markers = [], {}
    for item in behaviours:
        tree = item.read_typetree()
        if 'respawnMarker' in tree:
            triggers.append(tree)
        elif 'respawnFacingRight' in tree:
            markers[item.path_id] = tree
    objects, nodes, owner_of, boxes = {}, {}, {}, {}
    for item in asset.objects.values():
        kind = item.type.name
        if kind == 'GameObject':
            objects[item.path_id] = item
        elif kind in ('Transform', 'RectTransform'):
            nodes[GAME_OBJECT.unpack_from(item.get_raw_data())[1]] = item
            owner_of[item.path_id] = GAME_OBJECT.unpack_from(item.get_raw_data())[1]
        elif kind == 'BoxCollider2D':
            boxes.setdefault(GAME_OBJECT.unpack_from(item.get_raw_data())[1], []).append(item)
    trees = {}

    def tree_of(item):
        if item.path_id not in trees:
            trees[item.path_id] = item.read_typetree()
        return trees[item.path_id]

    def chain(owner):
        while owner in nodes:
            yield owner
            owner = owner_of.get(tree_of(nodes[owner])['m_Father']['m_PathID'])

    def world(owner, x, y):
        for link in chain(owner):
            node = tree_of(nodes[link])
            at, turn, scale = node['m_LocalPosition'], node['m_LocalRotation'], node['m_LocalScale']
            a, b, c, d = (turn[key] for key in 'xyzw')
            x, y = x * scale['x'], y * scale['y']
            x, y = ((1 - 2 * (b * b + c * c)) * x + 2 * (a * b - c * d) * y + at['x'],
                    2 * (a * b + c * d) * x + (1 - 2 * (a * a + c * c)) * y + at['y'])
        return x, y

    result = []
    for trigger in triggers:
        owner, marker = trigger['m_GameObject']['m_PathID'], markers.get(trigger['respawnMarker']['m_PathID'])
        if not trigger['m_Enabled'] or marker is None or trigger['respawnMarker']['m_FileID']:
            continue
        if not all(tree_of(objects[link])['m_IsActive'] for link in chain(owner)):
            continue
        position = world(marker['m_GameObject']['m_PathID'], 0, 0)
        flags = int(bool(marker['respawnFacingRight'])) | int(bool(trigger['fireOnce'])) << 1
        for item in boxes.get(owner, []):
            box = tree_of(item)
            if not box['m_Enabled'] or not box['m_IsTrigger']:
                continue
            at, size = box['m_Offset'], box['m_Size']
            corners = [world(owner, at['x'] + sx * size['x'] / 2, at['y'] + sy * size['y'] / 2)
                       for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
            xs, ys = zip(*corners)
            result.append((min(xs), min(ys), max(xs), max(ys), *position, flags))
    return result


def merged(blob, found):
    """The file with the places it lacks, or None when it has them all."""
    magic, hazards, count = HEAD.unpack_from(blob)
    if magic not in (b'HKO1', b'HKO2', b'HKO3'):
        raise ValueError(f'unknown obstacle file {magic}')
    end = HEAD.size + HAZARD * hazards + PLACE.size * count
    held = [PLACE.unpack_from(blob, HEAD.size + HAZARD * hazards + PLACE.size * i) for i in range(count)]
    added = [place for place in found
             if not any(max(abs(a - b) for a, b in zip(place[:4], old[:4])) < .05 for old in held)]
    if not added:
        return None
    if count + len(added) > LIMIT:
        raise ValueError('too many safe places')
    return (HEAD.pack(magic, hazards, count + len(added)) + blob[HEAD.size:end] +
            b''.join(PLACE.pack(*place) for place in added) + blob[end:])


def work(job):
    path, level, scripts = job
    blob = Path(path).read_bytes()
    result = merged(blob, places(level, scripts))
    if result is None:
        return 0
    fresh = Path(path + '.new')
    fresh.write_bytes(result)
    os.replace(fresh, path)  # never written in place: the file may be a hard link
    return (len(result) - len(blob)) // PLACE.size


def main(data, only):
    tools_on_path()
    scenes, scripts = level_scenes()
    jobs = []
    for path in sorted((Path(data) / 'scenes').glob('*/world-obstacles.bin')):
        name = path.parent.name
        if name in scenes and (not only or name in only):
            jobs.append((str(path), scenes[name], scripts))
    workers = max(1, min(6, (os.cpu_count() or 2) // 2))
    with ProcessPoolExecutor(workers) as pool:
        counts = list(pool.map(work, jobs, chunksize=4))
    print(f'hazard respawns: {sum(counts)} safe places added in {sum(map(bool, counts))} of {len(jobs)} rooms')


if __name__ == '__main__':
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    main(sys.argv[1], set(sys.argv[2:]))
