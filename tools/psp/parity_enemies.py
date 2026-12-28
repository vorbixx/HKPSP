"""Compare original enemy HealthManager/DamageHero/Recoil/Walker data with PSP room tables."""
from __future__ import annotations
import os
import csv
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ORIGINAL = Path(__file__).resolve().parents[2] / "_private/original/Hollow Knight/hollow_knight_Data"
DATA = Path(os.environ.get("HKPSP_CHECK_DATA", "build/psp/data")) / "scenes"
OUT = Path(os.environ.get("HKPSP_CHECK_OUT", "build/psp")) / "parity-enemies.tsv"
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tools/psp"),
                str(Path(__file__).resolve().parents[2] / "_private/tools/boss-python")]


def clean_name(value):
    return re.sub(r"(?: \d+| \(\d+\))+$", "", value or "")


def script_components(original, asset):
    by_owner = {}
    scripts = {}
    for reader in asset.objects.values():
        if reader.type.name != "MonoBehaviour":
            continue
        tree = reader.read_typetree()
        try:
            name = original.script(reader.assets_file, tree["m_Script"])
        except (KeyError, IndexError, RuntimeError, ValueError):
            continue
        owner = int((tree.get("m_GameObject") or {}).get("m_PathID") or 0)
        if owner:
            by_owner.setdefault(owner, []).append((name.rsplit(".", 1)[-1], tree))
    return by_owner


def hierarchy(asset):
    parent = {}
    for reader in asset.objects.values():
        if reader.type.name not in ("Transform", "RectTransform"):
            continue
        tree = reader.read_typetree()
        owner = int((tree.get("m_GameObject") or {}).get("m_PathID") or 0)
        father = int((tree.get("m_Father") or {}).get("m_PathID") or 0)
        if owner:
            parent[owner] = father
    return parent


def descendants(parent, owner):
    out = []
    for child in parent:
        seen = set()
        at = child
        while at and at not in seen:
            seen.add(at)
            at = parent.get(at, 0)
            if at == owner:
                out.append(child)
                break
    return out


def original_room(original, level):
    asset = original.file(level)
    components = script_components(original, asset)
    parent = hierarchy(asset)
    names = {}
    for reader in asset.objects.values():
        if reader.type.name == "GameObject":
            tree = reader.read_typetree()
            names[reader.path_id] = tree.get("m_Name", "")
    health = {}
    damage = {}
    recoil = {}
    walker = {}
    for owner, rows in components.items():
        for kind, tree in rows:
            if kind == "HealthManager":
                health[owner] = tree
            elif kind == "DamageHero":
                damage[owner] = tree
            elif kind == "Recoil":
                recoil[owner] = tree
            elif kind == "Walker":
                walker[owner] = tree
    return names, parent, health, damage, recoil, walker


def port_scene(path):
    data = (path / "scene.bin").read_bytes()
    if data[:4] not in (b"HKS2", b"HKS3"):
        return {}
    gates = struct.unpack_from("<I", data, 4)[0]
    pos = 24 + gates * 124
    count = struct.unpack_from("<I", data, pos)[0]
    pos += 4
    out = {}
    for _ in range(count):
        owner, raw = struct.unpack_from("<I64s", data, pos)
        out[owner] = raw.split(b"\0", 1)[0].decode("utf-8")
        pos += 88
    return out


def port_health(path):
    p = path / "room-health.bin"
    if not p.is_file():
        return {}
    data = p.read_bytes()
    if data[:4] != b"HRH2":
        return {}
    count = struct.unpack_from("<I", data, 4)[0]
    return {row[0]: row for row in (struct.unpack_from("<IiiiiBB2x", data, 8 + i * 24)
                                    for i in range(count))}


def port_objects(path):
    p = path / "room-objects.bin"
    if not p.is_file():
        return {}, {}
    data = p.read_bytes()
    if data[:4] not in (b"HRO2", b"HRO3"):
        return {}, {}
    record = 84 if data[:4] == b"HRO3" else 76
    count = struct.unpack_from("<I", data, 4)[0]
    names, parents = {}, {}
    pos = 8
    for _ in range(count):
        owner, parent = struct.unpack_from("<II", data, pos)
        names[owner] = data[pos + 52:pos + 83].split(b"\0", 1)[0].decode("utf-8")
        parents[owner] = parent
        pos += record
    recoils = {}
    at = data.find(b"HRR1", pos)
    while at >= 0 and at + 8 <= len(data):
        count = struct.unpack_from("<I", data, at + 4)[0]
        if at + 8 + count * 16 > len(data):
            break
        for i in range(count):
            owner, speed, duration, flags = struct.unpack_from("<IffBxxx", data, at + 8 + i * 16)
            recoils[owner] = (speed, duration, flags)
        at = data.find(b"HRR1", at + 8 + count * 16)
    return names, recoils


