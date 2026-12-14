"""Regenerate CPU-only scene enemy banks with original animation names.

HK3DS converted banks can predate the removal of synthetic Idle aliases.
Use the current converter and read-only research; never rewrite those inputs.
The generated texture files are intermediate and are not staged for PSP.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import transcode_room as room
room.import_pil()
import convert_crossroads_enemies_a as converter
from convert_enemy_b import observe as observe_enemy_b
from tool_paths import TEX3DS as TEX3DS_EXE


def enemy_b_frame_bodies(source, config, animation):
    _, configs, clips, sprites, goam_shapes, boxes = observe_enemy_b(source)
    prefix = b'HKB1' + b''.join(struct.pack('<3I18f', *ints, *values) for ints, values in configs)
    prefix += b''.join(struct.pack('<4f', *bounds) for bounds in goam_shapes)
    if not config.startswith(prefix):
        raise ValueError('Enemy B config does not match the authored base data')
    magic, pages, sprite_count, clip_count, frame_count = struct.unpack_from('<4s4I', animation)
    if magic != b'HKA1' or pages != 1 or clip_count != len(clips) or sprite_count != len(sprites):
        raise ValueError('Enemy B animation bank does not match the authored rows')
    sprite_indices = {key: index for index, key in enumerate(sorted(sprites))}
    clip_offset = 20 + 36 * sprite_count
    frame_offset = clip_offset + 68 * clip_count
    frames = []
    for index, clip in enumerate(clips):
        name, _, _, _, first, count = struct.unpack_from('<48sf4I', animation, clip_offset + 68 * index)
        keys = clip['keys']
        if (name.rstrip(b'\0').decode(), first, count) != (clip['name'], len(frames), len(keys)):
            raise ValueError('Enemy B collider clip order changed: ' + clip['name'])
        indices = struct.unpack_from(f'<{count}I', animation, frame_offset + 4 * first)
        if indices != tuple(sprite_indices[key] for key in keys):
            raise ValueError('Enemy B collider sprite order changed: ' + clip['name'])
        frames.extend(boxes[key] for key in keys)
    if len(frames) != frame_count:
        raise ValueError('Enemy B collider frame count mismatch')
    return prefix + struct.pack('<4sI', b'HKF1', frame_count) + b''.join(
        struct.pack('<4f', *(bounds or (0, 0, 0, 0))) for bounds in frames)


def convert(source, assets):
    output = assets / 'scene-enemies'
    if not output.resolve().is_relative_to((room.REPO / '_private/converted-psp').resolve()):
        raise ValueError('Scene metadata output must remain in converted-psp')
    output.mkdir(parents=True, exist_ok=True)
    intermediate = output / 'art'
    intermediate.mkdir(exist_ok=True)
    root = source / '_private/converted/hero/romfs'
    reports = {}
    for stem in converter.STEMS:
        folder = source / '_private/research' / ('buzzer' if stem == 'vengefly' else 'crossroads-enemies-a')
        mapping = json.loads((folder / ('buzzer-map.json' if stem == 'vengefly' else stem + '-map.json')).read_bytes())
        for name, digest in mapping['source_sha256'].items():
            if hashlib.sha256((folder / name).read_bytes()).hexdigest() != digest:
                raise ValueError('Changed enemy source ' + name)
        shutil.copyfile(root / (stem + '.bin'), intermediate / (stem + '.bin'))
        reports[stem] = dict(source_sha256=mapping['source_sha256'], artwork=converter.artwork(
            folder, mapping, converter.STEMS.index(stem), intermediate,
            output, Path(TEX3DS_EXE)))
    for name in ('enemy-b.bin', 'enemy-b-anim.bin', 'enemy-c-anim.bin'):
        # Enemy C: this checkout's own bank (its battle snapshot adds every original sentry,
        # Flying Sentry and Vomit Glob clip); the shared source root keeps the older one.
        own = room.REPO / '_private/converted/enemy-c' / name
        shutil.copyfile(own if own.is_file() else root / name, output / name)
    body_bank = output / 'enemy-b.bin'
    body_bank.write_bytes(enemy_b_frame_bodies(source / '_private/research/crossroads-enemies-b',
                                               body_bank.read_bytes(), (output / 'enemy-b-anim.bin').read_bytes()))
    (output / 'manifest.json').write_text(json.dumps(reports, indent=2) + '\n')
    print('Scene enemy metadata: 11 CPU banks regenerated/copied')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=room.source_root())
    parser.add_argument('--assets', type=Path, default=room.REPO / '_private/converted-psp')
    args = parser.parse_args()
    convert(args.source, args.assets)
