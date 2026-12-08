"""Item icon bank: the Sprites room FSMs put on the item message (SetSpriteRendererSprite on Shiny Control's Msg Icon).

The Charm Get Msg prefab (sharedassets6) shows an Icon SpriteRenderer that Shiny Control sets from resources.assets
(Hallownest Seal, Wanderer's Journal, keys, Pale Ore, Charm Notch...). The PSP draws that message itself, so the
icons go into one global bank, read straight from the original assets:
  item-icons.bin           PSA1 table (sprite i = icon i, unit quad, clip 'tex<i>')
  item-icons-page-N.hpt    its pages
  item-icons.idx           'HII1', u32 n, then n x u32 resources.assets path id (icon i)
Usage:
    python -I tools/psp/export_item_icons.py --out <dir> --ids <path id> ...
--ids: the resources.assets Sprite path ids shipped room tables name in SetSpriteRendererSprite.
"""
import argparse
import shutil
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'tools/psp'))
STEM = 'item-icons'


def sprites(ids):
    """[(path id, RGBA image, world height)] for the resources.assets Sprites."""
    import export_enemy_particles as eep
    env, src = eep.environment()
    env.load_file(str(src / 'resources.assets'))
    f = next(x for x in env.files.values() if getattr(x, 'name', '') == 'resources.assets')
    out = []
    for pid in ids:
        o = f.objects.get(pid)
        if not o or o.type.name != 'Sprite':
            raise ValueError(f'resources.assets {pid} is not a Sprite')
        s = o.read()
        t = o.read_typetree()
        ppu = float(t.get('m_PixelsToUnits', 100.0)) or 100.0
        im = s.image.convert('RGBA')
        out.append((pid, im, max(im.width, im.height) / ppu))
    return out


def build(ids, out):
    import export_enemy_particles as eep
    out = Path(out); out.mkdir(parents=True, exist_ok=True)
    items = sprites(sorted(ids))
    work = out / '.item-icons-work'
    shutil.rmtree(work, ignore_errors=True)
    info = eep.bank([im for _, im, _ in items], [w for _, _, w in items], work, STEM)
    (out / (STEM + '.bin')).write_bytes((work / (STEM + '.psp.bin')).read_bytes())
    for page in sorted(work.glob('page-*.hpt')):
        (out / (STEM + '-' + page.name)).write_bytes(page.read_bytes())
    shutil.rmtree(work, ignore_errors=True)
    (out / (STEM + '.idx')).write_bytes(b'HII1' + struct.pack(f'<I{len(items)}I', len(items), *[p for p, _, _ in items]))
    return info, items


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--ids', type=int, nargs='+', required=True, help='resources.assets Sprite path ids')
    a.add_argument('--out', type=Path, required=True)
    args = a.parse_args(argv)
    info, items = build(args.ids, args.out)
    print(f'{len(items)} icons, {info["pages"]} pages, table {info["bytes"]} B, files:',
          sum(p.stat().st_size for p in args.out.glob(STEM + '*')), 'B')
    for pid, im, w in items:
        print(' ', pid, im.size, round(w, 2))


if __name__ == '__main__':
    sys.exit(main())
