"""Export original EnviroRegion and MusicRegion trigger rectangles."""
import argparse
import json
import struct
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from convert_terrain import transform_point
from scene_sources import saved_scenes

MAGIC = b"HRG1"
RECORD = struct.Struct("<4fB3xIIIIIff")


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def bounds(collider, chain, read_json):
    if collider.get("m_Enabled", 1) == 0 or not collider.get("m_IsTrigger", False):
        return None
    if "m_Size" not in collider or "m_Offset" not in collider:
        return None
    ox, oy = collider["m_Offset"]["m_X"], collider["m_Offset"]["m_Y"]
    sx, sy = collider["m_Size"]["m_X"], collider["m_Size"]["m_Y"]
    points = [transform_point([ox + x * sx / 2, oy + y * sy / 2],
                              [read_json(name) for name in chain])
              for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    xs, ys = zip(*points)
    return min(xs), min(ys), max(xs), max(ys)


def scene_records(scene):
    terrain = scene / "terrain"
    mapping = read(terrain / "terrain-map.json")

    def read_json(name):
        return read(terrain / name)

    records = []
    for row in mapping.get("inventory", []):
        collider = read_json(row["collider"])
        for index, group in enumerate(row.get("components", [])):
            component_name = ("EnviroRegion" if "EnviroRegion" in group
                              else "MusicRegion" if "MusicRegion" in group else None)
            if not component_name or index >= len(row.get("chain", [])):
                continue
            box = bounds(collider, row["chain"][index:], read_json)
            if not box:
                continue
            component = read_json(group[component_name][0]).get("m_Structure", {})
            kind = 1 if component_name == "EnviroRegion" else 2
            env = int(component.get("environmentType", 0)) if kind == 1 else 0
            enter = component.get("enterMusicSnapshot", {}).get("m_PathID", 0) if kind == 2 else 0
            leave = component.get("exitMusicSnapshot", {}).get("m_PathID", 0) if kind == 2 else 0
            enter_cue = component.get("enterMusicCue", {}).get("m_PathID", 0) if kind == 2 else 0
            leave_cue = component.get("exitMusicCue", {}).get("m_PathID", 0) if kind == 2 else 0
            enter_time = float(component.get("enterTransitionTime", 0)) if kind == 2 else 0
            leave_time = float(component.get("exitTransitionTime", 0)) if kind == 2 else 0
            records.append((*box, kind, env, enter, leave, enter_cue, leave_cue,
                            enter_time, leave_time))
    return records


def export(root, out, scenes):
    research = root / "_private/research/crossroads-scenes"
    selected = scenes or saved_scenes(research)
    count = 0
    for name in selected:
        source = research / name
        if not (source / "terrain/terrain-map.json").is_file():
            continue
        records = scene_records(source)
        if len(records) > 4096:
            raise ValueError(f"{name}: too many audio regions")
        target = out / "scenes" / name / "room-regions.bin"
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(MAGIC + struct.pack("<I", len(records))
                           + b"".join(RECORD.pack(*record) for record in records))
        count += len(records)
    return count


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--scene", action="append", dest="scenes")
    args = parser.parse_args()
    print(f"audio regions: {export(args.root, args.out, args.scenes)} records")


if __name__ == "__main__":
    main()
