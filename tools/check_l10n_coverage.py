#!/usr/bin/env python3
"""Check that editor tr()/trId() string literals exist in the translation table."""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path
from typing import Iterable

CALL_RE = re.compile(r"(?<![\w.>])(tr|trId)\s*\(")
RAW_PREFIXES = ("u8R", "uR", "UR", "LR", "R")
STRING_PREFIXES = ("u8", "u", "U", "L", "")
SIMPLE_ESCAPES = {
    "a": "\a",
    "b": "\b",
    "f": "\f",
    "n": "\n",
    "r": "\r",
    "t": "\t",
    "v": "\v",
    "\\": "\\",
    "'": "'",
    '"': '"',
    "?": "?",
}


def _line_number(text: str, position: int) -> int:
    return text.count("\n", 0, position) + 1


def _consume_raw_string(text: str, quote: int) -> tuple[str, int] | None:
    delimiter_start = quote + 1
    index = delimiter_start
    while index < len(text) and text[index] not in '()\\ \t\r\n':
        index += 1
        if index - delimiter_start > 16:
            return None
    if index >= len(text) or text[index] != "(":
        return None
    delimiter = text[delimiter_start:index]
    end_marker = ")" + delimiter + '"'
    end = text.find(end_marker, index + 1)
    if end < 0:
        return None
    return text[index + 1 : end], end + len(end_marker)


def _consume_quoted_string(text: str, quote: int) -> tuple[str, int] | None:
    marker = text[quote]
    value: list[str] = []
    index = quote + 1
    while index < len(text):
        char = text[index]
        if char == marker:
            return "".join(value), index + 1
        if char in "\r\n":
            return None
        if char != "\\":
            value.append(char)
            index += 1
            continue
        if index + 1 >= len(text):
            return None
        escaped = text[index + 1]
        if escaped == "\n":
            index += 2
            continue
        if escaped == "\r":
            index += 3 if text.startswith("\r\n", index + 1) else 2
            continue
        if escaped in "01234567":
            end = index + 2
            while end < len(text) and end < index + 4 and text[end] in "01234567":
                end += 1
            value.append(chr(int(text[index + 1 : end], 8)))
            index = end
            continue
        if escaped == "x":
            end = index + 2
            while end < len(text) and text[end] in "0123456789abcdefABCDEF":
                end += 1
            if end == index + 2:
                return None
            value.append(chr(int(text[index + 2 : end], 16)))
            index = end
            continue
        if escaped in "uU":
            digits = 4 if escaped == "u" else 8
            end = index + 2 + digits
            if end > len(text):
                return None
            try:
                value.append(chr(int(text[index + 2 : end], 16)))
            except ValueError:
                return None
            index = end
            continue
        if escaped not in SIMPLE_ESCAPES:
            return None
        value.append(SIMPLE_ESCAPES[escaped])
        index += 2
    return None


def consume_string_literal(text: str, index: int) -> tuple[str, int] | None:
    for prefix in RAW_PREFIXES:
        quote = index + len(prefix)
        if text.startswith(prefix, index) and quote < len(text) and text[quote] == '"':
            return _consume_raw_string(text, quote)
    for prefix in STRING_PREFIXES:
        quote = index + len(prefix)
        if text.startswith(prefix, index) and quote < len(text) and text[quote] == '"':
            return _consume_quoted_string(text, quote)
    return None


def consume_char_literal(text: str, index: int) -> int | None:
    if index >= len(text) or text[index] != "'":
        return None
    return_value = _consume_quoted_string(text, index)
    return None if return_value is None else return_value[1]


def mask_comments(text: str) -> str:
    masked = list(text)
    index = 0
    while index < len(text):
        literal = consume_string_literal(text, index)
        if literal is not None:
            index = literal[1]
            continue

        char_end = consume_char_literal(text, index)
        if char_end is not None:
            index = char_end
            continue

        if text.startswith("//", index):
            end = text.find("\n", index + 2)
            if end < 0:
                end = len(text)
            for position in range(index, end):
                masked[position] = " "
            index = end
            continue

        if text.startswith("/*", index):
            end = text.find("*/", index + 2)
            if end < 0:
                end = len(text) - 2
            for position in range(index, end + 2):
                if text[position] not in "\r\n":
                    masked[position] = " "
            index = end + 2
            continue

        index += 1
    return "".join(masked)


def _find_call_end(text: str, opening: int) -> int | None:
    depth = 1
    index = opening + 1
    while index < len(text):
        literal = consume_string_literal(text, index)
        if literal is not None:
            index = literal[1]
            continue

        char_end = consume_char_literal(text, index)
        if char_end is not None:
            index = char_end
            continue

        char = text[index]
        if char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
            if depth == 0:
                return index
        index += 1
    return None


