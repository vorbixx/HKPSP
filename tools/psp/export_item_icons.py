"""Item icon bank: the Sprites room FSMs put on the item message (SetSpriteRendererSprite on Shiny Control's Msg Icon).

The Charm Get Msg prefab (sharedassets6) shows an Icon SpriteRenderer that Shiny Control sets from resources.assets
(Hallownest Seal, Wanderer's Journal, keys, Pale Ore, Charm Notch...). The PSP draws that message itself, so the
icons go into one global bank, read straight from the original assets:
  item-icons.bin           PSA1 table (sprite i = icon i, unit quad, clip 'tex<i>')
  item-icons-page-N.hpt    its pages
  item-icons.idx           'HII1', u32 n, then n x u32 resources.assets path id (icon i)
  item-icons-sizes.bin     'HIS1', u32 n, then n x (f32 width, f32 height): Sprite i in world units (rect / ppu);
                           the bank draws every icon as a unit quad, the game scales it to this size
  item-icons-charms.idx    'HIC1', u32 n, then n x u32 Sprite path id of charm 1..n (CharmIconList.spriteList,
                           resources.assets 21351): the charm the item message shows (Charm Msg ID)
Usage:
    python -I tools/psp/export_item_icons.py --out <dir> --ids <path id> ...
--ids: the resources.assets Sprite path ids shipped room tables name in SetSpriteRendererSprite.
--charms: also bank the 40 charm icons of CharmIconList and write item-icons-charms.idx.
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
CHARM_ICON_LIST = 21351  # resources.assets CharmIconList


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
        r = t['m_Rect']
        out.append((pid, im, max(im.width, im.height) / ppu, float(r['width']) / ppu, float(r['height']) / ppu))
    return out


def charm_sprites():
    """Sprite path ids of charms 1..40 (CharmIconList.spriteList; entry 0 is unused)."""
    import export_enemy_particles as eep
    env, src = eep.environment()
    env.load_file(str(src / 'resources.assets'))
    f = next(x for x in env.files.values() if getattr(x, 'name', '') == 'resources.assets')
    t = f.objects[CHARM_ICON_LIST].read_typetree()
    return [int(x['m_PathID']) for x in t['spriteList'][1:]]


def build(ids, out):
    import export_enemy_particles as eep
    out = Path(out); out.mkdir(parents=True, exist_ok=True)
    items = sprites(sorted(ids))
    work = out / '.item-icons-work'
    shutil.rmtree(work, ignore_errors=True)
    info = eep.bank([it[1] for it in items], [it[2] for it in items], work, STEM)
    (out / (STEM + '.bin')).write_bytes((work / (STEM + '.psp.bin')).read_bytes())
    for page in sorted(work.glob('page-*.hpt')):
        (out / (STEM + '-' + page.name)).write_bytes(page.read_bytes())
    shutil.rmtree(work, ignore_errors=True)
    (out / (STEM + '.idx')).write_bytes(b'HII1' + struct.pack(f'<I{len(items)}I', len(items), *[it[0] for it in items]))
    (out / (STEM + '-sizes.bin')).write_bytes(b'HIS1' + struct.pack(f'<I{2 * len(items)}f', len(items),
                                                                    *[v for it in items for v in it[3:5]]))
    return info, items


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument('--ids', type=int, nargs='+', required=True, help='resources.assets Sprite path ids')
    a.add_argument('--out', type=Path, required=True)
    a.add_argument('--charms', action='store_true', help='bank the CharmIconList icons too')
    args = a.parse_args(argv)
    charms = charm_sprites() if args.charms else []
    info, items = build(sorted(set(args.ids) | {c for c in charms if c}), args.out)
    if charms:
        (args.out / (STEM + '-charms.idx')).write_bytes(b'HIC1' + struct.pack(f'<I{len(charms)}I', len(charms), *charms))
    print(f'{len(items)} icons, {info["pages"]} pages, table {info["bytes"]} B, files:',
          sum(p.stat().st_size for p in args.out.glob(STEM + '*')), 'B')
    for pid, im, w in items:
        print(' ', pid, im.size, round(w, 2))


if __name__ == '__main__':
    sys.exit(main())
