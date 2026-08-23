#!/usr/bin/env python3
"""Decode the submitted MP3 effects to Flash-resident 16 kHz mono PCM."""

from __future__ import annotations

import argparse
import struct
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path


SAMPLE_RATE = 16_000


@dataclass(frozen=True)
class AudioAsset:
    name: str
    source: str


ASSETS = (
    AudioAsset("bgm1", "bgm1.mp3"),
    AudioAsset("bgm2", "bgm2.mp3"),
)


def decode(ffmpeg: Path, source: Path) -> list[int]:
    result = subprocess.run(
        [
            str(ffmpeg), "-nostdin", "-hide_banner", "-loglevel", "error",
            "-i", str(source), "-vn", "-ac", "1", "-ar", str(SAMPLE_RATE),
            "-acodec", "pcm_s16le", "-f", "s16le", "pipe:1",
        ],
        check=True,
        stdout=subprocess.PIPE,
    )
    if len(result.stdout) % 2:
        raise ValueError(f"odd PCM byte count for {source}")
    return [sample[0] for sample in struct.iter_unpack("<h", result.stdout)]


def decode_media_foundation(decoder: Path, source: Path) -> list[int]:
    with tempfile.TemporaryDirectory(prefix="spidey-audio-") as directory:
        pcm_path = Path(directory) / "decoded.pcm"
        subprocess.run([str(decoder), str(source), str(pcm_path)], check=True)
        data = pcm_path.read_bytes()
    if len(data) % 2:
        raise ValueError(f"odd PCM byte count for {source}")
    return [sample[0] for sample in struct.iter_unpack("<h", data)]


def write_header(path: Path) -> None:
    with path.open("w", encoding="utf-8", newline="\n") as output:
        output.write(
            "#pragma once\n\n"
            "#include <stddef.h>\n"
            "#include <stdint.h>\n\n"
            f"#define SPIDEY_AUDIO_SAMPLE_RATE {SAMPLE_RATE}U\n\n"
        )
        for asset in ASSETS:
            output.write(f"extern const int16_t spidey_{asset.name}_pcm[];\n")
            output.write(f"extern const size_t spidey_{asset.name}_sample_count;\n")


def write_c(path: Path, samples: dict[str, list[int]]) -> None:
    with path.open("w", encoding="utf-8", newline="\n") as output:
        output.write('#include "spidey_audio_assets.h"\n\n')
        for asset in ASSETS:
            values = samples[asset.name]
            output.write(
                f"const int16_t spidey_{asset.name}_pcm[] "
                "__attribute__((aligned(4))) = {"
            )
            for index, value in enumerate(values):
                if index % 12 == 0:
                    output.write("\n    ")
                output.write(f"{value},")
            output.write(
                "\n};\n"
                f"const size_t spidey_{asset.name}_sample_count = "
                f"sizeof(spidey_{asset.name}_pcm) / sizeof(spidey_{asset.name}_pcm[0]);\n\n"
            )


def main() -> None:
    parser = argparse.ArgumentParser()
    decoder = parser.add_mutually_exclusive_group(required=True)
    decoder.add_argument("--ffmpeg", type=Path)
    decoder.add_argument("--mf-decoder", type=Path)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--c-output", type=Path, required=True)
    parser.add_argument("--h-output", type=Path, required=True)
    args = parser.parse_args()

    if args.ffmpeg:
        samples = {
            asset.name: decode(args.ffmpeg, args.source / asset.source)
            for asset in ASSETS
        }
    else:
        samples = {
            asset.name: decode_media_foundation(
                args.mf_decoder, args.source / asset.source
            )
            for asset in ASSETS
        }
    args.c_output.parent.mkdir(parents=True, exist_ok=True)
    args.h_output.parent.mkdir(parents=True, exist_ok=True)
    write_c(args.c_output, samples)
    write_header(args.h_output)
    for asset in ASSETS:
        count = len(samples[asset.name])
        print(f"{asset.name}: {count} samples, {count / SAMPLE_RATE:.3f}s")


if __name__ == "__main__":
    main()
