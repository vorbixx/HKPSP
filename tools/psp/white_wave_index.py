"""Which owner dumps of a room's visuals export mention "White Wave" (a cache for transcode_room).

2026-12-02 Colab-like build (2 cores): the package step spent ~3 s per room cold reading ~1,500-7,600
small owner dumps only to find the one or two that name a White Wave; 354 rooms made that several
minutes of the step. The route export writes this index while the room's files are still cached.

Safety: the index is only a cache. It is keyed by the visuals directory listing (names, sizes,
mtimes); any other listing ignores it, and its candidates are still parsed and checked as before,
so the result is the same with or without it. It lives under _private/regen-cache, outside the
export, so export listings and packs do not change."""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path

NEEDLE = b"White Wave"
VERSION = 1


def index_path(scene_dir: Path) -> Path:
    """<root>/_private/regen-cache/white-wave/<scene>.json for <root>/_private/research/crossroads-scenes/<scene>/visuals."""
    scene = scene_dir.parent
    return scene.parent.parent.parent / "regen-cache" / "white-wave" / f"{scene.name}.json"


def listing_key(scene_dir: Path) -> tuple[str, list[str]]:
    entries = []
    with os.scandir(scene_dir) as found:
        for entry in found:
            if entry.is_file(follow_symlinks=False):
                stat = entry.stat(follow_symlinks=False)
                entries.append((entry.name, stat.st_size, stat.st_mtime_ns))
    entries.sort()
    digest = hashlib.sha256(f"v{VERSION}\n".encode())
    for name, size, mtime in entries:
        digest.update(f"{name}\t{size}\t{mtime}\n".encode())
    return digest.hexdigest(), [name for name, _, _ in entries]


def candidates(scene_dir: Path) -> set[str] | None:
    """File names that contain the needle, from a valid index; None when there is no valid index."""
    try:
        index = json.loads(index_path(scene_dir).read_text(encoding="utf-8"))
        key, _ = listing_key(scene_dir)
    except (OSError, ValueError):
        return None
    if not isinstance(index, dict) or index.get("key") != key or not isinstance(index.get("names"), list):
        return None
    return set(index["names"])


def write(scene_dir: Path) -> bool:
    """Scan one visuals directory and write its index; False when there is nothing to index."""
    if not scene_dir.is_dir():
        return False
    key, names = listing_key(scene_dir)
    hits = []
    for name in names:
        if name.endswith(".json"):
            with open(scene_dir / name, "rb") as handle:
                if NEEDLE in handle.read():
                    hits.append(name)
    target = index_path(scene_dir)
    target.parent.mkdir(parents=True, exist_ok=True)
    temporary = target.with_name(target.name + f".{os.getpid()}.tmp")
    temporary.write_text(json.dumps({"key": key, "names": hits}) + "\n", encoding="utf-8")
    os.replace(temporary, target)
    return True
