#!/usr/bin/env python3
"""Check hobi_new dependency and platform-boundary rules."""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path
from typing import Iterable, Iterator

INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]')
BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)
PLATFORM_MACRO_RE = re.compile(r"\b(_WIN32|__APPLE__|__linux__)\b")
PUBLIC_NATIVE_RE = re.compile(
    r"\b(HWND|HGLRC|NSView|GLFWwindow|WGL|CAMetalLayer|ID3D11\w*|VkSurface\w*)\b"
)

SOURCE_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx"}
PUBLIC_SUFFIXES = {".h", ".hh", ".hpp", ".hxx"}

STDLIB_INCLUDES = {
    "algorithm",
    "any",
    "array",
    "atomic",
    "barrier",
    "bit",
    "bitset",
    "cassert",
    "cctype",
    "cerrno",
    "cfenv",
    "cfloat",
    "charconv",
    "chrono",
    "cinttypes",
    "climits",
    "clocale",
    "cmath",
    "codecvt",
    "compare",
    "complex",
    "concepts",
    "condition_variable",
    "coroutine",
    "csetjmp",
    "csignal",
    "cstdarg",
    "cstddef",
    "cstdint",
    "cstdio",
    "cstdlib",
    "cstring",
    "ctgmath",
    "ctime",
    "cuchar",
    "cwchar",
    "cwctype",
    "deque",
    "exception",
    "execution",
    "expected",
    "filesystem",
    "flat_map",
    "flat_set",
    "format",
    "forward_list",
    "fstream",
    "functional",
    "future",
    "generator",
    "initializer_list",
    "iomanip",
    "ios",
    "iosfwd",
    "iostream",
    "istream",
    "iterator",
    "latch",
    "limits",
    "list",
    "locale",
    "map",
    "mdspan",
    "memory",
    "memory_resource",
    "mutex",
    "new",
    "numbers",
    "numeric",
    "optional",
    "ostream",
    "print",
    "queue",
    "random",
    "ranges",
    "ratio",
    "regex",
    "scoped_allocator",
    "semaphore",
    "set",
    "shared_mutex",
    "source_location",
    "span",
    "spanstream",
    "sstream",
    "stack",
    "stacktrace",
    "stdexcept",
    "stdfloat",
    "stop_token",
    "streambuf",
    "string",
    "string_view",
    "syncstream",
    "system_error",
    "thread",
    "tuple",
    "type_traits",
    "typeindex",
    "typeinfo",
    "unordered_map",
    "unordered_set",
    "utility",
    "valarray",
    "variant",
    "vector",
    "version",
    "assert.h",
    "ctype.h",
    "errno.h",
    "fenv.h",
    "float.h",
    "inttypes.h",
    "limits.h",
    "locale.h",
    "math.h",
    "setjmp.h",
    "signal.h",
    "stdarg.h",
    "stddef.h",
    "stdint.h",
    "stdio.h",
    "stdlib.h",
    "string.h",
    "time.h",
    "uchar.h",
    "wchar.h",
    "wctype.h",
}

ALLOWED_PUBLIC_THIRD_PARTY_PREFIXES = ("entt/", "ecs/")
ALLOWED_PUBLIC_INCLUDES = {"core/math.h"}


def strip_comments(text: str) -> str:
    text = BLOCK_COMMENT_RE.sub(lambda match: "\n" * match.group(0).count("\n"), text)
    lines = []
    for line in text.splitlines():
        in_string = False
        escaped = False
        cut = len(line)
        for index, char in enumerate(line):
            if escaped:
                escaped = False
                continue
            if char == "\\" and in_string:
                escaped = True
                continue
            if char == '"':
                in_string = not in_string
                continue
            if not in_string and line[index : index + 2] == "//":
                cut = index
                break
        lines.append(line[:cut])
    return "\n".join(lines)


def iter_files(root: Path, suffixes: set[str]) -> Iterator[Path]:
    for path in sorted(root.rglob("*")):
        if path.is_file() and path.suffix.lower() in suffixes:
            yield path


