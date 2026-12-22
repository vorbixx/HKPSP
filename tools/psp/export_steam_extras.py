"""Run the remaining source exporters against the Steam files.

The base and route exports cover the hero, HUD, title and room scenes. The
converters also read about eighty smaller research snapshots (bosses, enemies,
effects, obstacles). Each was produced by its own exporter in `tools/`; this
module runs them in order after the route export so a fresh checkout needs no
prepared `_private` tree. A job that finished leaves a stamp, so a failed build
resumes with the remaining jobs.

Job kinds:
- `unitypy`: reads `_private/original` directly.
- `session`: needs an AssetRipper session with the listed scenes loaded; the
  driver starts it on the port the exporter expects.
- `isolated`: the exporter starts its own AssetRipper (`HKPSP_ASSETRIPPER`).
"""
import argparse
from dataclasses import dataclass, field
from hashlib import sha256
import os
import re
import tempfile
import shutil
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/psp'))
sys.path.insert(0, str(ROOT / 'tools'))
from export_steam_base import game_session

DEFAULT_PORT = 58291  # assetripper_client.Client() default


@dataclass(frozen=True)
class Job:
    name: str
    kind: str
    command: tuple
    scenes: tuple = field(default=())
    port: int = DEFAULT_PORT
    # Output folders the script only writes from scratch; removed before every run of the job.
    fresh: tuple = field(default=())


def session(name, script, *args, scenes=('Tutorial_01',), port=DEFAULT_PORT, fresh=()):
    return Job(name, 'session', (script, *args), tuple(scenes), port, tuple(fresh))


def unitypy(name, script, *args):
    return Job(name, 'unitypy', (script, *args))


def isolated(name, script, *args):
    return Job(name, 'isolated', (script, *args))


# Rooms whose hazard respawn markers the scene rules read.
HAZARD_SCENES = ('Crossroads_11_alt', 'Fungus1_01', 'Fungus1_02', 'Fungus1_03', 'Fungus1_04', 'Fungus1_06',
                 'Fungus1_07', 'Fungus1_17')

