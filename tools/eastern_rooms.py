"""Eastern room admission and private source ownership.

Indices are zero-based BuildSettings entries from build 22529139. Candidates
are deliberately separate from admitted packages: a catalog entry alone does
not prove that its terrain, artwork or room scripts are supported.
"""
from pathlib import Path

# Recovered exports include camera, border and blur-plane dependencies together.
# The legacy eastern directory predates those exports and must not shadow them.
SOURCE = Path('_private/research/crossroads-scenes')
_ROOT = Path(__file__).resolve().parents[1]
B2_CANDIDATES = {
    'RestingGrounds_07': 242,
    'RestingGrounds_08': 243,
    'RestingGrounds_09': 244,
    'RestingGrounds_10': 245,
    'RestingGrounds_17': 247,
}
# Crossroads_10 is an original-resolution room admission, not an eastern-room export.
NATIVE_RESOLUTION = {'Crossroads_10'}
# Add a candidate only after source export and native-resolution admission.
ADMITTED = {scene: B2_CANDIDATES[scene] for scene in (
    'RestingGrounds_07', 'RestingGrounds_08', 'RestingGrounds_09')}


def filled_name(scene):
    """Private copy name tools/fill_all_rooms.py gives a room (Fungus1_01 -> fungus1-01-room)."""
    return scene.lower().replace('_', '-') + '-room'