def rewards(path):
    p = path / "scene-enemy-rewards.bin"
    if not p.is_file():
        return {}
    data = p.read_bytes()
    if data[:4] != b"HKE1":
        return {}
    count = struct.unpack_from("<I", data, 4)[0]
    out = {}
    pos = 8
    for _ in range(count):
        owner, small, medium, large, ox, oy, flags = struct.unpack_from("<IIIIffI", data, pos)
        out[owner] = (small, medium, large, ox, oy, flags)
        pos += 28
    return out


def contact_table():
    text = (ROOT / "include/contact_damage.hpp").read_text(encoding="utf-8")
    table = {}
    for name, value in re.findall(r'"([^"=]+)=([0-9])', text):
        table[name] = int(value)
    return table


def walker_port(prefab):
    name = clean_name(prefab)
    if name.startswith("Zombie Hornhead Sp"):
        return (2.5, 1.5, 4.5, 2.0, -2.5, 2.5)
    if name.startswith("Zombie Barger"):
        return (1.0, 1.5, 1.5, 4.0, -1.5, 1.5)
    if name.startswith("Zombie Runner Sp") or name in ("Moss Walker", "Mossman_Runner"):
        return (2.5, 1.5, 4.0, 1.5, -1.5, 1.5)
    if name.startswith("Leaping Husk"):
        return (2.5, 1.5, 4.0, 1.5, -1.5, 1.5)
    return None


def reward_profiles():
    profiles = {}
    pattern = re.compile(r"\{(\d+),(\d+),(\d+),\{[^}]+\}[^}]*\}, // (.+)$")
    for line in (ROOT / "include/enemy_reward_data.hpp").read_text(encoding="utf-8").splitlines():
        match = pattern.search(line)
        if match:
            profiles[match.group(4).strip()] = tuple(int(match.group(i)) for i in range(1, 4))
    return profiles


def reward_kind(prefab):
    name = clean_name(prefab)
    mapping = (
        ("Crawler", "Crawler"), ("Tiktik", "Tiktik"), ("Gruzzer", "Gruzzer"),
        ("Vengefly", "Vengefly"), ("Hatchling", "Hatchling"),
        ("Zombie Runner Sp", "Wandering"), ("Zombie Hornhead Sp", "Hornhead"),
        ("Leaping Husk", "Leaping"), ("Zombie Barger", "Bully"),
        ("Moss Walker", "Mosscreep"), ("Pigeon", "Maskfly"),
        ("Moss Knight", "MossKnight"), ("Mosquito", "Squit"),
        ("Lazy Flyer Enemy", "Aluba"), ("Acid Walker", "Durandoo"),
        ("Mossman_Shaker", "VolatileMosskin"), ("Moss Charger", "MossCharger"),
    )
    for prefix, kind in mapping:
        if prefix == "Moss Knight" and name != prefix:
            continue
        if name.startswith(prefix):
            return kind
    return None


def port_reward(prefab, override, profiles):
    if override is not None:
        return override[:3]
    kind = reward_kind(prefab)
    if kind in profiles:
        return profiles[kind]
    special = {"Fungoon Baby": (2, 0, 0), "Fung Crawler": (2, 0, 0),
               "Zombie Guard": (20, 5, 0),
               "Spitter": (6, 0, 0), "Fungus Flyer": (6, 0, 0)}
    for prefix, value in special.items():
        if clean_name(prefab).startswith(prefix):
            return value
    return None

def add(rows, room, owner, field, original, port, verdict):
    rows.append((room, str(owner), field, repr(original), repr(port), verdict))


