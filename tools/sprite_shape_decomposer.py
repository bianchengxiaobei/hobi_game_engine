#!/usr/bin/env python3
"""Validate and triangulate normalized sprite physics contours."""

from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path

EPSILON = 1.0e-6


def fail(message: str) -> None:
    print(f"sprite_shape_decomposer: {message}", file=sys.stderr)
    raise SystemExit(1)


def load_contours(path: Path, sprite_id: str | None) -> tuple[list[list[list[float]]], bool]:
    try:
        data = json.loads(path.read_text(encoding="utf-8-sig"))
    except (OSError, json.JSONDecodeError) as exc:
        fail(f"could not read {path}: {exc}")

    if isinstance(data, list):
        return [data], False
    if not isinstance(data, dict):
        fail("input must be a point array or an object containing "
             "physicsShape/physicsShapes/points")
    if "physicsShapes" in data:
        return validate_contours(data["physicsShapes"]), True
    if "physicsShape" in data:
        return [data["physicsShape"]], False
    if "points" in data:
        return [data["points"]], False
    sprites = data.get("sprites")
    if isinstance(sprites, list):
        candidates = [item for item in sprites if isinstance(item, dict)]
        if sprite_id is not None:
            candidates = [item for item in candidates if item.get("id") == sprite_id]
        for item in candidates:
            if "physicsShapes" in item:
                return validate_contours(item["physicsShapes"]), True
            if "physicsShape" in item:
                return [item["physicsShape"]], False
        fail("sprite physicsShapes/physicsShape was not found")
    fail("physicsShapes/physicsShape/points was not found")


def validate_contours(raw: object) -> list[list[list[float]]]:
    if not isinstance(raw, list) or not raw:
        fail("physicsShapes must be a non-empty array of point arrays")
    for index, contour in enumerate(raw):
        if not isinstance(contour, list):
            fail(f"physicsShapes[{index}] must be a point array")
    return raw


def normalize_points(raw: list[list[float]]) -> list[tuple[float, float]]:
    points: list[tuple[float, float]] = []
    for index, value in enumerate(raw):
        if not isinstance(value, (list, tuple)) or len(value) != 2:
            fail(f"point {index} must contain two numbers")
        try:
            x = float(value[0])
            y = float(value[1])
        except (TypeError, ValueError):
            fail(f"point {index} must contain two numbers")
        if not math.isfinite(x) or not math.isfinite(y):
            fail(f"point {index} is not finite")
        if not (0.0 <= x <= 1.0 and 0.0 <= y <= 1.0):
            fail(f"point {index} is outside normalized [0, 1]")
        point = (x, y)
        if not points or points[-1] != point:
            points.append(point)
    if len(points) > 1 and points[0] == points[-1]:
        points.pop()
    return points


def cross(a: tuple[float, float], b: tuple[float, float], c: tuple[float, float]) -> float:
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])


def area(points: list[tuple[float, float]]) -> float:
    total = 0.0
    for index, current in enumerate(points):
        nxt = points[(index + 1) % len(points)]
        total += current[0] * nxt[1] - nxt[0] * current[1]
    return total * 0.5


def point_in_triangle(
    point: tuple[float, float],
    a: tuple[float, float],
    b: tuple[float, float],
    c: tuple[float, float],
) -> bool:
    ab = cross(a, b, point)
    bc = cross(b, c, point)
    ca = cross(c, a, point)
    return ab >= -EPSILON and bc >= -EPSILON and ca >= -EPSILON


def triangulate(points: list[tuple[float, float]]) -> list[list[tuple[float, float]]]:
    if len(points) < 3:
        fail("sprite physics shape requires at least three points")
    if abs(area(points)) <= EPSILON:
        fail("sprite physics shape has zero area")
    contour = list(points)
    if area(contour) < 0.0:
        contour.reverse()
    remaining = list(range(len(contour)))
    triangles: list[list[tuple[float, float]]] = []
    while len(remaining) > 3:
        found = False
        for index in range(len(remaining)):
            previous = remaining[(index + len(remaining) - 1) % len(remaining)]
            current = remaining[index]
            nxt = remaining[(index + 1) % len(remaining)]
            a, b, c = contour[previous], contour[current], contour[nxt]
            if cross(a, b, c) <= EPSILON:
                continue
            if any(
                point_in_triangle(contour[candidate], a, b, c)
                for candidate in remaining
                if candidate not in (previous, current, nxt)
            ):
                continue
            triangles.append([a, b, c])
            del remaining[index]
            found = True
            break
        if not found:
            fail("sprite physics shape is self-intersecting or degenerate")
    if len(remaining) == 3:
        triangles.append([contour[remaining[0]], contour[remaining[1]], contour[remaining[2]]])
    return triangles


