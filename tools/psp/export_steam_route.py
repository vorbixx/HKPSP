"""Export the primary route rooms from the private Windows game copy."""
import argparse
import json
import os
from collections import deque
from concurrent.futures import ThreadPoolExecutor
import threading
from functools import cache, lru_cache
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parent))
from export_steam_base import ROOT, game_session, prepare as publish_exports
import convert_false_knight_audio
import convert_crossroads_bosses
import extract_false_knight_effects
from extract_mantis_gate_art import recover as recover_gate_art
import extract_cornifer
import extract_stag
import export_steam_false_knight
from extract_scenes import (already_exported, extract, read_json_object, source_assets_present,
                            valid_terrain_header, valid_visual_header)
from extract_terrain import extract as extract_terrain
from extract_room_visuals import extract as extract_visuals
from eastern_rooms import scene_source
from room_packages import DREAM_SCENES, census_itinerary
from tool_paths import TEX3DS as TEX3DS_EXE
import export_pack
import white_wave_index

# Route-time packing reads each room's exports while they are still cached. On Windows the real-time
# antivirus scans every one of those ~7-15k small files: about 70 s per room on a test PC
# (2026-12-01), so packing there costs far more than it saves; converters pack lazily as before.
# HKPSP_ROUTE_PACKS=1/0 forces it on or off.
ROUTE_PACKING = {'1': True, '0': False}.get(os.environ.get('HKPSP_ROUTE_PACKS', ''), os.name != 'nt')


GATE_OWNERS = {
    'Abyss_19': {'level343-2558.json'},
    'Crossroads_ShamanTemple': {'level76-2144.json'},
    # Greenpath bench Toll Gates (tools/room_tk2d_artwork.py FSM_GATES); RouteTolls hides them once paid.
    'Fungus1_31': {'level158-2280.json', 'level158-2713.json'},
    'Mines_33': {'level272-398.json', 'level272-548.json'},
    'Fungus2_14': {'level178-434.json', 'level178-2415.json'},
    'Fungus2_15': {'level179-247.json', 'level179-2722.json'},
    'Fungus2_18': {'level183-1248.json', 'level183-3194.json'},
    'Ruins1_05': {'level92-631.json', 'level92-382.json'},
    'Ruins1_05b': {'level93-539.json', 'level93-559.json'},
    'Ruins1_05c': {'level94-1555.json', 'level94-1385.json', 'level94-1493.json', 'level94-1258.json'},
}

# Rooms one AssetRipper session loads and exports (see prepare).
BATCH = 6
# Keep a session alive for two batches; bounded loading avoids the memory cost of
# loading the full route while removing repeated shared-file startup work.
SESSION_BATCHES = 2
# Marker lines a session process prints for the parent (see prepare).
DONE, FAILED = '@@route-done ', '@@route-failed '
# Each AssetRipper session gets its own Python process. With threads, the client side of all sessions
# (HTTP parsing, JSON, file writes: about as much CPU as AssetRipper itself) shared one interpreter lock.
# HKPSP_ROUTE_PROCESSES=0 keeps the threads.
ROUTE_PROCESSES = os.environ.get('HKPSP_ROUTE_PROCESSES', '1') != '0'


def scene_indices(game_data):
    import UnityPy

    settings = next(obj.read_typetree() for obj in UnityPy.load(str(game_data / 'globalgamemanagers')).objects
                    if obj.type.name == 'BuildSettings')
    indices = {}
    for index, path in enumerate(settings['scenes']):
        scene = Path(path.replace('\\', '/')).stem
        if scene in indices:
            raise ValueError(f'Duplicate scene in original build settings: {scene}')
        indices[scene] = index
    return indices


def boss_sources(indices):
    return {scene: tuple(scene + suffix for suffix in ('_boss', '_boss_defeated')
                         if scene + suffix in indices)
            for scene in indices
            if any(scene + suffix in indices for suffix in ('_boss', '_boss_defeated'))}


