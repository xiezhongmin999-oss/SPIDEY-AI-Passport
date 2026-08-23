#!/usr/bin/env python3
"""Resize selected SPIDEY PNGs and emit LVGL 9 RGB565A8 C assets."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path

from PIL import Image, ImageDraw


@dataclass(frozen=True)
class Asset:
    name: str
    source: str
    width: int
    height: int


ASSETS = (
    Asset("frame", "01_console_frame.png", 240, 320),
    Asset("hud", "02_hud_top.png", 206, 24),
    Asset("ruler", "03_hud_left_ruler.png", 14, 194),
    Asset("spider_button", "04_spider_button.png", 32, 36),
    Asset("tracking_button", "08_binocular_button.png", 34, 38),
    Asset("character_land", "09_masked_character_land.png", 48, 54),
    Asset("character_man", "09_masked_character_man.png", 34, 68),
    Asset("marker_green", "22_map_marker_green.png", 22, 22),
    Asset("marker_red", "22_map_marker_red.png", 20, 22),
    Asset("logo", "23logo.png", 142, 24),
)


def resize_asset(source_dir: Path, asset: Asset) -> Image.Image:
    source = Image.open(source_dir / asset.source).convert("RGBA")
    return source.resize((asset.width, asset.height), Image.Resampling.NEAREST)


def rgb565a8_bytes(image: Image.Image) -> bytes:
    rgb565 = bytearray()
    alpha = bytearray()
    for red, green, blue, opacity in image.get_flattened_data():
        color = ((red >> 3) << 11) | ((green >> 2) << 5) | (blue >> 3)
        rgb565.extend((color & 0xFF, color >> 8))
        alpha.append(opacity)
    return bytes(rgb565 + alpha)


def write_bytes(output, data: bytes) -> None:
    for index, value in enumerate(data):
        if index % 16 == 0:
            output.write("\n    ")
        output.write(f"0x{value:02x},")
    output.write("\n")


def write_c(output_path: Path, images: dict[str, Image.Image]) -> None:
    with output_path.open("w", encoding="utf-8", newline="\n") as output:
        output.write(
            '#include "spidey_assets.h"\n\n'
            '#ifndef LV_ATTRIBUTE_MEM_ALIGN\n'
            '#define LV_ATTRIBUTE_MEM_ALIGN\n'
            '#endif\n\n'
        )
        for asset in ASSETS:
            variable = f"spidey_img_{asset.name}"
            data = rgb565a8_bytes(images[asset.name])
            output.write(
                "static const LV_ATTRIBUTE_MEM_ALIGN LV_ATTRIBUTE_LARGE_CONST "
                f"uint8_t {variable}_map[] = {{"
            )
            write_bytes(output, data)
            output.write(
                "};\n\n"
                f"const lv_image_dsc_t {variable} = {{\n"
                "    .header = {\n"
                "        .magic = LV_IMAGE_HEADER_MAGIC,\n"
                "        .cf = LV_COLOR_FORMAT_RGB565A8,\n"
                "        .flags = 0,\n"
                f"        .w = {asset.width},\n"
                f"        .h = {asset.height},\n"
                f"        .stride = {asset.width * 2},\n"
                "        .reserved_2 = 0,\n"
                "    },\n"
                f"    .data_size = sizeof({variable}_map),\n"
                f"    .data = {variable}_map,\n"
                "    .reserved = NULL,\n"
                "};\n\n"
            )


def write_header(output_path: Path) -> None:
    with output_path.open("w", encoding="utf-8", newline="\n") as output:
        output.write('#pragma once\n\n#include "lvgl.h"\n\n')
        for asset in ASSETS:
            output.write(f"LV_IMAGE_DECLARE(spidey_img_{asset.name});\n")


def compose_preview(output_path: Path, images: dict[str, Image.Image]) -> None:
    preview = Image.new("RGBA", (240, 320), (0, 2, 18, 255))
    draw = ImageDraw.Draw(preview)
    draw.rectangle((14, 16, 226, 248), fill=(3, 15, 91, 255))
    for x in range(24, 226, 24):
        draw.line((x, 16, x, 248), fill=(7, 43, 133, 90), width=1)
    for y in range(28, 248, 24):
        draw.line((14, y, 226, y), fill=(7, 43, 133, 90), width=1)
    roads = (
        ((5, 49), (53, 92), (86, 53), (125, 96), (169, 39), (221, 88)),
        ((0, 150), (52, 132), (89, 178), (130, 122), (169, 171), (225, 119)),
        ((9, 215), (62, 193), (102, 229), (151, 186), (218, 224)),
        ((48, 12), (73, 77), (54, 146), (86, 222)),
        ((146, 11), (130, 69), (160, 137), (143, 239)),
    )
    for road in roads:
        draw.line(road, fill=(13, 67, 205, 255), width=7, joint="curve")
        draw.line(road, fill=(14, 96, 238, 255), width=2, joint="curve")

    preview.alpha_composite(images["frame"], (0, 0))
    preview.alpha_composite(images["hud"], (22, 21))
    preview.alpha_composite(images["ruler"], (14, 47))
    preview.alpha_composite(images["spider_button"], (204, 10))
    preview.alpha_composite(images["tracking_button"], (2, 218))
    preview.alpha_composite(images["character_land"], (-2, 284))
    preview.alpha_composite(images["character_man"], (3, 256))
    preview.alpha_composite(images["marker_green"], (137, 163))
    # Show the same CLOSING-zone placement used by demo_spidey.c. The map is
    # offset by (14, 16); the marker is centered at map coordinate (164, 111).
    preview.alpha_composite(images["marker_red"], (168, 116))

    draw = ImageDraw.Draw(preview)
    draw.ellipse((147, 96, 209, 158), outline=(255, 44, 54, 235), width=2)
    draw.text((45, 252), "CLOSING", fill=(255, 103, 74, 255), stroke_width=1,
              stroke_fill=(3, 11, 56, 255))
    draw.text((119, 254), "-72 dBm", fill=(226, 246, 255, 255))
    draw.text((45, 275), "BLUE  PEER #31AED6", fill=(213, 239, 255, 255))
    draw.text((45, 295), "OK:PING  UP/DN:TEAM", fill=(91, 219, 255, 255))
    preview.save(output_path)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--c-output", type=Path, required=True)
    parser.add_argument("--h-output", type=Path, required=True)
    parser.add_argument("--preview", type=Path, required=True)
    args = parser.parse_args()

    images = {asset.name: resize_asset(args.source, asset) for asset in ASSETS}
    args.c_output.parent.mkdir(parents=True, exist_ok=True)
    args.h_output.parent.mkdir(parents=True, exist_ok=True)
    args.preview.parent.mkdir(parents=True, exist_ok=True)
    write_c(args.c_output, images)
    write_header(args.h_output)
    compose_preview(args.preview, images)
    print(f"generated {len(ASSETS)} LVGL assets and {args.preview}")


if __name__ == "__main__":
    main()