def is_convex(points: list[tuple[float, float]]) -> bool:
    winding = 0.0
    for index in range(len(points)):
        turn = cross(points[index], points[(index + 1) % len(points)],
                     points[(index + 2) % len(points)])
        if abs(turn) <= EPSILON:
            continue
        if abs(winding) <= EPSILON:
            winding = turn
        elif turn * winding < 0.0:
            return False
    return True


def perimeter(points: list[tuple[float, float]]) -> float:
    total = 0.0
    for index, current in enumerate(points):
        nxt = points[(index + 1) % len(points)]
        total += math.dist(current, nxt)
    return total


def remove_collinear(points: list[tuple[float, float]]) -> list[tuple[float, float]]:
    result: list[tuple[float, float]] = []
    for point in points:
        if not result or point != result[-1]:
            result.append(point)
    while len(result) > 1 and result[0] == result[-1]:
        result.pop()
    changed = True
    while changed and len(result) > 3:
        changed = False
        for index in range(len(result)):
            previous = result[(index + len(result) - 1) % len(result)]
            current = result[index]
            nxt = result[(index + 1) % len(result)]
            if abs(cross(previous, current, nxt)) <= EPSILON:
                del result[index]
                changed = True
                break
    return result


def merge_parts(a: list[tuple[float, float]],
                b: list[tuple[float, float]]) -> list[tuple[float, float]] | None:
    edges: dict[tuple[tuple[float, float], tuple[float, float]], int] = {}
    for index, current in enumerate(a):
        edges[(current, a[(index + 1) % len(a)])] = index
    for index, current in enumerate(b):
        nxt = b[(index + 1) % len(b)]
        if (nxt, current) not in edges:
            continue
        shared = edges[(nxt, current)]
        a_path = a[shared + 1:] + a[:shared + 1]
        b_path = b[index + 1:] + b[:index + 1]
        merged = remove_collinear(a_path + b_path[1:-1])
        if len(merged) >= 3 and is_convex(merged):
            return merged
    return None


def merge_convex_parts(triangles: list[list[tuple[float, float]]]) -> list[list[tuple[float, float]]]:
    parts = [remove_collinear(triangle) for triangle in triangles]
    while True:
        edge_map: dict[tuple[tuple[float, float], tuple[float, float]], list[int]] = {}
        for part_index, part in enumerate(parts):
            for index, current in enumerate(part):
                nxt = part[(index + 1) % len(part)]
                key = (current, nxt) if current <= nxt else (nxt, current)
                edge_map.setdefault(key, []).append(part_index)
        candidates: list[
            tuple[float, float, int, int, list[tuple[float, float]]]
        ] = []
        for entries in edge_map.values():
            if len(entries) != 2:
                continue
            first, second = entries
            if first == second:
                continue
            merged = merge_parts(parts[first], parts[second])
            if merged is None:
                continue
            delta = perimeter(merged) - perimeter(parts[first]) - perimeter(parts[second])
            candidates.append((delta, -area(merged), first, second, merged))
        if not candidates:
            break
        candidates.sort(key=lambda candidate: candidate[:4])
        used: set[int] = set()
        replacements: dict[int, list[tuple[float, float]]] = {}
        removed: set[int] = set()
        for _, _, first, second, merged in candidates:
            if first in used or second in used:
                continue
            used.add(first)
            used.add(second)
            replacements[first] = merged
            removed.add(second)
        parts = [
            replacements.get(index, part)
            for index, part in enumerate(parts)
            if index not in removed
        ]
    return parts


def point_on_segment(point: tuple[float, float], a: tuple[float, float],
                     b: tuple[float, float]) -> bool:
    if abs(cross(a, b, point)) > EPSILON:
        return False
    return (min(a[0], b[0]) - EPSILON <= point[0] <= max(a[0], b[0]) + EPSILON and
            min(a[1], b[1]) - EPSILON <= point[1] <= max(a[1], b[1]) + EPSILON)