def with_boss_sources(scenes, sources):
    names = []
    for scene in scenes:
        names.append(scene)
        variants = sources.get(scene, ())
        names.extend((variants,) if isinstance(variants, str) else variants)
    return tuple(dict.fromkeys(name for name in names if name))


def record_additive_level(path, level):
    manifest = json.loads(path.read_text(encoding='utf-8'))
    if manifest.get('additive_level') == level:
        return
    manifest['additive_level'] = level
    pending = path.with_suffix('.tmp')
    pending.write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    pending.replace(path)


def route_scenes():
    itinerary = census_itinerary(ROOT / 'tools/psp/route-itinerary.md')
    return tuple(dict.fromkeys(scene for rows in itinerary.values() for scene, status in rows
                               if (status != 'U' or scene in DREAM_SCENES) and scene != 'Tutorial_01'))


def prepare_false_knight_assets(game_data):
    packages = ROOT / '_private/tools/boss-python'
    effects = lambda _client, output: extract_false_knight_effects.extract(
        SimpleNamespace(source=game_data, output=output, packages=packages))
    audio = lambda _client, output: convert_false_knight_audio.extract(output, packages, game_data)
    publish_exports(None, ROOT / '_private/research', (('false-knight-effects', 'manifest.json', effects),))
    publish_exports(None, ROOT / '_private/converted/false-knight-audio',
                    (('source', 'source-hashes.json', audio),))
    destination = ROOT / '_private/false-knight-source-art'

    def source_art(_client, output):
        with tempfile.TemporaryDirectory(prefix='false-knight-build-', dir=output.parent) as temporary:
            arguments = SimpleNamespace(source=game_data, output=Path(temporary),
                packages=packages, tex3ds=Path(TEX3DS_EXE),
                scale=1, snapshot=None, save_snapshot=output, effects=None, false_knight_only=True)
            convert_crossroads_bosses.convert(arguments)

    publish_exports(None, destination, (('fullres', 'manifest.json', source_art),))


def prepare_gate_room(client, primary, target, owners):
    if target.resolve() != target:
        raise ValueError(f'Gate room export must stay within this checkout: {target}')
    if (target / 'visuals/tk2d/manifest.json').is_file():
        return
    if target.exists():
        raise ValueError(f'Incomplete gate room export already exists: {target}')
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.gate-room-', dir=target.parent) as temporary:
        pending = Path(temporary) / target.name
        recover_gate_art(client, primary / 'visuals', pending, owners=owners)
        if not (pending / 'visuals/tk2d/manifest.json').is_file():
            raise ValueError(f'Gate room export did not recover authored owners: {target}')
        pending.rename(target)


def prepare_route_resources(executable, game_data, scenes):
    research = ROOT / '_private/research'
    resources = []
    if 'Crossroads_33' in scenes and not (research / 'cornifer/cornifer-map.json').is_file():
        resources.append((64, ('cornifer', 'cornifer-map.json', extract_cornifer.extract)))
    if 'RestingGrounds_09' in scenes and not (research / 'stag-stations/stag-map.json').is_file():
        resources.append((9, ('stag-stations', 'stag-map.json', extract_stag.extract_loaded)))
    if resources:
        with game_session(executable, game_data, [level for level, _ in resources], 'assetripper-route-resources.log') as client:
            publish_exports(client, research, tuple(row for _, row in resources))


