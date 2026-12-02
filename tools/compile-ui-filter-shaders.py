#!/ usr / bin / env python3
"""Compile RmlUi filter shaders and regenerate the embedded header."""

from __future__ import annotations

import argparse
import os
import subprocess
import tempfile
from pathlib import Path

VARIANTS = (
    ("kUiFilterVertexDxbc", "ui_filter.vs.sc", "vertex", "windows", "s_5_0"),
    ("kUiFilterFragmentDxbc", "ui_filter.fs.sc", "fragment", "windows", "s_5_0"),
    ("kUiFilterVertexSpirv", "ui_filter.vs.sc", "vertex", "linux", "spirv"),
    ("kUiFilterFragmentSpirv", "ui_filter.fs.sc", "fragment", "linux", "spirv"),
)


def compile_shader(
    shaderc: Path,
    include_dir: Path,
    source_dir: Path,
    output: Path,
    source: str,
    shader_type: str,
    platform: str,
    profile: str,
) -> bytes:
    command = [
        str(shaderc),
        "-f",
        str(source_dir / source),
        "-o",
        str(output),
        "--type",
        shader_type,
        "--platform",
        platform,
        "-p",
        profile,
        "--varyingdef",
        str(source_dir / "ui_filter_varying.def.sc"),
        "-i",
        str(include_dir),
    ]
    if profile.startswith("s_"):
        command.extend(["-O", "3"])
    subprocess.run(command, check=True)
    return output.read_bytes()


def format_array(name: str, data: bytes) -> str:
    lines = [f"inline constexpr std::uint8_t {name}[] = {{"]
    for offset in range(0, len(data), 12):
        chunk = data[offset : offset + 12]
        lines.append("    " + ", ".join(f"0x{value:02x}" for value in chunk) + ",")
    lines.append("};")
    lines.append(f"inline constexpr std::size_t {name}Size = sizeof({name});")
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--shaderc",
        default=os.environ.get("HBG_SHADERC"),
        required=not os.environ.get("HBG_SHADERC"),
    )
    parser.add_argument(
        "--bgfx-include",
        required=True,
        help="Directory containing bgfx_shader.sh",
    )
    parser.add_argument(
        "--source-dir",
        default="src/render/shaders",
        help="Directory containing ui_filter.vs.sc, ui_filter.fs.sc and varying def",
    )
    parser.add_argument(
        "--output",
        default="src/render/ui_filter_shaders.hpp",
        help="Generated header path",
    )
    args = parser.parse_args()

    shaderc = Path(args.shaderc)
    include_dir = Path(args.bgfx_include)
    source_dir = Path(args.source_dir)
    output = Path(args.output)
    if not shaderc.is_file():
        parser.error(f"shaderc not found: {shaderc}")
    if not (include_dir / "bgfx_shader.sh").is_file():
        parser.error(f"bgfx include directory is invalid: {include_dir}")

    with tempfile.TemporaryDirectory(prefix="hbn-ui-shaders-") as temporary:
        temporary_dir = Path(temporary)
        arrays = []
        for name, source, shader_type, platform, profile in VARIANTS:
            binary = compile_shader(
                shaderc,
                include_dir,
                source_dir,
                temporary_dir / f"{name}.bin",
                source,
                shader_type,
                platform,
                profile,
            )
            arrays.append(format_array(name, binary))

    header = "\n\n".join(
        [
            "#pragma once",
            "#include <cstddef>\n#include <cstdint>\n\nnamespace hbn::render::shaders {",
            "\n\n".join(arrays),
            "} // namespace hbn::render::shaders\n",
        ]
    )
    with output.open("w", encoding="utf-8", newline="\n") as header_file:
        header_file.write(header)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