# Private room copies made by tools/fill_room_export.py (scene, level, copy under _private/minimum-obstacles).
ROOM_COPIES = (
    ('Cliffs_02', 'level231', 'cliffs-02-room'),
    ('Crossroads_01', 'level37', 'crossroads-01-room'),
    ('Crossroads_04', 'level40', 'crossroads-04-room'),
    ('Crossroads_14', 'level53', 'crossroads-14-room'),
    ('Crossroads_42', 'level71', 'crossroads-42-room'),
    ('Deepnest_10', 'level282', 'deepnest-10-room'),
    ('Deepnest_39', 'level297', 'deepnest-39-room'),
    ('Deepnest_East_14', 'level318', 'deepnest-east-14-room'),
    ('Fungus1_15', 'level144', 'fungus1-15-room'),
    ('Fungus1_26', 'level154', 'fungus1-26-room'),
    ('Fungus1_34', 'level160', 'fungus1-34-room'),
    ('Fungus2_04', 'level168', 'fungus2-04-room'),
    ('Fungus2_05', 'level169', 'fungus2-05-room'),
    ('Fungus3_44', 'level222', 'fungus3-44-room'),
    ('Fungus3_47', 'level223', 'fungus3-47-room'),
    ('Fungus3_48', 'level224', 'fungus3-48-room'),
    ('Mines_28', 'level267', 'mines-28-room'),
    ('RestingGrounds_12', 'level246', 'restinggrounds-12-room'),
    ('Room_Bretta', 'level25', 'room-bretta-room'),
    ('Room_Bretta_Basement', 'level26', 'room-bretta-basement-room'),
    ('Room_Sly_Storeroom', 'level18', 'room-sly-storeroom-room'),
    ('Room_shop', 'level17', 'room-shop-room'),
    ('Ruins1_04', 'level91', 'ruins1-04-room'),
    ('Ruins2_04', 'level116', 'ruins2-04-room'),
    ('Town', 'level7', 'town-room'),
    ('Waterways_07', 'level357', 'waterways-07-room'),
    # Rooms with Moss Walker / Maskfly / Mosquito FSMs (tools/eastern_rooms.py, 2026-12-06).
    ('Fungus1_01', 'level128', 'fungus1-01-room'),
    ('Fungus1_03', 'level131', 'fungus1-03-room'),
    ('Fungus1_05', 'level134', 'fungus1-05-room'),
    ('Fungus1_06', 'level135', 'fungus1-06-room'),
    ('Fungus1_07', 'level136', 'fungus1-07-room'),
    ('Fungus1_10', 'level139', 'fungus1-10-room'),
    ('Fungus1_11', 'level140', 'fungus1-11-room'),
    ('Fungus1_12', 'level141', 'fungus1-12-room'),
    ('Fungus1_13', 'level142', 'fungus1-13-room'),
    ('Fungus1_17', 'level146', 'fungus1-17-room'),
    ('Fungus1_19', 'level147', 'fungus1-19-room'),
    ('Fungus1_21', 'level149', 'fungus1-21-room'),
    ('Fungus1_22', 'level150', 'fungus1-22-room'),
    ('Fungus1_23', 'level151', 'fungus1-23-room'),
    ('Fungus1_24', 'level152', 'fungus1-24-room'),
    ('Fungus1_29', 'level156', 'fungus1-29-room'),
    # Fungus1_31 is also a Toll Gate room: the route export already staged fungus1-31-gate-room with the gate
    # art, so the fill adds the missing children into that copy instead of replacing it (2026-12-08: a
    # second, art-less fungus1-31-room took over the room and its gates lost their texture).
    ('Fungus1_31', 'level158', 'fungus1-31-gate-room'),
    ('Fungus1_32', 'level159', 'fungus1-32-room'),
    ('Fungus1_36', 'level162', 'fungus1-36-room'),
    ('Fungus3_40', 'level220', 'fungus3-40-room'),
    ('Deepnest_43', 'level301', 'deepnest-43-room'),
    ('Room_Fungus_Shaman', 'level27', 'room-fungus-shaman-room'),
)
# Room FSM supplements (script, scene, level, extra arguments), run in this order.
ROOM_SUPPLEMENTS = (
    ('supplement_inactive_sprites', 'Crossroads_14', 'level53', ()),
    ('supplement_inactive_sprites', 'Fungus2_05', 'level169', ()),
    ('supplement_inactive_sprites', 'Fungus2_17', 'level182', ()),
    ('supplement_inactive_sprites', 'Room_ruinhouse', 'level20', ()),
    ('supplement_sprite_animators', 'Crossroads_ShamanTemple', 'level76', ()),
    ('supplement_sprite_animators', 'Fungus2_05', 'level169', ()),
    ('supplement_sprite_animators', 'Fungus2_17', 'level182', ()),
    ('supplement_spawn_prefabs', 'Crossroads_ShamanTemple', 'level76', ()),
    # The FSM templates the temple's FSMs reference (after the spawn prefabs, which write level76-externals.json).
    ('export_fsm_templates', 'Crossroads_ShamanTemple', 'level76', ('sharedassets19.assets-88', 'sharedassets27.assets-775', 'sharedassets27.assets-776', 'sharedassets37.assets-138', 'sharedassets6.assets-1063', 'sharedassets6.assets-1064', 'sharedassets6.assets-1065', 'sharedassets6.assets-1066', 'sharedassets6.assets-1069', 'sharedassets6.assets-1071', 'sharedassets6.assets-1072', 'sharedassets6.assets-1073', 'sharedassets6.assets-1076', 'sharedassets66.assets-14', 'sharedassets7.assets-641', 'sharedassets7.assets-648', 'sharedassets76.assets-99')),
    ('supplement_spawn_prefabs', 'Fungus2_04', 'level168', ()),
    ('export_room_fsm_actor_art', 'Fungus2_04', 'level168', ('level168-172.json', 'level168-683.json', 'level168-926.json')),
    ('supplement_fsm_animators', 'Crossroads_ShamanTemple', 'level76', ()),
    ('supplement_fsm_animators', 'Crossroads_ShamanTemple', 'level76', ('--clips-only',)),
    ('supplement_fsm_animators', 'Crossroads_42', 'level71', ()),
    ('supplement_fsm_animators', 'Fungus2_04', 'level168', ()),
    ('supplement_fsm_animators', 'Fungus2_05', 'level169', ()),
    ('supplement_fsm_animators', 'Crossroads_06', 'level42', ()),
    ('supplement_fsm_animators', 'Room_ruinhouse', 'level20', ()),
    ('supplement_fsm_animators', 'Fungus3_02', 'level198', ()),
    ('supplement_fsm_animators', 'Fungus3_archive', 'level227', ()),
)