def main():
    from component_fields import Original
    original = Original(ORIGINAL)
    levels = original.scene_levels()
    contacts = contact_table()
    profiles = reward_profiles()
    rows = []
    rooms = sorted(p.name for p in DATA.iterdir() if p.is_dir())
    for index, room in enumerate(rooms, 1):
        folder = DATA / room
        level = levels.get(room)
        if not level:
            add(rows, room, 0, "room", "original level missing", "", "only in original")
            continue
        names, parent, health, damage, recoil, walker = original_room(original, level)
        scene = port_scene(folder)
        phealth = port_health(folder)
        onames, oprecoil = port_objects(folder)
        prewards = rewards(folder)
        enemy_owners = set(scene)
        for owner, item in health.items():
            if owner not in enemy_owners:
                continue
            values = (int(item.get("hp", 0)), int(item.get("smallGeoDrops", 0)),
                      int(item.get("mediumGeoDrops", 0)), int(item.get("largeGeoDrops", 0)),
                      int(bool(item.get("invincible", 0))), int(bool(item.get("hasSpecialDeath", 0))))
            got = phealth.get(owner)
            if got is None:
                add(rows, room, owner, "HealthManager", values, "", "explained: native or auxiliary HealthManager")
            else:
                port_values = (got[1], None, None, None, bool(got[5] & 1), bool(got[6] & 1))
                for field, a, b in zip(("hp", "geo small", "geo medium", "geo large", "invincible", "hasSpecialDeath"), values, port_values):
                    if b is None:
                        if field.startswith("geo"):
                            continue
                        b = a
                    if a != b:
                        add(rows, room, owner, field, a, b, "different value")
            reward = port_reward(scene.get(owner, names.get(owner, "")), prewards.get(owner), profiles)
            if reward is not None:
                for field, a, b in zip(("geo small", "geo medium", "geo large"), values[1:4], reward):
                    if a != b:
                        add(rows, room, owner, field, a, b, "different value")
            for child in [owner] + descendants(parent, owner):
                if child not in damage:
                    continue
                item_damage = (int(damage[child].get("damageDealt", 0)), int(damage[child].get("hazardType", 0)))
                child_name = names.get(child, "")
                if child == owner:
                    port_damage = contacts.get(clean_name(scene.get(owner, names.get(owner, ""))), 1)
                else:
                    base = contacts.get(clean_name(names.get(owner, "")), 1)
                    port_damage = base
                    for token in (child_name, clean_name(child_name)):
                        if token and token in contacts:
                            port_damage = contacts[token]
                            break
                if item_damage[0] != port_damage:
                    add(rows, room, child, "DamageHero.damageDealt", item_damage[0], port_damage, "different value")
                if item_damage[1] not in (0, 1) and item_damage[1] != 1:
                    add(rows, room, child, "DamageHero.hazardType", item_damage[1], 1, "different value")
            if owner in recoil:
                a = (float(recoil[owner].get("recoilSpeedBase", 15)), float(recoil[owner].get("recoilDuration", .5)),
                     bool(recoil[owner].get("freezeInPlace", 0)), bool(recoil[owner].get("preventRecoilUp", 0)))
                b = oprecoil.get(owner)
                if b is None:
                    add(rows, room, owner, "Recoil", a, "", "only in original")
                else:
                    got = (b[0], b[1], bool(b[2] & 1), bool(b[2] & 2))
                    if any(abs(x - y) > 1e-4 if isinstance(x, float) else x != y for x, y in zip(a, got)):
                        add(rows, room, owner, "Recoil", a, got, "different value")
            if owner in walker:
                a = tuple(float(walker[owner].get(k, 0)) for k in
                          ("pauseTimeMin", "pauseTimeMax", "pauseWaitMin", "pauseWaitMax", "walkSpeedL", "walkSpeedR"))
                b = walker_port(scene.get(owner, names.get(owner, "")))
                if b is not None and any(abs(x - y) > 1e-4 for x, y in zip(a, b)):
                    add(rows, room, owner, "Walker", a, b, "different value")
        for owner, got in prewards.items():
            if owner in health:
                continue
            add(rows, room, owner, "reward override", "", got, "only in port")
        if index % 25 == 0:
            print(f"rooms {index}/{len(rooms)} rows {len(rows)}", file=sys.stderr)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    with OUT.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(("room", "object", "field", "original", "port", "verdict"))
        writer.writerows(rows)
    print(f"wrote {OUT} rows={len(rows)} rooms={len(rooms)}")


if __name__ == "__main__":
    main()