def scene_source(scene):
    """Use the complete canonical export for room artwork and dependencies."""
    if scene == 'Grimm_Main_Tent':
        return _ROOT / '_private/converted-psp/route-scenes-source/Grimm_Main_Tent'
    # Dream rooms exported by tools/psp/regen_dream_scenes.py (room_packages.DREAM_SCENES).
    if scene in ('Dream_Nailcollection', 'Dream_Guardian_Hegemol', 'Dream_Guardian_Lurien'):
        return Path('_private/converted-psp/route-scenes-source') / scene
    # Monomon's room: the player builder exports it there too (export_steam_route.py, DREAM_SCENES); a developer tree
    # may hold only the older shared export (nightly 2026-12-20: "missing room visuals" for Dream_Guardian_Monomon).
    if scene == 'Dream_Guardian_Monomon':
        route = Path('_private/converted-psp/route-scenes-source') / scene
        if (Path(__file__).resolve().parents[1] / route / 'visuals').is_dir():
            return route
    # Targeted gate recovery stages a complete room without mutating the shared
    # source export. All converters and validation use this same ownership map.
    obstacle_rooms = {
        'Abyss_19': 'basin-gate-room',
        'Ruins1_05': 'ruins-gate-05-room',
        'Ruins1_05b': 'ruins-gate-room',
        'Ruins1_05c': 'ruins-gate-05c-room',
        'Fungus2_14': 'mantis-14-room',
        'Fungus2_15': 'mantis-15-room',
        'Fungus2_18': 'mantis-18-room',
        'Crossroads_ShamanTemple': 'shaman-gate-room',
        # Toll Gates (tools/room_tk2d_artwork.py FSM_GATES): their art is recovered into a private copy.
        'Fungus1_31': 'fungus1-31-gate-room',
        'Mines_33': 'mines-33-gate-room',
        # Room FSM rooms whose source this checkout supplements (inactive sprites): a private copy, so the
        # shared research export stays untouched.
        'Crossroads_14': 'crossroads-14-room',
        'Fungus2_05': 'fungus2-05-room',
        'Crossroads_42': 'crossroads-42-room',
        # Room_shop: the shared export lacks the door's Prompt Marker and 12 other child Transforms; the private
        # copy fills them from the original level17.
        'Room_shop': 'room-shop-room',
        # Mines_28: same gap (door Prompt Marker); tools/fill_room_export.py Mines_28 level267 mines-28-room.
        'Mines_28': 'mines-28-room',
        # Cliffs_02: 130 child Transforms missing from the shared export (terrain level231-5616 first, 2026-12-05);
        # tools/fill_room_export.py Cliffs_02 level231 cliffs-02-room.
        'Cliffs_02': 'cliffs-02-room',
        # Deepnest_East_14: missing child Transforms (terrain level318-4200, 2026-12-05);
        # tools/fill_room_export.py Deepnest_East_14 level318 deepnest-east-14-room.
        'Deepnest_East_14': 'deepnest-east-14-room',
        # Fungus1_15 / Fungus1_26: missing child Transforms (2026-12-05); tools/fill_room_export.py (level144, level154).
        'Fungus1_15': 'fungus1-15-room',
        'Fungus1_26': 'fungus1-26-room',
        'Fungus1_34': 'fungus1-34-room',  # same gap, level160
        # Fungus1_01 / 07 / 32: missing child Transforms, among them the Moss Walker's Edge / Wall / Ground Range that
        # its FSM finds with FindChild and casts its turn rays from (2026-12-06); fill_room_export.py level128|136|159.
        'Fungus1_01': 'fungus1-01-room',
        'Fungus1_07': 'fungus1-07-room',
        'Fungus1_32': 'fungus1-32-room',
        # Other rooms with Moss Walker / Maskfly / Mosquito FSMs: same gap, fill_room_export.py (2026-12-06).
        'Deepnest_43': 'deepnest-43-room',
        'Fungus1_03': 'fungus1-03-room',
        'Fungus1_05': 'fungus1-05-room',
        'Fungus1_06': 'fungus1-06-room',
        'Fungus1_10': 'fungus1-10-room',
        'Fungus1_11': 'fungus1-11-room',
        'Fungus1_12': 'fungus1-12-room',
        'Fungus1_13': 'fungus1-13-room',
        'Fungus1_17': 'fungus1-17-room',
        'Fungus1_19': 'fungus1-19-room',
        'Fungus1_21': 'fungus1-21-room',
        'Fungus1_22': 'fungus1-22-room',
        'Fungus1_23': 'fungus1-23-room',
        'Fungus1_24': 'fungus1-24-room',
        'Fungus1_29': 'fungus1-29-room',
        'Fungus1_36': 'fungus1-36-room',
        'Fungus3_40': 'fungus3-40-room',
        'Room_Fungus_Shaman': 'room-fungus-shaman-room',
        'Fungus3_44': 'fungus3-44-room',  # missing child Transforms (2026-12-05), fill_room_export.py
        'Fungus3_48': 'fungus3-48-room',
        'RestingGrounds_12': 'restinggrounds-12-room',  # missing child Transforms (2026-12-05)
        'Room_Bretta': 'room-bretta-room',
        'Room_Bretta_Basement': 'room-bretta-basement-room',
        'Room_Sly_Storeroom': 'room-sly-storeroom-room',  # missing child Transforms (2026-12-05)
        'Ruins1_04': 'ruins1-04-room',
        # Deepnest_10: missing child Transforms; tools/fill_room_export.py Deepnest_10 level282 deepnest-10-room.
        'Deepnest_10': 'deepnest-10-room',
        # Fungus2_04: private copy for its spawn-prefab supplement (Shroom Turret Spore Bomb).
        'Fungus2_04': 'fungus2-04-room',
        # Fungus3_47: missing child Transforms; tools/fill_room_export.py Fungus3_47 level223 fungus3-47-room.
        'Fungus3_47': 'fungus3-47-room',
        # Crossroads_04: missing child Transforms; tools/fill_room_export.py Crossroads_04 level40 crossroads-04-room.
        'Crossroads_04': 'crossroads-04-room',
        # Crossroads_01: missing child Transforms; tools/fill_room_export.py Crossroads_01 level37 crossroads-01-room.
        'Crossroads_01': 'crossroads-01-room',
        # Deepnest_39 / Ruins2_04: missing child Transforms; tools/fill_room_export.py <Scene> level297|level116 <name>.
        'Deepnest_39': 'deepnest-39-room',
        'Ruins2_04': 'ruins2-04-room',
        # Waterways_07: missing child Transforms; tools/fill_room_export.py Waterways_07 level357 waterways-07-room.
        'Waterways_07': 'waterways-07-room',
        # Town: 1754 missing child Transforms (terrain level7-2327...); tools/fill_room_export.py Town level7 town-room.
        'Town': 'town-room',
        # Room_mapper: NPC/shop FSM actors are admitted through the generic tk2d supplement exporter.
        'Room_mapper': 'room-mapper-room',
    }
    if scene in obstacle_rooms:
        staged = Path('_private/minimum-obstacles') / obstacle_rooms[scene]
        # A gate copy the route export has not staged in this checkout (a developer checkout that never ran the
        # Steam route export) falls back to the filled copy below, not to the shared export: 2026-12-09 Fungus1_31
        # regenerated from the shared export lost 46 of its 107 objects.
        filled = Path('_private/minimum-obstacles') / filled_name(scene)
        if not (_ROOT / staged).is_dir() and (_ROOT / filled / "terrain").is_dir():
            return filled
        if not (_ROOT / staged).is_dir() and (SOURCE / scene).is_dir():
            return SOURCE / scene
        return staged
    # Any other room with a filled private copy (tools/fill_all_rooms.py: child Transforms the shared export misses,
    # such as the Moss Walker's Edge / Wall / Ground Range) is converted from that copy.
    filled = Path('_private/minimum-obstacles') / filled_name(scene)
    if (filled / 'terrain').is_dir():
        return filled
    if scene == 'Room_ruinhouse':
        return Path('_private/minimum-world-quests/scenes') / scene
    return SOURCE / scene
