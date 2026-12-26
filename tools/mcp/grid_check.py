#!/usr/bin/env python3
"""Looks for overlapping and loose parts in an LDraw file of plates, tiles and bricks, without LeoCAD. Needs numpy.

    tools/mcp/grid_check.py city.mpd
    tools/mcp/grid_check.py city.mpd --model tower.ldr --ground -56

It's a second opinion on the check_model tool that shares no code with it: the parts are put in a grid with cells of 20 x 20 x 8 LDraw
units, the size of a 1x1 plate. A part overlaps another one if both need the same cell. It's held if it stands on the ground, or if it
has a stud of a held part below it, or a held part on its studs.

Limits: only rectangular plates, tiles and bricks, upright and in quarter turns. Other parts, and parts that are between the cells of most of
the parts, are counted but not checked. All steps are used, also pieces that are hidden later. A cell needs 4 bytes of memory.
If there are overlaps, the numbers of overlapping pairs and of loose parts are only approximate.
"""

import argparse
import sys
from collections import Counter

import numpy as np

CELL = np.array([20.0, 8.0, 20.0])


def make_parts():
    """Name of each known part to its size in cells along x and z, its height in cells, and if it has studs."""
    plates = {"3024": (1, 1), "3023": (2, 1), "3623": (3, 1), "3710": (4, 1), "3666": (6, 1), "3460": (8, 1), "4477": (10, 1), "60479": (12, 1),
              "3022": (2, 2), "3021": (3, 2), "3020": (4, 2), "3795": (6, 2), "3034": (8, 2), "3832": (10, 2), "2445": (12, 2),
              "11212": (3, 3), "3031": (4, 4), "3032": (6, 4), "3035": (8, 4), "3030": (10, 4), "3029": (12, 4),
              "3958": (6, 6), "3036": (8, 6), "3033": (10, 6), "3028": (12, 6), "41539": (8, 8)}
    tiles = {"3070": (1, 1), "3069": (2, 1), "63864": (3, 1), "2431": (4, 1), "6636": (6, 1), "4162": (8, 1), "3068": (2, 2), "26603": (3, 2), "87079": (4, 2)}
    bricks = {"3005": (1, 1), "3004": (2, 1), "3622": (3, 1), "3010": (4, 1), "3009": (6, 1), "3008": (8, 1), "6111": (10, 1), "6112": (12, 1),
              "3003": (2, 2), "3002": (3, 2), "3001": (4, 2), "2456": (6, 2), "3007": (8, 2), "3006": (10, 2)}
    parts = {}

    for names, height, studs in ((plates, 1, True), (tiles, 1, False), (bricks, 3, True)):
        for name, (width, depth) in names.items():
            for suffix in ("", "a", "b"):
                parts[name + suffix + ".dat"] = (width, depth, height, studs)

    return parts


PARTS = make_parts()


def read(path):
    """Returns the lines of type 1 of each model as (name, 12 numbers), and the name of the first model."""
    models, current, first = {}, None, None

    with open(path, encoding="utf-8", errors="replace") as file:
        for line in file:
            if line.startswith("0 FILE "):
                name = line[7:].strip().lower()
                first = first or name
                current = models.setdefault(name, []) if name not in models else []
            elif line.startswith("0 NOFILE"):
                current = []
            elif line.lstrip().startswith("1 "):
                fields = line.split(None, 14)

                if current is None:
                    first = ""
                    current = models.setdefault(first, [])

                current.append((fields[14].strip().lower(), fields[2:14]))

    return models, first


def collect(models, root):
    """Returns the center, size, height and studs of all parts below a model in LDraw units, and the ones that can't be checked by name."""
    tables, unknown = {}, Counter()
    boxes, flags = [], []

    for name, lines in models.items():
        known = [(PARTS[part], numbers) for part, numbers in lines if part not in models and part in PARTS]
        numbers = np.array([values for _, values in known], float).reshape(-1, 12)
        sizes = np.array([size for size, _ in known], float).reshape(-1, 4)
        children = [(part, np.array(values, float)) for part, values in lines if part in models]
        tables[name] = numbers[:, :3], numbers[:, 3:].reshape(-1, 3, 3), sizes, children, Counter(part for part, _ in lines if part not in models and part not in PARTS)

    def walk(name, position, matrix, path):
        if name in path:
            raise ValueError("the model %s contains itself" % name)

        positions, matrices, sizes, children, others = tables[name]
        unknown.update(others)

        if len(positions):
            center = positions @ matrix.T + position
            rotation = matrix @ matrices
            half = sizes[:, [0, 2, 1]] * CELL / 2
            upright = (np.abs(rotation[:, 1] - [0, 1, 0]) < 0.001).all(1) & (np.abs(rotation[:, [0, 2], 1]) < 0.001).all(1)
            straight = (np.abs(rotation[:, 0, 0]) > 0.999) & (np.abs(rotation[:, 0, 2]) < 0.001) & (np.abs(rotation[:, 2, 2]) > 0.999)
            turned = (np.abs(rotation[:, 0, 0]) < 0.001) & (np.abs(rotation[:, 0, 2]) > 0.999) & (np.abs(rotation[:, 2, 0]) > 0.999)
            good = upright & (straight | turned)
            unknown["turned or scaled parts"] += int((~good).sum())
            half[turned] = half[turned][:, [2, 1, 0]]
            # The origin of these parts is in the center of their top.
            low = center - half
            low[:, 1] = center[:, 1]
            boxes.append(np.concatenate([low, half * 2], 1)[good])
            flags.append(sizes[good, 3] > 0)

        for part, values in children:
            walk(part, matrix @ values[:3] + position, matrix @ values[3:].reshape(3, 3), path | {name})

    walk(root, np.zeros(3), np.eye(3), frozenset())

    return np.concatenate(boxes or [np.zeros((0, 6))]), np.concatenate(flags or [np.zeros(0, bool)]), +unknown


