"""PSP menu (XMB) icon and background, made from the player's own converted game art.

The shipped EBOOT.PBP carries no game art. The builder runs this after the title menu and hero
conversions and writes ICON0.PNG (144x80) and PIC1.PNG (480x272) into the player's EBOOT:
  icon        title backdrop + the HOLLOW KNIGHT logo
  background  title backdrop, the logo top right, the Knight (hero 'Sit' clip, first frame) on a lit floor

  python tools/psp/xmb_art.py --title-menu _private/converted/title-menu --hero _private/converted/hero \
      --eboot <EBOOT.PBP to rewrite in place> [--preview <dir>]
"""
import argparse
import io
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

PBP_SECTIONS = ('PARAM.SFO', 'ICON0.PNG', 'ICON1.PMF', 'PIC0.PNG', 'PIC1.PNG', 'SND0.AT3', 'DATA.PSP', 'DATA.PSAR')
KNIGHT_CLIP, KNIGHT_FRAME = 'Sit', 0


def hero_sprite(hero: Path, clip: str, frame: int) -> Image.Image:
    """One frame of a hero clip, cut from the HKA1 table (tools/convert_hero.py) and its page PNG."""
    data = (hero / 'hero.bin').read_bytes()
    magic, _pages, sprites, clips, frames = struct.unpack_from('<4sIIII', data, 0)
    if magic != b'HKA1':
        raise ValueError(f'{hero / "hero.bin"}: not an HKA1 table')
    records = [struct.unpack_from('<5I4f', data, 20 + 36 * i) for i in range(sprites)]
    base = 20 + 36 * sprites
    frame_base = base + 68 * clips
    for i in range(clips):
        name, _fps, _wrap, _loop, offset, count = struct.unpack_from('<48sfIIII', data, base + 68 * i)
        if name.split(b'\0')[0].decode('utf-8') == clip:
            if not 0 <= frame < count:
                raise ValueError(f'hero clip {clip!r} has {count} frames')
            sprite, = struct.unpack_from('<I', data, frame_base + 4 * (offset + frame))
            page, x, y, w, h = records[sprite][:5]
            image = Image.open(hero / f'page-{page}.png').convert('RGBA').crop((x, y, x + w, y + h))
            return image.crop(image.getbbox())
    raise ValueError(f'hero clip {clip!r} not found')


def make_art(title_menu: Path, hero: Path):
    backdrop = Image.open(title_menu / 'title-background.png').convert('RGBA').resize((480, 272), Image.LANCZOS)
    logo = Image.open(title_menu / 'title-logo.png').convert('RGBA')
    logo = logo.crop(logo.getbbox())
    knight = hero_sprite(hero, KNIGHT_CLIP, KNIGHT_FRAME)

    icon = backdrop.resize((144, 82), Image.LANCZOS).crop((0, 1, 144, 81))
    small = logo.resize((128, round(128 * logo.height / logo.width)), Image.LANCZOS)
    icon.alpha_composite(small, ((144 - small.width) // 2, (80 - small.height) // 2))

    pic = backdrop.copy()
    kh = 110
    body = knight.resize((round(knight.width * kh / knight.height), kh), Image.LANCZOS)
    kx, floor = 330, 240
    glow = Image.new('RGBA', pic.size, (0, 0, 0, 0))
    ImageDraw.Draw(glow).ellipse((kx - 70, 170, kx + body.width + 70, 290), fill=(150, 180, 255, 80))
    pic.alpha_composite(glow.filter(ImageFilter.GaussianBlur(28)))
    ground = Image.new('RGBA', pic.size, (0, 0, 0, 0))
    ImageDraw.Draw(ground).rectangle((0, floor - 2, 480, 272), fill=(4, 6, 12, 235))
    pic.alpha_composite(ground.filter(ImageFilter.GaussianBlur(2)))
    pic.alpha_composite(body, (kx, floor - kh))
    top = logo.resize((200, round(200 * logo.height / logo.width)), Image.LANCZOS)
    pic.alpha_composite(top, (480 - top.width - 12, 10))
    return icon.convert('RGB'), pic.convert('RGB')


def png(image: Image.Image) -> bytes:
    stream = io.BytesIO()
    image.save(stream, 'PNG', optimize=True)
    return stream.getvalue()


def rewrite_pbp(path: Path, replace: dict):
    data = path.read_bytes()
    if data[:4] != b'\0PBP':
        raise ValueError(f'{path}: not a PBP')
    version = data[4:8]
    offsets = list(struct.unpack_from('<8I', data, 8)) + [len(data)]
    sections = [data[offsets[i]:offsets[i + 1]] for i in range(8)]
    for name, blob in replace.items():
        sections[PBP_SECTIONS.index(name)] = blob
    out, position = [], 40
    for blob in sections:
        out.append(position)
        position += len(blob)
    path.write_bytes(b'\0PBP' + version + struct.pack('<8I', *out) + b''.join(sections))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--title-menu', type=Path, required=True)
    parser.add_argument('--hero', type=Path, required=True)
    parser.add_argument('--eboot', type=Path)
    parser.add_argument('--preview', type=Path, help='also write ICON0.PNG / PIC1.PNG here')
    args = parser.parse_args()
    icon, pic = make_art(args.title_menu, args.hero)
    if args.preview:
        args.preview.mkdir(parents=True, exist_ok=True)
        icon.save(args.preview / 'ICON0.PNG')
        pic.save(args.preview / 'PIC1.PNG')
    if args.eboot:
        rewrite_pbp(args.eboot, {'ICON0.PNG': png(icon), 'PIC1.PNG': png(pic)})


if __name__ == '__main__':
    main()
