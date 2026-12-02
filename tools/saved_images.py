"""Images a converter saved as PNG in this process, handed to a later step without decoding the file.

2026-12-02 (2-core Colab-like profile): convert_room_resident decoded the room pages convert_room_visuals
had just written in the same process, ~3% of a scene conversion. The PNG is still written as before;
a remembered image is used only while the file's size and mtime are the ones it had right after the
save, so a file changed in between is decoded as usual. PNG is lossless, so the pixels are the same."""
import os

_saved = {}


def remember(path, image):
    """Call right after image.save(path) with a PNG: keep an RGBA copy keyed by the file's stat."""
    stat = os.stat(path)
    _saved[os.path.abspath(path)] = (stat.st_size, stat.st_mtime_ns, image.convert('RGBA'))


def open_rgba(Image, path):
    """Image.open(path).convert('RGBA'), or the remembered image while the file is unchanged."""
    hit = _saved.get(os.path.abspath(path))
    if hit is not None:
        stat = os.stat(path)
        if (stat.st_size, stat.st_mtime_ns) == hit[:2]:
            return hit[2].copy()
    return Image.open(path).convert('RGBA')