JOBS = (
    # Tutorial_01 (level6) session: ambient, decor, plants, map and events.
    session('ambient-particles', 'tools/extract_ambient_particles.py'),
    *(session(f'fungus-particles-zone{zone}', 'tools/extract_ambient_particles.py', '--zone', str(zone),
              '--output', f'_private/fungus-particles/zone{zone}') for zone in (6, 7, 8, 9)),
    session('deepnest-ambient-particles', 'tools/psp/export_deepnest_ambient.py', '--port', '{port}'),
    session('conditional-events', 'tools/extract_conditional_events.py', '--port', '{port}'),
    session('decor-effects', 'tools/extract_decor_effects.py', '--port', '{port}',
            scenes=('Tutorial_01', 'Menu_Title'), fresh=('_private/research/decor-effects',)),
    session('initial-fall', 'tools/extract_initial_fall.py'),
    session('bottom-map', 'tools/extract_map.py'),
    # Greenpath, Fungal Wastes, Ancient Basin and Deepnest map pieces (tools/psp/transcode_map.py).
    session('npc-regional-map', 'tools/extract_map.py', '--regional'),
    session('opening-blanker', 'tools/extract_opening_blanker.py'),
    session('plants', 'tools/extract_plants.py', '--port', '{port}'),
    session('plant-effects', 'tools/extract_plant_effects.py', '--port', '{port}'),
    unitypy('plant-dependencies', 'tools/analyze_plants.py'),
    session('grass-artwork-source', 'tools/psp/export_grass_source.py', '--port', '{port}'),
    session('room-dynamics', 'tools/extract_room_dynamics.py'),
    session('tutorial-borders', 'tools/psp/export_tutorial_borders.py', '--port', '{port}'),
    session('breakable-owner-effects', 'tools/breakable_owner_effects.py', '--extract', '--port', '{port}',
            fresh=('_private/research/breakable-owner-effects-v2',)),
    # The crumble export reads the breakable owner manifest above.
    session('collapse-crumble', 'tools/extract_room_dynamics.py', '--crumble'),
    *(session(f'decor-research-{group}', 'tools/restore_decor_research.py', '--only', group,
              '--port', '{port}') for group in ('grass', 'door', 'contact')),
    # Quest owners and enemies in their own rooms.
    session('sly-quest-art', 'tools/world_quest_art.py', '--quest', 'sly', '--extract', '--port', '{port}',
            scenes=('Room_ruinhouse',)),
    session('bretta-quest-art', 'tools/world_quest_art.py', '--quest', 'bretta', '--extract',
            '--port', '{port}', scenes=('Fungus2_23',)),
    session('crossroads-enemies-a', 'tools/restore_crossroads_enemy_research.py', '--only', 'enemy-a',
            '--source', '_private/original/Hollow Knight/hollow_knight_Data', '--port', '{port}',
            scenes=('Crossroads_01', 'Crossroads_07', 'Crossroads_04', 'Crossroads_19')),
    session('crossroads-enemies-b', 'tools/restore_crossroads_enemy_research.py', '--only', 'enemy-b',
            '--source', '_private/original/Hollow Knight/hollow_knight_Data', '--port', '{port}',
            scenes=('Crossroads_01', 'Crossroads_04', 'Crossroads_13', 'Crossroads_19')),
    session('crossroads-enemies-c', 'tools/psp/export_crossroads_enemies_c.py', '--port', '{port}',
            scenes=(40, 45, 50, 57, 59, 65)),
    session('mantis-gate-art', 'tools/psp/export_mantis_gate_art.py', '--port', '{port}', scenes=('Fungus2_04',)),
    # Obstacles whose exporters start their own isolated session.
    isolated('city-crest-source', 'tools/extract_city_crest_respawn.py'),
    isolated('city-crest-slam-art', 'tools/extract_city_crest_slam_art.py'),
    isolated('city-lift-art', 'tools/extract_city_lift_art.py'),
    *(isolated(f'respawn-markers-{scene}', 'tools/extract_hazard_respawns.py', '--scene', scene)
      for scene in HAZARD_SCENES),
    # The Crossroads_16 scene rule reads its markers from the route source tree.
    isolated('respawn-markers-Crossroads_16', 'tools/extract_hazard_respawns.py', '--scene', 'Crossroads_16',
             '--output', '_private/converted-psp/route-scenes-source/Crossroads_16-markers'),
    isolated('mantis-18-room', 'tools/extract_mantis_gate_room.py'),
    isolated('ruins-gate-room', 'tools/extract_ruins_gate_art.py', '--scene', 'Ruins1_05b'),
    isolated('ruins-gate-05-room', 'tools/extract_ruins_gate_art.py', '--scene', 'Ruins1_05'),
    isolated('ruins-gate-05c-room', 'tools/extract_ruins_gate_art.py', '--scene', 'Ruins1_05c'),
    isolated('stag-station-art', 'tools/extract_stag_station_art.py', '--scene', 'Crossroads_47'),
    isolated('resting-station-art', 'tools/extract_stag_station_art.py', '--scene', 'RestingGrounds_09'),
    isolated('town-lever-feedback', 'tools/extract_town_lever_feedback.py'),
    isolated('waterways-art', 'tools/extract_waterways_art.py'),
    isolated('town-art', 'tools/extract_world_lift.py'),
    isolated('switch-art', 'tools/extract_world_switch_session.py'),
    # Bosses, obstacles and effects read directly with UnityPy.
    unitypy('ambient-particle-mesh', 'tools/extract_ambient_particles.py', '--mesh-only'),
    unitypy('resting-station-feedback', 'tools/extract_stag_feedback.py'),
    unitypy('city-crest-audio', 'tools/extract_city_crest_audio.py'),
    unitypy('city-crest-effects', 'tools/extract_city_crest_effects.py'),
    unitypy('city-crest-rocks', 'tools/extract_city_crest_effects.py', '--rocks'),
    unitypy('mantis-scenery', 'tools/extract_mantis_scenery.py'),
    unitypy('lantern-glow', 'tools/export_lantern_glow.py'),
    unitypy('hornet-protector', 'tools/export_hornet_source.py'),
    unitypy('battle-enemies', 'tools/export_battle_enemies.py'),
    # FSM templates the room FSMs run (conversations, inspect, benches, Geo Rocks): read by scene conversion.
    unitypy('fsm-templates', 'tools/psp/export_fsm_templates_unitypy.py'),
    unitypy('shaman-pillar-feedback', 'tools/psp/export_shaman_pillar.py'),
    unitypy('sly-shop-icons', 'tools/psp/export_sly_shop_icons.py'),
    # English sheets (the text pack) and Russian sheets and fonts (font fallback).
    unitypy('language-sources', 'tools/psp/export_language_sources.py'),
    *(unitypy(f'watcher-source-{scene}', 'tools/export_watcher_source.py', '--scene', scene)
      for scene in ('level113', 'level115')),
    unitypy('watcher-art', 'tools/convert_watcher_art.py', '--extract'),
    unitypy('broken-vessel-source', 'tools/export_broken_vessel_source.py'),
    unitypy('broken-vessel-art', 'tools/convert_broken_vessel_art.py', '--extract'),
    *(unitypy(f'uumuu-source-{scene}', 'tools/export_uumuu_source.py', '--scene', scene)
      for scene in ('level223', 'level228', 'level229', 'level402', 'level403')),
    *(unitypy(f'uumuu-prefab-{prefab}', 'tools/export_uumuu_source.py', '--prefab', prefab)
      for prefab in ('zap', 'corpse')),
    # The Monomon art and mask exporters read the Uumuu scene sources above.
    unitypy('monomon-guardian-art', 'tools/convert_monomon_art.py', '--extract'),
    unitypy('monomon-archive-art', 'tools/convert_monomon_art.py', '--extract', '--archive'),
    unitypy('monomon-mask', 'tools/convert_monomon_mask.py', '--extract'),
    unitypy('monomon-presentation', 'tools/convert_monomon_presentation.py', '--extract'),
    unitypy('uumuu-audio', 'tools/convert_uumuu_audio.py', '--extract'),
    unitypy('uumuu-body-art', 'tools/convert_uumuu_body_art.py', '--extract'),
    unitypy('uumuu-effects-art', 'tools/convert_uumuu_effects_art.py', '--extract'),
    unitypy('uumuu-gate-art', 'tools/convert_uumuu_gate_art.py', '--extract'),
    unitypy('uumuu-quirrel-art', 'tools/convert_uumuu_quirrel_art.py', '--extract'),
    unitypy('crossroads-bosses', 'tools/convert_crossroads_bosses.py', '--named-clips-only',
            '--save-snapshot', '_private/research/crossroads-bosses'),
    unitypy('dung-defender', 'tools/convert_dung_defender.py', '--save-snapshot', '_private/research/dung-defender'),
    unitypy('greenpath-enemies', 'tools/convert_greenpath_enemies.py', '--extract', '--no-romfs-copy'),
    # Room FSM inputs (v0.3). The Knight's and the global prefabs' FSMs, one AssetRipper session each.
    isolated('knight-fsms-source', 'tools/export_knight_fsms.py'),
    isolated('global-fsms-source', 'tools/export_global_fsms.py'),
    # Private room copies (eastern_rooms.scene_source): the shared export plus the child Transforms it lacks,
    # filled from the original level. They must exist before the supplements below write into them.
    *(unitypy(f'room-copy-{scene}', 'tools/fill_room_export.py', scene, level, copy,
              *(('--into-existing',) if copy.endswith('-gate-room') else ()))
      for scene, level, copy in ROOM_COPIES),
    # Every other room-FSM room whose shared export misses child Transforms (2026-12-10: the player v0.3.2 package
    # lacked them in 228 rooms, so FSM points such as Run Check / Wall Check and the enemies' particle emitters were
    # missing; the developer data had them from this same tool).
    unitypy('room-copies-all', 'tools/fill_all_rooms.py'),
    # The filled rooms name FSM templates the fixed key list lacks (77 rooms failed on them, nightly 2026-12-20).
    unitypy('fsm-templates-rooms', 'tools/psp/export_fsm_templates_unitypy.py',
            '--discover', '_private/research/crossroads-scenes'),
    # Supplements the room FSMs need, in the order the room FSM tools require: sprites and spawn prefabs,
    # then actor art, then the clips the FSMs play.
    # tk2d meshes of the FSM-owned objects (Snail Shamans, Colosseum cages): the animator supplements read them.
    unitypy('room-tk2d', 'tools/psp/export_room_supplements.py', 'tk2d'),
    *(isolated(f'{script}-{scene}' + ('-clips' if '--clips-only' in extra else ''), f'tools/{script}.py', f'{scene}:{level}', *extra)
      for script, scene, level, extra in ROOM_SUPPLEMENTS),
    # Prefabs the room FSMs spawn (spits, shots, spawned enemies), every listed room, after the AssetRipper ones.
    unitypy('room-prefabs', 'tools/psp/export_room_supplements.py', 'prefabs'),
    # FSM owners the supplements above brought without their GameObject and Transform (Crossroads_06 Pop 263, a torch's
    # Fire_pop spawn point): fill their chains, or tools/psp/export_room_objects.py places them at (0,0). 2,135 such
    # rows in the v0.3.2 package (2026-12-11). Runs again because the first pass precedes the supplements.
    unitypy('room-fsm-owners', 'tools/fill_all_rooms.py'),
)


