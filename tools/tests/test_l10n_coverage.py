from __future__ import annotations

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1]


def run_tool(root: Path, *args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, str(TOOLS / "check_l10n_coverage.py"), "--root", str(root), *args],
        capture_output=True,
        text=True,
    )


def write_tree(root: Path, source: str, table: dict[str, str]) -> None:
    editor = root / "editor"
    (editor / "l10n").mkdir(parents=True)
    (editor / "main.cpp").write_text(source, encoding="utf-8")
    entries = [
        f"  {json.dumps(key, ensure_ascii=False)}: {json.dumps(value, ensure_ascii=False)}"
        for key, value in table.items()
    ]
    (editor / "l10n" / "zh-Hans.json").write_text(
        "{\n" + ",\n".join(entries) + "\n}\n",
        encoding="utf-8",
    )


class L10nCoverageTests(unittest.TestCase):
    def test_literal_concatenated_tr_and_tr_id_pass(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            write_tree(
                root,
                'const char* a = tr("quota "\n'
                '                   "items");\n'
                'const char* b = trId("Button", "button-id");\n'
                'const char* c = tr("a // b");\n',
                {"quota items": "配额项目", "Button": "按钮", "a // b": "a // b"},
            )

            result = run_tool(root)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("ok", result.stdout)
            self.assertIn("3 literal calls", result.stdout)

    def test_comments_and_dynamic_calls_are_skipped(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            write_tree(
                root,
                "// tr(\"commented\")\n"
                "/* tr(\"block comment\") */\n"
                "const char* a = tr(label);\n"
                "const char* b = tr(ui.text(\"status\").c_str());\n",
                {},
            )

            result = run_tool(root)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("0 literal calls", result.stdout)
            self.assertIn("2 dynamic calls skipped", result.stdout)

    def test_prefix_entries_cover_dynamic_status_suffixes(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            write_tree(
                root,
                'const char* status = tr("scene saved: demo");\n',
                {"scene saved: ": "场景已保存："},
            )

            result = run_tool(root)
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_escapes_raw_strings_and_utf8_prefixes_pass(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            write_tree(
                root,
                'const char* a = tr("line\\nnext");\n'
                'const char* b = tr(R"(raw(value))");\n'
                'const char* c = tr(u8"中文");\n',
                {"line\nnext": "line\nnext", "raw(value)": "raw(value)", "中文": "中文"},
            )

            result = run_tool(root)
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_missing_key_reports_source_location(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            write_tree(root, 'const char* a = tr("missing key");\n', {"present": "present"})

            result = run_tool(root)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("missing key", result.stderr)
            self.assertIn("editor/main.cpp:1", result.stderr)
            self.assertIn("1 missing key", result.stderr)

    def test_missing_translation_table_fails(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "editor").mkdir()

            result = run_tool(root)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("could not load", result.stderr)


if __name__ == "__main__":
    unittest.main()