def prepare(executable, game_data, scenes, jobs=1, batch=BATCH, session_group=None, out=None):
    # out: a checkout-local folder for scenes the shared research folder must not get
    # (2026-12-06: Tutorial_01 for the room-FSM table, into _private/converted-psp/route-scenes-source).
    output = Path(out).absolute() if out else ROOT / '_private/research/crossroads-scenes'
    if output.resolve() != output:
        raise ValueError(f'Route exports require a checkout-local research directory: {output}')
    indices = scene_indices(game_data)
    source_only = {source for variants in boss_sources(indices).values() for source in variants}
    missing = set(scenes) - indices.keys()
    if missing:
        raise ValueError(f'Rooms absent from original build settings: {", ".join(sorted(missing))}')
    if session_group is None:
        prepare_route_resources(executable, game_data, scenes)

    def source_done(scene):
        root = output / scene
        terrain = read_json_object(root / 'terrain/terrain-map.json')
        visuals = read_json_object(root / 'visuals/room-visuals-map.json')
        return (valid_terrain_header(terrain, scene) and source_assets_present(terrain, root / 'terrain')
                and valid_visual_header(visuals, scene) and source_assets_present(visuals, root / 'visuals')
                and visuals.get('additive_level') == f'level{indices[scene]}')

    def locate(scene):
        canonical = (Path('_private/converted-psp/route-scenes-source') / scene
                     if scene in DREAM_SCENES else scene_source(scene))
        # These rooms have dedicated source roots whose directory still has
        # the authored scene name. Gate-specific variant rooms retain their
        # separate recovery step after the primary export.
        room_root = output if out else (ROOT / canonical.parent if canonical.name == scene else output)
        target = room_root / scene
        if target.resolve() != target:
            raise ValueError(f'Route scene output is linked outside its expected path: {target}')
        owners = GATE_OWNERS.get(scene)
        variant = ROOT / canonical
        recover_gate = bool(owners) and not (variant / 'visuals/tk2d/manifest.json').is_file()
        return room_root, target, owners, variant, already_exported(target), recover_gate

    def needs_session(scene):
        if scene in source_only:
            return not source_done(scene)
        _, _, _, _, complete, recover_gate = locate(scene)
        return not complete or recover_gate

    def export_in(client, scene):
        if scene in source_only:
            root = output / scene
            if root.resolve() != root or any((root / part).resolve() != root / part for part in ('terrain', 'visuals')):
                raise ValueError(f'Additive scene output is linked outside its expected path: {root}')
            level = f'level{indices[scene]}'
            terrain = read_json_object(root / 'terrain/terrain-map.json')
            if not (valid_terrain_header(terrain, scene) and source_assets_present(terrain, root / 'terrain')):
                extract_terrain(client, root / 'terrain', level, scene)
            visuals = read_json_object(root / 'visuals/room-visuals-map.json')
            if not (valid_visual_header(visuals, scene) and source_assets_present(visuals, root / 'visuals')):
                extract_visuals(client, root / 'visuals', level, scene)
            record_additive_level(root / 'visuals/room-visuals-map.json', level)
            if not source_done(scene):
                raise ValueError(f'Additive scene export is incomplete: {root}')
            return
        room_root, target, owners, variant, complete, recover_gate = locate(scene)
        print(f'{scene}: preparing level{indices[scene]}', flush=True)
        if not complete:
            extract(client, scene, indices[scene], room_root)
        if recover_gate:
            prepare_gate_room(client, target, variant, owners)
        if not already_exported(target):
            raise ValueError(f'Scene export is incomplete: {target}')

    def needs_finish(scene):
        return scene == 'Crossroads_10'

    def finish(scene):
        if not needs_finish(scene):
            return
        target = locate(scene)[1]
        additive = target / export_steam_false_knight.SNAPSHOT
        visual_map = target / 'visuals/level48/room-visuals-map.json'
        if not additive.is_file() or not visual_map.is_file():
            with game_session(executable, game_data, 48, 'assetripper-false-knight.log') as client:
                export_steam_false_knight.prepare(client, game_data, target)
        prepare_false_knight_assets(game_data)

    if session_group is not None:
        # One session's rooms, run in its own process by the parent below; finish() and reports stay there.
        with game_session(executable, game_data, [indices[scene] for scene in session_group],
                          f'assetripper-{session_group[0]}.log') as client:
            client.search = cache(client.search)
            client.request = lru_cache(maxsize=8192)(client.request)
            for scene in session_group:
                try:
                    export_in(client, scene)
                except Exception as error:
                    print(f'{FAILED}{scene} {error!r}', flush=True)
                    continue
                print(f'{DONE}{scene}', flush=True)
        return

    # '[n/N]' lines let the player builder show this step's percentage (issue #2).
    finished = [0]
    lock = threading.Lock()
    failures = {}
    # One thread packs finished rooms while AssetRipper sessions export the next ones (tools/export_pack.py).
    packer = ThreadPoolExecutor(max_workers=1)

    def pack(scene):
        if scene in source_only:
            return
        target = locate(scene)[1]
        if target.parent != output:
            return
        try:
            if not export_pack.prebuild(target):
                print(f'{scene}: export pack skipped', flush=True)
        except OSError as error:  # Only a cache: the converters build or bypass it.
            print(f'{scene}: export pack skipped ({error})', flush=True)
        try:  # Also only a cache, read by the package step's White Wave search (white_wave_index.py).
            white_wave_index.write(target / 'visuals')
        except OSError as error:
            print(f'{scene}: White Wave index skipped ({error})', flush=True)

    def report(scene, error=None):
        with lock:
            if error is not None:
                failures[scene] = error
                print(f'{scene}: FAILED {error!r}', flush=True)
                return
            finished[0] += 1
            print(f'[{finished[0]}/{len(scenes)}] {scene}: finished', flush=True)
        if ROUTE_PACKING:
            packer.submit(pack, scene)

    def done_without_session(scene):
        try:
            print(f'{scene}: existing export', flush=True)
            finish(scene)
        except Exception as error:
            return report(scene, error)
        report(scene)

    # Every AssetRipper session loads ~1.2 GB of shared game files (resources.assets,
    # sharedassets0/1) before the room's own level; a session per room spent most of a
    # 2-core Colab's time reloading them. A session now loads a batch of rooms and exports
    # them one by one (24 rooms on 2 cores: 660 s with a session per room, 209 s with 4 sessions of 6 rooms).
    # Every room still writes only its own directory, so a rerun resumes per room.
    pending = deque()
    for scene in scenes:
        if needs_session(scene):
            pending.append(scene)
        else:
            done_without_session(scene)

    def worker():
        while True:
            with lock:
                group = [pending.popleft() for _ in range(min(batch * SESSION_BATCHES, len(pending)))]
            if not group:
                return
            if ROUTE_PROCESSES:
                run_group_process(group)
                continue
            left = list(group)
            try:
                with game_session(executable, game_data, [indices[scene] for scene in group],
                                  f'assetripper-{group[0]}.log') as client:
                    client.search = cache(client.search)
                    client.request = lru_cache(maxsize=8192)(client.request)
                    for scene in group:
                        left.remove(scene)
                        try:
                            export_in(client, scene)
                        except Exception as error:  # Report every failed room, not just the first.
                            report(scene, error)
                            continue
                        try:
                            finish(scene)
                        except Exception as error:
                            report(scene, error)
                            continue
                        report(scene)
            except Exception as error:  # The session itself failed: its remaining rooms did not export.
                for scene in left:
                    report(scene, error)

    def run_group_process(group):
        command = [sys.executable, '-I', str(Path(__file__).resolve()), '--assetripper', str(executable),
                   '--game-data', str(game_data), '--session-group', ','.join(group)] + (['--out', str(output)] if out else [])
        outcome = {}
        try:
            with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                  encoding='utf-8', errors='replace') as process:
                for line in process.stdout:
                    line = line.rstrip('\n')
                    if line.startswith(DONE):
                        scene = line[len(DONE):]
                        if scene in group and scene not in outcome:
                            outcome[scene] = None
                            if ROUTE_PACKING and not needs_finish(scene):
                                report(scene)
                    elif line.startswith(FAILED):
                        scene, _, error = line[len(FAILED):].partition(' ')
                        outcome[scene] = error
                    else:
                        print(line, flush=True)
            code = process.returncode
        except OSError as error:
            code = repr(error)
        for scene in group:
            if scene not in outcome:  # The session itself failed: its remaining rooms did not export.
                report(scene, RuntimeError(f'AssetRipper session process failed ({code})'))
            elif outcome[scene] is not None:
                report(scene, RuntimeError(outcome[scene]))
            elif not ROUTE_PACKING or needs_finish(scene):
                try:
                    finish(scene)
                except Exception as error:
                    report(scene, error)
                    continue
                report(scene)

    def run_sessions():
        workers = max(1, min(jobs, len(pending) and -(-len(pending) // batch)))
        if workers == 1:
            worker()
        else:
            with ThreadPoolExecutor(max_workers=workers) as pool:
                for future in [pool.submit(worker) for _ in range(workers)]:
                    future.result()

    run_sessions()
    # 2026-11-30 Colab-like build: one AssetRipper session stopped answering (ConnectionRefusedError)
    # and all 6 rooms of its batch failed, while the other 353 rooms exported. Failed rooms get one more
    # try in fresh sessions; a room that fails again is reported as before.
    if failures:
        retry = sorted(failures)
        print(f'Retrying {len(retry)} failed room(s) in new AssetRipper sessions: {", ".join(retry)}', flush=True)
        failures.clear()
        pending.extend(scene for scene in retry if needs_session(scene))
        for scene in retry:
            if scene not in pending:
                done_without_session(scene)
        run_sessions()
    # Packing must not hold up the route step. On Linux it keeps pace with the exports (2026-11-30:
    # next step 10 s after the last room). On Windows with Defender scanning every small file it took
    # about 70 s per room (2026-12-01 test PC: 81 of 355 packs 70 min after the last export), so rooms
    # still queued are left to the converters, which build or bypass a missing pack as before.
    packer.shutdown(wait=True, cancel_futures=True)
    if failures:
        raise RuntimeError(f'{len(failures)} scene exports failed: {", ".join(sorted(failures))}')


def all_rooms():
    """Every PSP room (tools/psp/all-rooms.txt) plus the route's dream scenes."""
    listed = [line.strip() for line in (ROOT / 'tools/psp/all-rooms.txt').read_text(encoding='utf-8').splitlines()
              if line.strip() and not line.startswith('#')]
    return tuple(dict.fromkeys(scene for scene in (*listed, *route_scenes()) if scene != 'Tutorial_01'))


if __name__ == '__main__':
    # Worker lines are relayed as read (UTF-8); a cp1251/cp1252 pipe to the builder must not stop the export.
    sys.stdout.reconfigure(errors='replace')
    parser = argparse.ArgumentParser(description=__doc__)
    listing = '--list-rooms' in sys.argv
    parser.add_argument('--assetripper', type=Path, required=not listing)
    parser.add_argument('--game-data', type=Path, required=not listing)
    parser.add_argument('--scene', action='append', help='Limit extraction to the named scene, repeatable')
    parser.add_argument('--all-rooms', action='store_true', help='Export every PSP room, not only the route')
    parser.add_argument('--jobs', type=int, default=1, help='AssetRipper sessions at once')
    parser.add_argument('--batch', type=int, default=BATCH, help='Rooms one AssetRipper session exports')
    parser.add_argument('--list-rooms', action='store_true', help='Print every packaged room and exit')
    parser.add_argument('--session-group', help=argparse.SUPPRESS)
    parser.add_argument('--out', type=Path, help='checkout-local scene output folder instead of the research folder')
    args = parser.parse_args()
    if args.session_group:
        group = tuple(args.session_group.split(','))
        prepare(args.assetripper, args.game_data, group, session_group=group, out=args.out)
        raise SystemExit(0)
    if args.list_rooms:
        print(chr(10).join(('Tutorial_01', *all_rooms())))
        raise SystemExit(0)
    scenes = args.scene or (all_rooms() if args.all_rooms else route_scenes())
    # Source-only scenes that a room's conversion reads but that are not rooms.
    scenes = with_boss_sources(scenes, boss_sources(scene_indices(args.game_data)))
    prepare(args.assetripper, args.game_data, scenes, max(1, args.jobs), max(1, args.batch), out=args.out)
