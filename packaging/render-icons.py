#!/usr/bin/env python3
"""Renders assets/icons/k-uml-designer.svg into the PNG, ICO and BMP files, and the
picture at the side of the Windows installer.

Needs rsvg-convert and Pillow. The results are committed, so builds do not.
"""
import io
import pathlib
import subprocess

from PIL import Image

icons = pathlib.Path(__file__).resolve().parent.parent / "assets" / "icons"
name = "k-uml-designer"


def render(size):
    png = subprocess.run(["rsvg-convert", "-w", str(size), "-h", str(size), icons / f"{name}.svg"],
                         check=True, capture_output=True).stdout
    return Image.open(io.BytesIO(png)).convert("RGBA")


for size in (16, 32, 48, 64, 128, 256):
    render(size).save(icons / f"{name}-{size}.png", optimize=True)
sizes = (16, 24, 32, 48, 64, 128, 256)
render(256).save(icons / f"{name}.ico", sizes=[(s, s) for s in sizes],
                 append_images=[render(s) for s in sizes[:-1]])
# The window icon: SDL reads BMP without another library.
render(64).save(icons / f"{name}.bmp")

# Twice the basic size of Inno Setup, in the accent colour of the program.
side = Image.new("RGB", (328, 628), (51, 153, 255))
logo = render(200)
side.paste(logo, (64, 72), logo)
side.save(icons.parent.parent / "packaging" / "windows" / "installer-side.png", optimize=True)
