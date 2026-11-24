from __future__ import annotations

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1]


def run_tool(tool: str, root: Path, *args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, str(TOOLS / tool), "--root", str(root), *args],
        capture_output=True,
        text=True,
    )


class LayeringCheckTests(unittest.TestCase):
    def test_clean_tree_passes(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "src" / "core").mkdir(parents=True)
            (root / "src" / "core" / "core.cpp").write_text(
                '#include <hbn/core/core.hpp>\n#include "local.hpp"\n', encoding="utf-8"
            )
            (root / "src" / "core" / "local.hpp").write_text("", encoding="utf-8")
            (root / "include" / "hbn" / "core").mkdir(parents=True)
            (root / "include" / "hbn" / "core" / "core.hpp").write_text(
                "#include <string>\n#include <entt/entity/entity.hpp>\n", encoding="utf-8"
            )

            result = run_tool("check_layering.py", root)
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_violations_are_reported(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "src" / "core").mkdir(parents=True)
            (root / "src" / "world").mkdir(parents=True)
            (root / "src" / "world" / "private.hpp").write_text("", encoding="utf-8")
            (root / "src" / "core" / "bad.cpp").write_text(
                '#include "../world/private.hpp"\n#if defined(_WIN32)\n#endif\n',
                encoding="utf-8",
            )
            (root / "include" / "hbn" / "core").mkdir(parents=True)
            (root / "include" / "hbn" / "core" / "bad.hpp").write_text(
                "#include <glfw/glfw3.h>\nstruct GLFWwindow;\nHWND handle;\n",
                encoding="utf-8",
            )

            result = run_tool("check_layering.py", root)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("private include crosses module boundary", result.stderr)
            self.assertIn("platform macro outside", result.stderr)
            self.assertIn("third-party include", result.stderr)
            self.assertIn("native handle type", result.stderr)


class ModuleCheckTests(unittest.TestCase):
    def make_tree(self, root: Path) -> None:
        for module, target in (("core", "hbn_core"), ("world", "hbn_world")):
            (root / "src" / module).mkdir(parents=True)
            (root / "include" / "hbn" / module).mkdir(parents=True)
            (root / "include" / "hbn" / module / ".keep").write_text("", encoding="utf-8")
            deps = "" if module == "core" else "DEPS hbn_core"
            (root / "src" / module / "CMakeLists.txt").write_text(
                f"""hbn_module_add({target}
    MODULE_NAME {module}
    SOURCES "${{CMAKE_CURRENT_SOURCE_DIR}}/{module}.cpp"
    PUBLIC_INCLUDE "${{PROJECT_SOURCE_DIR}}/include"
    {deps})
""",
                encoding="utf-8",
            )
        (root / "src" / "CMakeLists.txt").write_text(
            "add_subdirectory(core)\nadd_subdirectory(world)\n", encoding="utf-8"
        )

    def test_cmake_tree_passes(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            self.make_tree(root)

            result = run_tool("check_modules.py", root)
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_unknown_dependency_fails(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            self.make_tree(root)
            (root / "src" / "world" / "CMakeLists.txt").write_text(
                """hbn_module_add(hbn_world
    MODULE_NAME world
    SOURCES "world.cpp"
    DEPS hbn_missing)
""",
                encoding="utf-8",
            )

            result = run_tool("check_modules.py", root)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("unknown target", result.stderr)

    def test_manifest_mismatch_fails(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            self.make_tree(root)
            manifest = root / "modules.json"
            manifest.write_text(
                json.dumps(
                    {
                        "schema": 1,
                        "modules": [
                            {"name": "core", "target": "hbn_core", "optional": False, "requires": []},
                            {"name": "world", "target": "hbn_world", "optional": False, "requires": []},
                        ],
                    }
                ),
                encoding="utf-8",
            )

            result = run_tool("check_modules.py", root, "--manifest", str(manifest))
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("requires mismatch", result.stderr)


if __name__ == "__main__":
    unittest.main()
