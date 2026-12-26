#!/usr/bin/env python3
"""Find pairs of parts that are the mirror image of each other, for resources/mirror_twins.txt.

Compares the vertices of all parts of an LDraw library that aren't their own mirror image. Only prints the pairs that LeoCAD can't find by
swapping "Left" and "Right" in the description of a part. LeoCAD compares the parts again before it uses a pair.

tools/mirror_twins.py build/library/library.bin > resources/mirror_twins.txt
"""

import argparse
import collections
import functools
import itertools
import multiprocessing
import re
import sys
import zipfile

import numpy

CELL_SIZE = 0.5
MAX_VERTICES = 400000
SYMMETRIC_MATCH = 0.99
TWIN_MATCH = 0.99

archive = None
names = {}


def open_library(path):
    global archive, names
    archive = zipfile.ZipFile(path)
    names = {name.lower(): name for name in archive.namelist()}


def find_file(reference):
    reference = reference.lower().replace("\\", "/")
    for folder in ("ldraw/parts/", "ldraw/p/"):
        if folder + reference in names:
            return folder + reference
    return None


@functools.lru_cache(maxsize=4000)
def get_vertices(path, depth=0):
    """Returns the vertices of all triangles and quads of a file and the ones that it uses."""
    found = []
    if depth < 12:
        for line in archive.read(names[path]).decode("latin1").splitlines():
            tokens = line.split()
            try:
                if tokens and tokens[0] in ("3", "4"):
                    count = int(tokens[0])
                    found.append(numpy.array(tokens[2:2 + 3 * count], dtype=float).reshape(count, 3))
                elif len(tokens) >= 15 and tokens[0] == "1":
                    child = find_file(" ".join(tokens[14:]))
                    values = numpy.array(tokens[2:14], dtype=float)
                    if child:
                        found.append(get_vertices(child, depth + 1) @ values[3:].reshape(3, 3).T + values[:3])
            except ValueError:
                pass
    if not found:
        return numpy.zeros((0, 3))
    return numpy.unique(numpy.round(numpy.concatenate(found), 3), axis=0)


def get_mirrors():
    mirrors = []
    for permutation in itertools.permutations(range(3)):
        for signs in itertools.product((1, -1), repeat=3):
            matrix = numpy.zeros((3, 3))
            for row in range(3):
                matrix[row, permutation[row]] = signs[row]
            if numpy.linalg.det(matrix) < 0:
                mirrors.append(matrix)
    return mirrors


MIRRORS = get_mirrors()


def get_cells(cells):
    cells = cells.astype(numpy.int64) + (1 << 20)
    return (cells[:, 0] << 42) | (cells[:, 1] << 21) | cells[:, 2]


def get_near_cells(vertices):
    cells = numpy.floor(vertices / CELL_SIZE)
    return numpy.unique(numpy.concatenate([get_cells(cells + numpy.array(offset)) for offset in itertools.product((-1, 0, 1), repeat=3)]))


def get_match(first, second):
    """Returns the share of vertices that are at the same place if one of the parts is mirrored in the best way."""
    first = first - (first.min(0) + first.max(0)) / 2
    second = second - (second.min(0) + second.max(0)) / 2
    first_cells, second_cells = get_near_cells(first), get_near_cells(second)
    best = 0
    for mirror in MIRRORS:
        if numpy.abs(numpy.abs(mirror) @ first.max(0) - second.max(0)).max() > 0.6:
            continue
        match = numpy.isin(get_cells(numpy.floor(first @ mirror.T / CELL_SIZE)), second_cells).mean()
        if match > best:
            best = max(best, min(match, numpy.isin(get_cells(numpy.floor(second @ mirror / CELL_SIZE)), first_cells).mean()))
    return best


def check_part(path):
    description = archive.read(names[path]).decode("latin1").split("\n", 1)[0].strip()[2:]
    # Other names are patterns, positions of moving parts and assemblies, which often only differ in their colors.
    if not re.fullmatch(r"ldraw/parts/\d+[a-z]?\.dat", path) or description[:1] in "~_=|" or "Pattern" in description:
        return None
    vertices = get_vertices(path)
    if not 0 < len(vertices) <= MAX_VERTICES or get_match(vertices, vertices) >= SYMMETRIC_MATCH:
        return None
    return path, " ".join(description.lower().split()), len(vertices), sorted(vertices.max(0) - vertices.min(0))


def check_pair(paths):
    return paths, get_match(get_vertices(paths[0]), get_vertices(paths[1]))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("library", help="ZIP file with the LDraw library")
    arguments = parser.parse_args()
    open_library(arguments.library)

    def swap_sides(description):
        return re.sub(r"\b(left|right)\b", lambda match: "right" if match[1] == "left" else "left", description)

    with multiprocessing.Pool(initializer=open_library, initargs=(arguments.library,)) as pool:
        paths = sorted(name for name in names if name.startswith("ldraw/parts/") and name.count("/") == 2 and name.endswith(".dat"))
        parts = sorted(part for part in pool.imap_unordered(check_part, paths, chunksize=40) if part)
        descriptions = {part[1] for part in parts}
        parts = [part for part in parts if swap_sides(part[1]) == part[1] or swap_sides(part[1]) not in descriptions]
        pairs = [(first[0], second[0]) for first, second in itertools.combinations(parts, 2)
                 if abs(first[2] - second[2]) <= 0.05 * first[2] + 4 and max(abs(a - b) for a, b in zip(first[3], second[3])) < 0.6]
        print(f"{len(parts)} parts without a mirror image, {len(pairs)} pairs of the same size", file=sys.stderr)
        twins = sorted(paths for paths, match in pool.imap_unordered(check_pair, pairs, chunksize=10) if match >= TWIN_MATCH)

    # Several parts with the same shape are variants with different details, not a left and a right one.
    uses = collections.Counter(path for pair in twins for path in pair)
    print("# Parts that are mirror images of each other without saying so in their names, made by tools/mirror_twins.py")
    for first, second in twins:
        if uses[first] == 1 and uses[second] == 1:
            print(first.rsplit("/", 1)[1], second.rsplit("/", 1)[1])


if __name__ == "__main__":
    main()