def iter_includes(path: Path) -> Iterator[tuple[int, str]]:
    text = strip_comments(path.read_text(encoding="utf-8"))
    for line_number, line in enumerate(text.splitlines(), 1):
        match = INCLUDE_RE.match(line)
        if match:
            yield line_number, match.group(1)


def relative_module(root: Path, path: Path) -> str | None:
    try:
        parts = path.resolve().relative_to((root / "src").resolve()).parts
    except ValueError:
        return None
    return parts[0] if parts else None


def check_private_cross_includes(root: Path) -> list[str]:
    errors: list[str] = []
    source_root = root / "src"
    for path in iter_files(source_root, SOURCE_SUFFIXES):
        current_module = relative_module(root, path)
        if current_module is None:
            continue
        for line_number, include in iter_includes(path):
            candidate: Path | None = None
            if include.startswith("src/"):
                candidate = source_root / include[4:]
            elif include.startswith((".", "..")):
                candidate = (path.parent / include).resolve()
            if candidate is None:
                continue
            target_module = relative_module(root, candidate)
            if target_module is not None and target_module != current_module:
                errors.append(
                    f"{path.relative_to(root)}:{line_number}: private include crosses "
                    f"module boundary ({current_module} -> {target_module}): {include}"
                )
    return errors


def check_platform_macros(root: Path) -> list[str]:
    errors: list[str] = []
    allowed = (root / "src" / "platform" / "backends").resolve()
    for path in iter_files(root / "src", SOURCE_SUFFIXES):
        resolved = path.resolve()
        if resolved == allowed or allowed in resolved.parents:
            continue
        text = strip_comments(path.read_text(encoding="utf-8"))
        for line_number, line in enumerate(text.splitlines(), 1):
            match = PLATFORM_MACRO_RE.search(line)
            if match:
                errors.append(
                    f"{path.relative_to(root)}:{line_number}: platform macro outside "
                    f"src/platform/backends/: {match.group(1)}"
                )
    return errors


def check_public_headers(root: Path) -> list[str]:
    errors: list[str] = []
    include_root = root / "include" / "hbn"
    for path in iter_files(include_root, PUBLIC_SUFFIXES):
        text = strip_comments(path.read_text(encoding="utf-8"))
        for line_number, line in enumerate(text.splitlines(), 1):
            match = INCLUDE_RE.match(line)
            if match:
                include = match.group(1)
                if include.startswith("hbn/"):
                    continue
                if include in ALLOWED_PUBLIC_INCLUDES:
                    continue
                if include.startswith(ALLOWED_PUBLIC_THIRD_PARTY_PREFIXES):
                    continue
                if include in STDLIB_INCLUDES or include.split("/", 1)[0] in STDLIB_INCLUDES:
                    continue
                errors.append(
                    f"{path.relative_to(root)}:{line_number}: public header leaks "
                    f"third-party include: {include}"
                )

            native_match = PUBLIC_NATIVE_RE.search(line)
            if native_match:
                errors.append(
                    f"{path.relative_to(root)}:{line_number}: public header exposes "
                    f"native handle type: {native_match.group(1)}"
                )
    return errors


def run(root: Path) -> list[str]:
    if not (root / "src").is_dir() or not (root / "include" / "hbn").is_dir():
        return [f"{root}: not a hobi_new source tree"]
    errors = check_private_cross_includes(root)
    errors.extend(check_platform_macros(root))
    errors.extend(check_public_headers(root))
    return errors


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--root",
        type=Path,
        default=Path(__file__).resolve().parents[1],
        help="repository root (default: parent of tools/)",
    )
    args = parser.parse_args(argv)

    errors = run(args.root.resolve())
    if errors:
        for error in errors:
            print(f"error: {error}", file=sys.stderr)
        print(f"layering: {len(errors)} violation(s)", file=sys.stderr)
        return 1

    public_count = sum(1 for _ in iter_files(args.root / "include" / "hbn", PUBLIC_SUFFIXES))
    source_count = sum(1 for _ in iter_files(args.root / "src", SOURCE_SUFFIXES))
    print(f"layering: ok ({public_count} public headers, {source_count} source files)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