# Older exporters read the game from these private input folders. They become
# junctions to the same read-only game data instead of copies.
LEGACY_INPUTS = ('_private/analysis-input/hollow_knight_Data',
                 '_private/converted/research-input/hollow_knight_Data')


def link_legacy_inputs(game_data):
    target = game_data.resolve(strict=True)
    for relative in LEGACY_INPUTS:
        link = ROOT / relative
        # A junction made by another Windows account is an untrusted mount point on Windows 11 24H2
        # (WinError 448, test PC 2026-11-27): exists() raises or the folder cannot be listed. Recreate
        # only the link for this account; the game files it points at are never touched.
        try:
            if link.exists():
                next(link.iterdir(), None)
                continue
        except OSError:
            print(f'Recreating the link to the game data for this account: {link}', flush=True)
            os.rmdir(link)
        if os.path.lexists(link):
            os.rmdir(link)
        link.parent.mkdir(parents=True, exist_ok=True)
        try:
            if os.name == 'nt':
                # A junction needs no Developer Mode or administrator rights.
                import _winapi
                _winapi.CreateJunction(str(target), str(link))
            else:
                link.symlink_to(target, target_is_directory=True)
        except OSError as error:
            # Issue #4: an exFAT/FAT32 build drive has no junctions or symlinks (WinError 1). Copy the
            # game data instead; the exporters only read it.
            print(f'Cannot link {link} to the game data ({error}); copying it instead.', flush=True)
            if os.path.lexists(link):
                os.rmdir(link)
            need = sum(f.stat().st_size for f in target.rglob('*') if f.is_file())
            free = shutil.disk_usage(link.parent).free
            if free < need:
                raise SystemExit(f'Copying the game data to {link} needs {need} bytes; {free} are free.')
            pending = link.with_name(link.name + '.copying')
            shutil.rmtree(pending, ignore_errors=True)
            shutil.copytree(target, pending)
            pending.rename(link)