def _first_argument_end(text: str, opening: int, closing: int) -> int:
    depth = 0
    index = opening + 1
    while index < closing:
        literal = consume_string_literal(text, index)
        if literal is not None:
            index = literal[1]
            continue

        char_end = consume_char_literal(text, index)
        if char_end is not None:
            index = char_end
            continue

        char = text[index]
        if char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
        elif char == "," and depth == 0:
            return index
        index += 1
    return closing


def _parse_static_strings(text: str, start: int, end: int) -> str | None:
    parts: list[str] = []
    index = start
    while index < end:
        while index < end and text[index].isspace():
            index += 1
        if index >= end:
            break
        literal = consume_string_literal(text, index)
        if literal is None:
            return None
        parts.append(literal[0])
        index = literal[1]
    return "".join(parts) if parts else None


def iter_calls(text: str) -> Iterable[tuple[str, str | None, int]]:
    masked = mask_comments(text)
    for match in CALL_RE.finditer(masked):
        opening = match.end() - 1
        closing = _find_call_end(masked, opening)
        if closing is None:
            continue
        argument_end = _first_argument_end(masked, opening, closing)
        key = _parse_static_strings(masked, opening + 1, argument_end)
        yield match.group(1), key, match.start()


def load_translation_table(path: Path) -> dict[str, str]:
    def reject_duplicates(pairs: list[tuple[str, object]]) -> dict[str, object]:
        table: dict[str, object] = {}
        for key, value in pairs:
            if key in table:
                raise ValueError(f"duplicate key {key!r}")
            table[key] = value
        return table

    data = json.loads(path.read_text(encoding="utf-8-sig"), object_pairs_hook=reject_duplicates)
    if not isinstance(data, dict):
        raise ValueError("translation table must be a JSON object")
    table: dict[str, str] = {}
    for key, value in data.items():
        if not isinstance(value, str):
            raise ValueError(f"translation value for {key!r} must be a string")
        table[key] = value
    return table


def run(root: Path, translation: Path) -> int:
    try:
        table = load_translation_table(translation)
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"error: could not load {translation}: {error}", file=sys.stderr)
        return 1

    editor = root / "editor"
    sources = sorted(editor.rglob("*.cpp")) + sorted(editor.rglob("*.hpp"))
    if not sources:
        print(f"error: no editor C++ sources under {editor}", file=sys.stderr)
        return 1

    prefixes = sorted(
        (key for key in table if key.endswith(": ")),
        key=len,
        reverse=True,
    )

    def is_covered(key: str) -> bool:
        if key in table:
            return True
        return any(key.startswith(prefix) and len(key) > len(prefix) for prefix in prefixes)

    literal_calls = 0
    dynamic_calls = 0
    unique_keys: set[str] = set()
    missing: dict[str, tuple[str, int]] = {}
    for source in sources:
        text = source.read_text(encoding="utf-8")
        for _name, key, position in iter_calls(text):
            if key is None:
                dynamic_calls += 1
                continue
            literal_calls += 1
            unique_keys.add(key)
            if not is_covered(key):
                relative = source.relative_to(root).as_posix()
                missing.setdefault(key, (relative, _line_number(text, position)))

    if missing:
        try:
            table_label = translation.relative_to(root).as_posix()
        except ValueError:
            table_label = str(translation)
        print(
            f"error: {table_label} is missing "
            f"{len(missing)} static tr()/trId() key(s):",
            file=sys.stderr,
        )
        for key, (source, line) in sorted(missing.items()):
            print(f"  {source}:{line}: {key!r}", file=sys.stderr)
        print(f"l10n coverage: {len(missing)} missing key(s)", file=sys.stderr)
        return 1

    print(
        f"l10n coverage: ok ({literal_calls} literal calls, {len(unique_keys)} unique keys, "
        f"{dynamic_calls} dynamic calls skipped; {len(table)} table entries)"
    )
    return 0


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--root",
        type=Path,
        default=Path(__file__).resolve().parents[1],
        help="repository root (default: parent of tools/)",
    )
    parser.add_argument(
        "--translation",
        type=Path,
        default=Path("editor/l10n/zh-Hans.json"),
        help="translation table path, relative to --root unless absolute",
    )
    args = parser.parse_args(argv)

    root = args.root.resolve()
    translation = args.translation if args.translation.is_absolute() else root / args.translation
    return run(root, translation)


if __name__ == "__main__":
    raise SystemExit(main())