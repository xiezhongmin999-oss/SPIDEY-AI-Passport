#!/usr/bin/env python3
"""Embed the final 240x320 SPIDEY PNG artwork without resizing it."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path

from PIL import Image, ImageDraw


@dataclass(frozen=True)
class Asset:
    name: str
    source: str


ASSETS = (
    Asset("frame", "01_console_frame.png"),
    Asset("hud", "02_hud_top.png"),
    Asset("ruler", "03_hud_left_ruler.png"),
    Asset("spider_button", "04_spider_button.png"),
    Asset("character_land", "09_masked_character_land.png"),
    Asset("character_man", "09_masked_character_man.png"),
    Asset("new_sighting_1", "21_new_sighting（1）.png"),
    Asset("new_sighting_2", "21_new_sighting（2）.png"),
    Asset("new_sighting_3", "21_new_sighting（3）.png"),
    Asset("new_sighting_4", "21_new_sighting（4）.png"),
    Asset("marker_green", "22_map_marker_green.png"),
    Asset("marker_red", "22_map_marker_red.png"),
    Asset("logo", "23logo.png"),
    Asset("chat", "chat.png"),
    # The submitted filenames are visually reversed. Keep the internal names
    # semantic: the audible speaker is ON and the crossed speaker is MUTED.
    Asset("music_on", "music close.png"),
    Asset("music_muted", "music on.png"),
    Asset("ping", "ping.png"),
)


def load_asset(source_dir: Path, asset: Asset) -> Image.Image:
    return Image.open(source_dir / asset.source).convert("RGBA")


def validate(images: dict[str, Image.Image]) -> None:
    if images["frame"].size != (240, 320):
        raise ValueError("01_console_frame.png must be exactly 240x320")
    frame_size = images["new_sighting_1"].size
    for index in range(2, 5):
        if images[f"new_sighting_{index}"].size != frame_size:
            raise ValueError("all NEW SIGHTING frames must have the same size")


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
            image = images[asset.name]
            variable = f"spidey_img_{asset.name}"
            data = rgb565a8_bytes(image)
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
                f"        .w = {image.width},\n"
                f"        .h = {image.height},\n"
                f"        .stride = {image.width * 2},\n"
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
    preview = Image.new("RGBA", (240, 320), (0, 3, 36, 255))
    draw = ImageDraw.Draw(preview)
    draw.rectangle((9, 10, 230, 270), fill=(4, 17, 104, 255))
    for x in range(20, 231, 22):
        draw.line((x, 12, x, 269), fill=(8, 45, 143, 180), width=1)
    for y in range(28, 270, 22):
        draw.line((10, y, 229, y), fill=(8, 45, 143, 180), width=1)

    roads = (
        ((18, 83), (61, 112), (94, 77), (133, 117), (174, 73), (226, 102)),
        ((13, 153), (54, 139), (91, 174), (129, 137), (168, 179), (226, 143)),
        ((15, 224), (65, 199), (104, 230), (145, 190), (221, 225)),
        ((67, 42), (77, 104), (56, 162), (82, 247)),
        ((165, 39), (146, 99), (175, 153), (154, 250)),
    )
    for road in roads:
        draw.line(road, fill=(9, 61, 198, 255), width=7, joint="curve")
        draw.line(road, fill=(18, 121, 255, 255), width=2, joint="curve")

    preview.alpha_composite(images["marker_green"], (50, 193))
    preview.alpha_composite(images["marker_red"], (166, 89))
    preview.alpha_composite(images["frame"], (0, 0))
    preview.alpha_composite(images["hud"], (20, 20))
    preview.alpha_composite(images["ruler"], (20, 52))
    preview.alpha_composite(images["spider_button"], (198, 10))
    preview.alpha_composite(images["music_muted"], (7, 47))
    preview.alpha_composite(images["character_land"], (3, 270))
    preview.alpha_composite(images["character_man"], (14, 244))
    preview.alpha_composite(images["chat"], (74, 282))
    preview.alpha_composite(images["ping"], (155, 282))
    preview.alpha_composite(images["new_sighting_1"], (65, 32))
    preview.save(output_path)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--c-output", type=Path, required=True)
    parser.add_argument("--h-output", type=Path, required=True)
    parser.add_argument("--preview", type=Path, required=True)
    args = parser.parse_args()

    images = {asset.name: load_asset(args.source, asset) for asset in ASSETS}
    validate(images)
    args.c_output.parent.mkdir(parents=True, exist_ok=True)
    args.h_output.parent.mkdir(parents=True, exist_ok=True)
    args.preview.parent.mkdir(parents=True, exist_ok=True)
    write_c(args.c_output, images)
    write_header(args.h_output)
    compose_preview(args.preview, images)
    print(f"embedded {len(ASSETS)} PNGs without resizing; preview={args.preview}")


if __name__ == "__main__":
    main()