def cells(low, size, group):
    """Yields the index of one cell after the other for parts of the same size."""
    for x in range(size[0]):
        for y in range(size[1]):
            for z in range(size[2]):
                yield low[group, 1] + y, low[group, 2] + z, low[group, 0] + x


def find_loose(count, pairs, held):
    """Joins the parts of each pair and returns a mask of the ones that aren't joined with a held part."""
    parent = np.arange(count + 1)

    while len(pairs):
        roots = np.sort(parent[pairs], axis=1)
        pairs = roots = roots[roots[:, 0] != roots[:, 1]]

        if not len(roots):
            break

        np.minimum.at(parent, roots[:, 1], roots[:, 0])

        while True:
            following = parent[parent]

            if (following == parent).all():
                break

            parent = following

    good = np.zeros(count + 1, bool)
    good[parent[np.flatnonzero(held) + 1]] = True

    return ~good[parent[1:]]


def check(boxes, studs, ground=None, max_cells=1_500_000_000):
    """Returns numbers and masks for parts in boxes with a low corner and a size in LDraw units, y points down."""
    # The parts between the cells of the other ones are left out.
    fraction = np.round(np.mod(boxes[:, :3], CELL), 2) % CELL
    kinds, inverse, counts = np.unique(fraction, axis=0, return_inverse=True, return_counts=True)
    on_grid = inverse.reshape(-1) == counts.argmax()
    offset = kinds[counts.argmax()]
    low = np.round((boxes[on_grid, :3] - offset) / CELL).astype(np.int64)
    size = np.round(boxes[on_grid, 3:] / CELL).astype(np.int64)
    studs = studs[on_grid]
    bottom = low[:, 1] + size[:, 1]
    start = low.min(0)
    level = bottom.max() if ground is None else int(round((ground - offset[1]) / CELL[1]))
    held = bottom >= level
    low -= start
    dimensions = (low + size).max(0)

    if int(np.prod(dimensions)) > max_cells:
        raise ValueError("the grid would have %d cells, see --max-cells" % np.prod(dimensions))

    grid = np.zeros((dimensions[1], dimensions[2], dimensions[0]), np.int32)
    groups = [(kind, np.flatnonzero((size == kind).all(1))) for kind in np.unique(size, axis=0)]

    for kind, group in groups:
        for cell in cells(low, kind, group):
            grid[cell] = group + 1

    # A part that lost a cell shares it with the part that is in it now.
    overlaps = [np.zeros((0, 2), np.int64)]

    for kind, group in groups:
        for cell in cells(low, kind, group):
            found = grid[cell]
            lost = found != group + 1
            overlaps.append(np.sort(np.stack([found[lost].astype(np.int64), group[lost] + 1], 1), 1))

    overlaps = np.unique(np.concatenate(overlaps), axis=0)
    has_studs = np.concatenate([[False], studs])
    pairs = [np.zeros((0, 2), np.int64)]

    for upper, lower in zip(grid[:-1], grid[1:]):
        joined = (upper > 0) & (lower > 0) & (upper != lower) & has_studs[lower]
        keys = np.unique(upper[joined].astype(np.int64) * (len(low) + 1) + lower[joined])
        pairs.append(np.stack([keys // (len(low) + 1), keys % (len(low) + 1)], 1))

    loose = find_loose(len(low), np.concatenate(pairs), held)

    return {"parts": len(low), "off_grid": int((~on_grid).sum()), "overlaps": len(overlaps), "loose": int(loose.sum()),
            "ground": float(level * CELL[1] + offset[1]), "loose_positions": boxes[on_grid][loose][:, :3]}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("file")
    parser.add_argument("--model", help="model to check, default: the first one in the file")
    parser.add_argument("--ground", type=float, help="level that the model stands on as a y position, default: the lowest point")
    parser.add_argument("--max-cells", type=int, default=1_500_000_000, help="largest grid, a cell needs 4 bytes, default: %(default)d")
    options = parser.parse_args()
    models, first = read(options.file)
    root = options.model.lower() if options.model else first

    if root not in models:
        parser.error("the file has no model named %s" % options.model)

    try:
        boxes, studs, unknown = collect(models, root)
        models.clear()
        result = check(boxes, studs, options.ground, options.max_cells) if len(boxes) else None
    except ValueError as error:
        parser.error(str(error))

    for name, count in unknown.most_common(10):
        print("Not checked: %d x %s" % (count, name))

    if result is None:
        parser.error("the model has no parts that can be checked")

    print("Parts: %d, and %d between the cells of the grid that were not checked" % (result["parts"], result["off_grid"]))
    print("Overlapping pairs: %d" % result["overlaps"])
    print("Loose parts: %d, with the ground at y = %g" % (result["loose"], result["ground"]))

    for position in result["loose_positions"][:5]:
        print("  corner at %g %g %g" % tuple(position))

    return 1 if result["overlaps"] or result["loose"] else 0


if __name__ == "__main__":
    sys.exit(main())
