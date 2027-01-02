"""Draws the logo: a cube of mesh triangles, hot at the top and cold at the bottom. Only needed to change it (pip install pillow).

Writes femi3d.ico (the program, its title bar and the taskbar) and femi3d.png (system tray and menu bar) next to this file, and
femi3d.svg for use elsewhere.
"""
import io
import struct
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw

HERE = Path(__file__).resolve().parent
SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)

# Corners of the cube in a 256 x 256 square
T, UR, LR, B, LL, UL, C = (128, 6), (236, 67), (236, 189), (128, 250), (20, 189), (20, 67), (128, 128)
TRIANGLES = [((T, UR, UL), "#FFC53D"), ((UL, UR, C), "#FB8B24"),       # top
             ((UL, C, LL), "#EF4455"), ((C, B, LL), "#A83FC4"),        # left
             ((UR, LR, C), "#D6336C"), ((C, LR, B), "#3B6FF0")]        # right
CUBE_EDGES = [(C, UL), (C, UR), (C, B)]
MESH_EDGES = [(UL, UR), (C, LL), (C, LR)]


def gaps(size):
    """Width of the gaps along the edges, in units of the 256 square: tiny icons only show the cube."""
    return (256 / size * 0.9, 0) if size < 24 else (256 / size * 1.0, 256 / size * 0.7) if size < 64 else (9, 6)


def draw(size):
    k = 2048 // 256
    image = Image.new("RGBA", (2048, 2048))
    pen = ImageDraw.Draw(image)
    def scaled(points):
        return [(x * k, y * k) for x, y in points]
    for points, colour in TRIANGLES:
        pen.polygon(scaled(points), fill=colour, outline=colour, width=2)
    mask = Image.new("L", image.size, 255)
    for edges, width in zip((CUBE_EDGES, MESH_EDGES), gaps(size)):
        for edge in edges if width else []:
            ImageDraw.Draw(mask).line(scaled(edge), fill=0, width=round(width * k))
    image.putalpha(ImageChops.multiply(image.getchannel("A"), mask))
    return image.resize((size, size), Image.Resampling.BOX if size < 64 else Image.Resampling.LANCZOS)


def png(size):
    data = io.BytesIO()
    draw(size).save(data, "PNG")
    return data.getvalue()


def write_ico(path):       # by hand: Pillow would shrink one picture, but the small ones are drawn differently
    pictures = [png(size) for size in SIZES]
    offset = 6 + 16 * len(SIZES)
    head = struct.pack("<3H", 0, 1, len(SIZES))
    for size, data in zip(SIZES, pictures):
        head += struct.pack("<4B2H2I", size % 256, size % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    path.write_bytes(head + b"".join(pictures))


def write_svg(path):
    def text(points):
        return " ".join(f"{x},{y}" for x, y in points)
    shapes = [f'<polygon points="{text(points)}" fill="{colour}"/>' for points, colour in TRIANGLES]
    lines = [f'<polyline points="{text(edge)}" stroke-width="{width}"/>'
             for edges, width in zip((CUBE_EDGES, MESH_EDGES), gaps(256)) for edge in edges]
    path.write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256">\n'
                    '<mask id="gaps"><rect width="256" height="256" fill="#fff"/><g stroke="#000">' + "".join(lines) + "</g></mask>\n"
                    '<g mask="url(#gaps)">\n' + "\n".join(shapes) + "\n</g>\n</svg>\n", encoding="utf-8")


if __name__ == "__main__":
    write_ico(HERE / "femi3d.ico")
    (HERE / "femi3d.png").write_bytes(png(48))
    write_svg(HERE / "femi3d.svg")