def scene_levels(game_data, scenes):
    from export_steam_route import scene_indices
    indices = scene_indices(game_data)
    # Scene names resolve through the build settings; integers are level indices.
    return tuple(scene if isinstance(scene, int) else indices[scene] for scene in scenes)


def mirror_mantis_scenery():
    """Give the Fungus2_15 gate room its level180 arena scenery.

    The route export copies Fungus2_15 into _private/minimum-obstacles/mantis-15-room before
    the mantis-scenery job writes visuals/level180 into the research scene, and scene-Fungus2_15
    reads level180 from the gate room (eastern_rooms.scene_source). Without this copy the player
    build stopped at scene-Fungus2_15 (FileNotFoundError on level180/room-visuals-map.json)."""
    source = ROOT / '_private/research/crossroads-scenes/Fungus2_15/visuals/level180'
    room = ROOT / '_private/minimum-obstacles/mantis-15-room/visuals'
    target = room / 'level180'
    if not room.is_dir() or not (source / 'room-visuals-map.json').is_file():
        return
    if (target / 'room-visuals-map.json').is_file():
        return
    with tempfile.TemporaryDirectory(prefix='.level180-', dir=room) as temporary:
        pending = Path(temporary) / 'level180'
        shutil.copytree(source, pending)
        if target.exists():
            shutil.rmtree(target)
        pending.rename(target)
    print(f'Copied Mantis arena scenery into {target.relative_to(ROOT)}', flush=True)


