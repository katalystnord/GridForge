#!/usr/bin/env python3
"""GridForge's icons for Windows and macOS, made from its one mark.

packaging/gridforge.svg is the mark (Linux installs the SVG itself). From
it come resources/windows/gridforge.ico (the program, the installer and
its shortcuts) and resources/macos/GridForge.icns (GridForge.app); from
resources/macos/dmg-background.svg comes the disk image's background, one
TIFF with a 1x and a 2x page, as ParaView's. The results are committed,
as FreeCAD and ParaView commit theirs, so a build needs none of the tools
used here (rsvg-convert, ImageMagick, Pillow): run this again when the
mark changes.

    tools/make-icons.py
"""

import pathlib
import subprocess
import sys
import tempfile

from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parent.parent
MARK = ROOT / "packaging" / "gridforge.svg"
ICO = ROOT / "resources" / "windows" / "gridforge.ico"
ICNS = ROOT / "resources" / "macos" / "GridForge.icns"
BACKGROUND_SVG = ROOT / "resources" / "macos" / "dmg-background.svg"
BACKGROUND = ROOT / "resources" / "macos" / "dmg-background.tiff"

# Windows' sizes for an application icon; 256 is the largest it shows.
ICO_SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]
# Apple's: 16 to 512 points, each at 1x and 2x.
ICNS_SIZES = [16, 32, 64, 128, 256, 512, 1024]


def render(svg: pathlib.Path, folder: pathlib.Path, width: int, height: int | None = None) -> pathlib.Path:
    """The SVG drawn by librsvg at the given size, as a PNG in folder.
    Each size is drawn from the SVG, never scaled from a larger picture."""
    png = folder / f"{svg.stem}-{width}.png"
    args = ["rsvg-convert", "--width", str(width)]
    if height is not None:
        args += ["--height", str(height)]
    subprocess.run(args + ["--output", str(png), str(svg)], check=True)
    return png


def pages(path: pathlib.Path) -> list[str]:
    """Each page of an image file as "WIDTHxHEIGHT DPI"."""
    out = subprocess.run(["magick", "identify", "-format", "%wx%h %x\n", str(path)],
                         check=True, capture_output=True, text=True).stdout
    return out.splitlines()


def main() -> int:
    with tempfile.TemporaryDirectory(dir=ROOT / "resources") as scratch:
        folder = pathlib.Path(scratch)

        # ImageMagick writes the small sizes as bitmaps and 256 as PNG,
        # the layout Windows' own icons have.
        subprocess.run(["magick"] + [str(render(MARK, folder, s)) for s in ICO_SIZES] + [str(ICO)],
                       check=True)

        pictures = [Image.open(render(MARK, folder, s)).convert("RGBA") for s in ICNS_SIZES]
        pictures[-1].save(ICNS, format="ICNS", append_images=pictures[:-1])

        # 72 dpi for the 1x page and 144 for the 2x, as ParaView's, so
        # Finder draws both at the 1x size.
        one = render(BACKGROUND_SVG, folder, 500, 365)
        two = render(BACKGROUND_SVG, folder, 1000, 730)
        subprocess.run(["magick",
                        "(", str(one), "-set", "units", "PixelsPerInch", "-set", "density", "72", ")",
                        "(", str(two), "-set", "units", "PixelsPerInch", "-set", "density", "144", ")",
                        "-alpha", "off", "-compress", "lzw", str(BACKGROUND)], check=True)

    for path in (ICO, ICNS, BACKGROUND):
        print(f"wrote {path.relative_to(ROOT)} ({path.stat().st_size} bytes)")
    wanted = {ICO: [f"{s}x{s}" for s in ICO_SIZES], BACKGROUND: ["500x365 72", "1000x730 144"]}
    found = {ICO: [p.split()[0] for p in pages(ICO)], BACKGROUND: pages(BACKGROUND)}
    for path in wanted:
        if found[path] != wanted[path]:
            print(f"{path.relative_to(ROOT)}: pages {found[path]}, wanted {wanted[path]}", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
