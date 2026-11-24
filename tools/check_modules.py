#!/usr/bin/env python3
"""Check CMake module declarations against source layout and the generated manifest."""

from __future__ import annotations

import argparse
import json
import re
import shlex
import sys
from pathlib import Path
from typing import Iterable

KEYWORDS = {"SOURCES", "PUBLIC_INCLUDE", "DEPS", "PRIVATE_DEPS", "MODULE_NAME", "OPTIONAL"}
ADD_RE = re.compile(r"\bhbn_module_add\s*\(")


def strip_cmake_comments(text: str) -> str:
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
            if not in_string and char == "#":
                cut = index
                break
        lines.append(line[:cut])
    return "\n".join(lines)


def extract_calls(text: str) -> list[str]:
    text = strip_cmake_comments(text)
    calls = []
    position = 0
    while True:
        match = ADD_RE.search(text, position)
        if not match:
            break
        opening = text.find("(", match.start())
        depth = 0
        quote = None
        escaped = False
        index = opening
        while index < len(text):
            char = text[index]
            if quote is not None:
                if escaped:
                    escaped = False
                elif char == "\\":
                    escaped = True
                elif char == quote:
                    quote = None
            elif char in {'"', "'"}:
                quote = char
            elif char == "(":
                depth += 1
            elif char == ")":
                depth -= 1
                if depth == 0:
                    calls.append(text[opening + 1 : index])
                    position = index + 1
                    break
            index += 1
        else:
            raise ValueError("unterminated hbn_module_add(...) call")
    return calls


def parse_call(text: str) -> dict[str, object]:
    lexer = shlex.shlex(text, posix=True)
    lexer.whitespace_split = True
    lexer.commenters = ""
    tokens = list(lexer)
    if not tokens:
        raise ValueError("empty hbn_module_add call")

    target = tokens[0]
    values: dict[str, list[str]] = {}
    key = None
    optional = False
    for token in tokens[1:]:
        if token in KEYWORDS:
            key = token
            if token == "OPTIONAL":
                optional = True
                key = None
            continue
        if key is None:
            raise ValueError(f"unexpected token in hbn_module_add: {token}")
        values.setdefault(key, []).append(token)

    module_name = values.get("MODULE_NAME", [None])[0]
    if module_name is None:
        module_name = target[4:] if target.startswith("hbn_") else target
    deps = values.get("DEPS", [])
    return {
        "target": target,
        "name": module_name,
        "deps": deps,
        "optional": optional,
        "sources": values.get("SOURCES", []),
        "private_deps": values.get("PRIVATE_DEPS", []),
    }


def parse_add_subdirectories(path: Path) -> list[str]:
    text = strip_cmake_comments(path.read_text(encoding="utf-8"))
    result = []
    for line in text.splitlines():
        match = re.match(r"\s*add_subdirectory\s*\(\s*([^)\s]+)", line)
        if match:
            result.append(match.group(1))
    return result


def check_cycles(modules: dict[str, dict[str, object]]) -> list[str]:
    errors = []
    visiting: set[str] = set()
    visited: set[str] = set()

    def visit(name: str, trail: list[str]) -> None:
        if name in visited:
            return
        if name in visiting:
            cycle = " -> ".join(trail + [name])
            errors.append(f"module dependency cycle: {cycle}")
            return
        visiting.add(name)
        for dependency in modules[name]["deps"]:
            if dependency in modules:
                visit(str(dependency), trail + [str(modules[name]["name"])])
        visiting.remove(name)
        visited.add(name)

    for name in modules:
        visit(name, [])
    return errors