def segments_intersect(a: tuple[float, float], b: tuple[float, float],
                       c: tuple[float, float], d: tuple[float, float]) -> bool:
    first = cross(a, b, c)
    second = cross(a, b, d)
    third = cross(c, d, a)
    fourth = cross(c, d, b)
    if ((first > EPSILON and second < -EPSILON) or
            (first < -EPSILON and second > EPSILON)) and \
            ((third > EPSILON and fourth < -EPSILON) or
             (third < -EPSILON and fourth > EPSILON)):
        return True
    return (point_on_segment(c, a, b) or point_on_segment(d, a, b) or
            point_on_segment(a, c, d) or point_on_segment(b, c, d))


def point_in_polygon(point: tuple[float, float],
                     polygon: list[tuple[float, float]]) -> bool:
    inside = False
    for index, current in enumerate(polygon):
        following = polygon[(index + 1) % len(polygon)]
        if point_on_segment(point, current, following):
            return True
        if ((current[1] > point[1]) != (following[1] > point[1]) and
                point[0] < (following[0] - current[0]) * (point[1] - current[1]) /
                (following[1] - current[1]) + current[0]):
            inside = not inside
    return inside


def polygons_overlap(first: list[tuple[float, float]],
                     second: list[tuple[float, float]]) -> bool:
    first_min_x = min(point[0] for point in first)
    first_max_x = max(point[0] for point in first)
    first_min_y = min(point[1] for point in first)
    first_max_y = max(point[1] for point in first)
    second_min_x = min(point[0] for point in second)
    second_max_x = max(point[0] for point in second)
    second_min_y = min(point[1] for point in second)
    second_max_y = max(point[1] for point in second)
    if (first_max_x < second_min_x or second_max_x < first_min_x or
            first_max_y < second_min_y or second_max_y < first_min_y):
        return False
    for first_index, first_current in enumerate(first):
        first_next = first[(first_index + 1) % len(first)]
        for second_index, second_current in enumerate(second):
            second_next = second[(second_index + 1) % len(second)]
            if segments_intersect(first_current, first_next, second_current, second_next):
                return True
    return (point_in_polygon(first[0], second) or point_in_polygon(second[0], first))


def analyze_contour(points: list[tuple[float, float]], max_points: int,
                    recommended: int) -> dict[str, object]:
    if len(points) > max_points:
        fail(f"point count {len(points)} exceeds limit {max_points}")
    triangles = triangulate(points)
    parts = merge_convex_parts(triangles)
    convex = is_convex(points)
    warning = ""
    if not convex:
        warning = f"concave shape is decomposed into {len(parts)} convex parts"
    if len(points) > recommended:
        if warning:
            warning += "; "
        warning += (f"point count exceeds the recommended {recommended} points "
                    "for runtime triangulation")
    return {
        "pointCount": len(points),
        "triangleCount": len(triangles),
        "partCount": len(parts),
        "convex": convex,
        "warning": warning,
        "parts": [{"points": [[x, y] for x, y in part]} for part in parts],
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True, type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--sprite-id")
    parser.add_argument("--max-points", type=int, default=4096)
    parser.add_argument("--recommended", type=int, default=256)
    args = parser.parse_args()

    raw_contours, multi = load_contours(args.input, args.sprite_id)
    contours = [normalize_points(raw) for raw in raw_contours]
    shapes = [
        analyze_contour(contour, args.max_points, args.recommended)
        for contour in contours
    ]
    if not multi:
        result = {"valid": True, **shapes[0]}
    else:
        for index, shape in enumerate(shapes):
            shape["index"] = index
        overlaps = [
            [first, second]
            for first in range(len(contours))
            for second in range(first + 1, len(contours))
            if polygons_overlap(contours[first], contours[second])
        ]
        warnings = [
            f"shape {shape['index']}: {shape['warning']}"
            for shape in shapes if shape["warning"]
        ]
        warnings.extend(f"shapes {first} and {second} overlap"
                        for first, second in overlaps)
        result = {
            "valid": True,
            "shapeCount": len(shapes),
            "pointCount": sum(shape["pointCount"] for shape in shapes),
            "triangleCount": sum(shape["triangleCount"] for shape in shapes),
            "partCount": sum(shape["partCount"] for shape in shapes),
            "convex": all(shape["convex"] for shape in shapes),
            "warning": "; ".join(warnings),
            "overlaps": overlaps,
            "shapes": shapes,
        }
    encoded = json.dumps(result, indent=2) + "\n"
    if args.output is None:
        sys.stdout.write(encoded)
    else:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(encoded, encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