def run_job(job, python, environment, log):
    # Same interpreter flags as the regeneration rules: the script folder stays
    # on sys.path for the exporters' sibling imports.
    command = [python, '-E', *(part.replace('{port}', str(job.port)) for part in job.command)]
    print(f'{job.name}: {" ".join(command[2:])}', flush=True)
    # Issue #8: a folder from v0.2.3 had these jobs stamped with Steam's build 1, so v0.2.4 runs them
    # again, and both scripts refuse an existing output folder. A rerun therefore starts them clean.
    research = (ROOT / '_private/research').resolve()
    for relative in job.fresh:
        target = ROOT / relative
        if not target.resolve().is_relative_to(research) or target.resolve() == research:
            raise ValueError(f'{job.name}: fresh output must be a folder under _private/research: {relative}')
        if target.exists():
            shutil.rmtree(target)
            print(f'{job.name}: removed the previous {relative}', flush=True)
    with log.open('ab') as stream:
        stream.write(f'\n== {job.name}: {" ".join(command[2:])}\n'.encode())
        stream.flush()
        return subprocess.run(command, cwd=ROOT, env=environment, stdout=stream,
                              stderr=subprocess.STDOUT).returncode


def export_stamp(job_name, build_id, root):
    stamp = f'build {build_id}\n'
    if job_name == 'fsm-templates-rooms':
        # 2026-12-20: a resumed build kept the old stamp and skipped the improved discovery (prefab templates).
        digest = sha256()
        for name in ('export_fsm_templates_unitypy.py', 'export_room_fsms.py'):
            digest.update(sha256((root / 'tools/psp' / name).read_bytes()).digest())
        return stamp + f'template discovery {digest.hexdigest()}\n'
    if job_name not in ('room-prefabs', 'room-tk2d'):
        return stamp
    if job_name == 'room-tk2d':
        digest = sha256()
        for name in ('psp/export_room_supplements.py', 'psp/export_room_fsms.py',
                     'psp/room_supplements.json', 'extract_room_tk2d.py'):
            digest.update(sha256((root / 'tools' / name).read_bytes()).digest())
        return stamp + f'tk2d exporter {digest.hexdigest()}\n'
    digest = sha256()
    for name in ('export_room_supplements.py', 'room_supplements.json', 'export_room_prefabs.py',
                 'export_room_fsms.py', 'export_room_health.py'):
        digest.update(sha256((root / 'tools/psp' / name).read_bytes()).digest())
    return stamp + f'prefab exporter {digest.hexdigest()}\n'


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--assetripper', type=Path, required=True)
    parser.add_argument('--game-data', type=Path, required=True)
    parser.add_argument('--jobs', type=int, default=int(os.environ.get('HK3DS_REGEN_JOBS', '1')))
    parser.add_argument('--only', nargs='+', help='Run only these job names')
    parser.add_argument('--list', action='store_true')
    args = parser.parse_args(argv)
    if args.list:
        for job in JOBS:
            print(f'{job.name:32} {job.kind:9} {" ".join(map(str, job.command))}')
        return 0
    link_legacy_inputs(args.game_data)
    stamps = ROOT / 'build/psp/steam-build/extras-done'
    stamps.mkdir(parents=True, exist_ok=True)
    log = ROOT / 'build/psp/steam-build/extras.log'
    # HKPSP_ORIGINAL_DATA: the player's game data, for the isolated AssetRipper session tools.
    environment = dict(os.environ, HKPSP_ASSETRIPPER=str(args.assetripper.resolve(strict=True)),
                       HKPSP_ORIGINAL_DATA=str(args.game_data.resolve(strict=True)), HKPSP_STRICT='1',
                       PYTHONIOENCODING='utf-8')
    selected = [job for job in JOBS if not args.only or job.name in args.only]
    unknown = set(args.only or ()) - {job.name for job in JOBS}
    if unknown:
        raise SystemExit(f'Unknown extra export jobs: {sorted(unknown)}')
    failed = []
    # A stamp records the game build ID the job exported from. Issue #7: an earlier run in the same
    # folder, with a Steam manifest saying buildid 1, left sources marked done with build 1, and every
    # later run failed on them. Stamps of another build (or older plain 'ok' stamps) run again.
    manifest = ROOT / '_private/original/appmanifest_367520.acf'
    found = (re.search(r'"buildid"\s+"(\d+)"', manifest.read_text(encoding='utf-8', errors='replace'))
             if manifest.is_file() else None)
    stamp_texts = {job.name: export_stamp(job.name, found.group(1) if found else 'unknown', ROOT)
                   for job in selected}

    def done(job):
        path = stamps / f'{job.name}.ok'
        return path.is_file() and path.read_text(encoding='utf-8', errors='replace') == stamp_texts[job.name]
    pending = [job for job in selected if not done(job)]
    finished = []
    # Group session jobs so each set of scenes is loaded once.
    groups = {}
    for job in pending:
        key = (job.kind, job.scenes, job.port) if job.kind == 'session' else (job.kind, job.name)
        groups.setdefault(key, []).append(job)
    for (kind, *rest), jobs in groups.items():
        def finish(job, code):
            if code:
                failed.append(job.name)
            else:
                (stamps / f'{job.name}.ok').write_text(stamp_texts[job.name], encoding='utf-8')
            finished.append(job.name)
            print(f'[{len(finished)}/{len(pending)}] {job.name}: {"failed" if code else "finished"}', flush=True)
        if kind == 'session':
            levels = scene_levels(args.game_data, jobs[0].scenes)
            try:
                with game_session(args.assetripper, args.game_data, levels,
                                  f'assetripper-extras-{jobs[0].name}.log', port=jobs[0].port) as _client:
                    for job in jobs:
                        finish(job, run_job(job, sys.executable, environment, log))
            except Exception as error:  # A session failure fails only its jobs.
                print(f'Session for {[job.name for job in jobs]} failed: {error}', flush=True)
                failed.extend(job.name for job in jobs if job.name not in failed)
        else:
            for job in jobs:
                command = job
                if job.command == ('tools/fill_all_rooms.py',):
                    command = Job(job.name, job.kind, job.command + (f'--jobs={args.jobs}',), job.scenes, job.port, job.fresh)
                finish(command, run_job(command, sys.executable, environment, log))
    if failed:
        print(f'Failed extra exports ({len(failed)}): {", ".join(failed)}. See {log}.', flush=True)
        return 1
    mirror_mantis_scenery()
    print(f'Extra exports ready: {len(selected)} jobs', flush=True)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