def check_manifest(
    path: Path, modules: dict[str, dict[str, object]]
) -> list[str]:
    try:
        document = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        return [f"{path}: cannot read module manifest: {error}"]

    if not isinstance(document, dict):
        return [f"{path}: module manifest must be an object"]
    if document.get("schema") != 1:
        return [f"{path}: unsupported module manifest schema"]
    entries = document.get("modules")
    if not isinstance(entries, list):
        return [f"{path}: modules must be an array"]

    errors = []
    by_name = {entry.get("name"): entry for entry in entries if isinstance(entry, dict)}
    for name, module in modules.items():
        entry = by_name.get(module["name"])
        if entry is None:
            errors.append(f"{path}: missing generated entry for module '{module['name']}'")
            continue
        if entry.get("target") != module["target"]:
            errors.append(f"{path}: target mismatch for module '{module['name']}'")
        if bool(entry.get("optional")) != module["optional"]:
            errors.append(f"{path}: optional mismatch for module '{module['name']}'")
        requires = entry.get("requires")
        if requires != module["requires"]:
            errors.append(
                f"{path}: requires mismatch for module '{module['name']}': "
                f"manifest={requires} cmake={module['requires']}"
            )

    if len(entries) != len(modules):
        errors.append(f"{path}: manifest has {len(entries)} modules, CMake has {len(modules)}")
    return errors


def run(root: Path, manifest: Path | None) -> list[str]:
    source_root = root / "src"
    cmake_index = source_root / "CMakeLists.txt"
    if not cmake_index.is_file():
        return [f"{root}: missing src/CMakeLists.txt"]

    errors = []
    modules: dict[str, dict[str, object]] = {}
    directories: list[str] = []

    for cmake_file in sorted(source_root.glob("*/CMakeLists.txt")):
        directory = cmake_file.parent.name
        directories.append(directory)
        try:
            calls = extract_calls(cmake_file.read_text(encoding="utf-8"))
        except ValueError as error:
            errors.append(f"{cmake_file.relative_to(root)}: {error}")
            continue
        if not calls:
            continue
        if len(calls) > 1:
            errors.append(
                f"{cmake_file.relative_to(root)}: expected one hbn_module_add call, "
                f"found {len(calls)}"
            )
        for call in calls:
            try:
                module = parse_call(call)
            except ValueError as error:
                errors.append(f"{cmake_file.relative_to(root)}: {error}")
                continue
            target = str(module["target"])
            name = str(module["name"])
            if target in modules:
                errors.append(f"duplicate module target: {target}")
            if name in {module["name"] for module in modules.values()}:
                errors.append(f"duplicate module name: {name}")
            if directory != name:
                errors.append(
                    f"{cmake_file.relative_to(root)}: directory '{directory}' declares "
                    f"module '{name}'"
                )
            public_headers = root / "include" / "hbn" / name
            if not public_headers.is_dir():
                errors.append(f"module '{name}' has no include/hbn/{name}/ directory")
            modules[target] = module

    added = parse_add_subdirectories(cmake_index)
    for directory in directories:
        if directory not in added:
            errors.append(f"src/CMakeLists.txt does not add module directory '{directory}'")
    for directory in added:
        if directory not in directories:
            errors.append(f"src/CMakeLists.txt adds unknown source directory '{directory}'")

    for target, module in modules.items():
        for dependency in module["deps"]:
            if dependency not in modules:
                errors.append(f"module '{module['name']}' requires unknown target '{dependency}'")
        if target in module["deps"]:
            errors.append(f"module '{module['name']}' depends on itself")

    for module in modules.values():
        module["requires"] = [
            modules[dependency]["name"]
            if dependency in modules
            else dependency
            for dependency in module["deps"]
        ]

    errors.extend(check_cycles(modules))

    if manifest is not None:
        errors.extend(check_manifest(manifest, modules))

    return errors


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--root",
        type=Path,
        default=Path(__file__).resolve().parents[1],
        help="repository root (default: parent of tools/)",
    )
    parser.add_argument(
        "--manifest",
        type=Path,
        help="optional generated modules.json to compare with CMake",
    )
    args = parser.parse_args(argv)

    manifest = args.manifest.resolve() if args.manifest else None
    errors = run(args.root.resolve(), manifest)
    if errors:
        for error in errors:
            print(f"error: {error}", file=sys.stderr)
        print(f"modules: {len(errors)} violation(s)", file=sys.stderr)
        return 1

    print(f"modules: ok ({len(list((args.root / 'src').glob('*/CMakeLists.txt')))} directories)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
