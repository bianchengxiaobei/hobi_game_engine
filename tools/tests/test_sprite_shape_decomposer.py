#!/usr/bin/env python3
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools" / "sprite_shape_decomposer.py"

SQUARE = [[0.0, 0.0], [0.4, 0.0], [0.4, 0.4], [0.0, 0.4]]
SECOND_SQUARE = [[0.6, 0.6], [0.9, 0.6], [0.9, 0.9], [0.6, 0.9]]
OVERLAPPING_SQUARE = [[0.2, 0.2], [0.6, 0.2], [0.6, 0.6], [0.2, 0.6]]
CONTAINED_SQUARE = [[0.1, 0.1], [0.2, 0.1], [0.2, 0.2], [0.1, 0.2]]
L_SHAPE = [[0.0, 0.0], [1.0, 0.0], [1.0, 0.4],
           [0.4, 0.4], [0.4, 1.0], [0.0, 1.0]]


class SpriteShapeDecomposerTests(unittest.TestCase):
    def run_tool(self, payload: object, *arguments: str) -> subprocess.CompletedProcess[str]:
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "shape.json"
            path.write_text(json.dumps(payload), encoding="utf-8")
            return subprocess.run(
                [sys.executable, str(TOOL), "--input", str(path), *arguments],
                cwd=ROOT,
                capture_output=True,
                text=True,
                check=False,
            )

    def test_multiple_contours_are_analyzed_independently(self) -> None:
        result = self.run_tool({"physicsShapes": [SQUARE, SECOND_SQUARE]})
        self.assertEqual(result.returncode, 0, result.stderr)
        data = json.loads(result.stdout)
        self.assertEqual(data["shapeCount"], 2)
        self.assertEqual(data["pointCount"], 8)
        self.assertEqual(data["triangleCount"], 4)
        self.assertEqual(data["partCount"], 2)
        self.assertTrue(data["convex"])
        self.assertEqual(data["overlaps"], [])
        self.assertEqual([shape["index"] for shape in data["shapes"]], [0, 1])
        for shape in data["shapes"]:
            self.assertEqual(shape["pointCount"], 4)
            self.assertEqual(len(shape["parts"]), 1)
            self.assertEqual(len(shape["parts"][0]["points"]), 4)

    def test_overlapping_and_contained_contours_are_reported(self) -> None:
        result = self.run_tool({"physicsShapes": [
            SQUARE, OVERLAPPING_SQUARE, CONTAINED_SQUARE]})
        self.assertEqual(result.returncode, 0, result.stderr)
        data = json.loads(result.stdout)
        self.assertEqual(data["overlaps"], [[0, 1], [0, 2], [1, 2]])
        self.assertIn("shapes 0 and 1 overlap", data["warning"])
        self.assertIn("shapes 0 and 2 overlap", data["warning"])

    def test_sprite_id_selects_physics_shapes(self) -> None:
        payload = {
            "sprites": [
                {"id": "other", "physicsShape": SQUARE},
                {"id": "hero", "physicsShapes": [L_SHAPE]},
            ]
        }
        result = self.run_tool(payload, "--sprite-id", "hero")
        self.assertEqual(result.returncode, 0, result.stderr)
        data = json.loads(result.stdout)
        self.assertEqual(data["shapeCount"], 1)
        self.assertFalse(data["convex"])
        self.assertGreaterEqual(data["partCount"], 2)
        self.assertIn("shape 0: concave shape", data["warning"])

    def test_single_physics_shape_output_stays_compatible(self) -> None:
        result = self.run_tool({"physicsShape": SQUARE})
        self.assertEqual(result.returncode, 0, result.stderr)
        data = json.loads(result.stdout)
        self.assertEqual(data["pointCount"], 4)
        self.assertEqual(data["partCount"], 1)
        self.assertNotIn("shapes", data)
        self.assertNotIn("index", data)

    def test_empty_physics_shapes_are_rejected(self) -> None:
        result = self.run_tool({"physicsShapes": []})
        self.assertEqual(result.returncode, 1)
        self.assertIn("non-empty", result.stderr)

    def test_empty_shape_is_rejected(self) -> None:
        result = self.run_tool({"physicsShapes": [SQUARE, []]})
        self.assertEqual(result.returncode, 1)
        self.assertIn("requires at least three points", result.stderr)


if __name__ == "__main__":
    unittest.main()
