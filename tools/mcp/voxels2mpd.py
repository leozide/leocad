#!/usr/bin/env python3
"""Builds a model of colored voxels with plates and tiles, and writes it as an LDraw file for mpd_import.py. Needs numpy.

    tools/mcp/voxels2mpd.py v.raw meta.json city.mpd

A voxel is as large as a 1x1 plate. The raw file has one byte for each voxel, in the order x + NX * (y + NY * z) with z up, which is
0 for an empty one or an index in the palette. The JSON file has "dim": [NX, NY, NZ] and "pal": [null, {"color": "#rrggbb"}, ...].

The pieces of each layer are as large as possible, but preferably across the joints of the layer below. Then every group of
pieces that studs don't connect to the ground is joined with its neighbors by another division into pieces, by a plate below or
a tile above it, or by a column of transparent plates if there is nothing next to it.
"""

import argparse
import collections
import heapq
import json
import os
import re
import sys
import time

import numpy

# The longer side of all parts is along the x axis.
PLATES = {(1, 1): "3024", (1, 2): "3023", (1, 3): "3623", (1, 4): "3710", (1, 6): "3666", (1, 8): "3460", (2, 2): "3022", (2, 3): "3021", (2, 4): "3020",
          (2, 6): "3795", (2, 8): "3034", (4, 4): "3031", (4, 6): "3032", (4, 8): "3035"}
TILES = {(1, 1): "3070b", (1, 2): "3069b", (1, 3): "63864", (1, 4): "2431", (1, 6): "6636", (1, 8): "4162", (2, 2): "3068b", (2, 4): "87079"}
WINDOW = 8  # Length of the largest part.
MAX_BORDERS = 12  # Number of places where the script tries to join a group.
SUPPORT_COLOR = "47"
SECTION_PIECES = 2000
FIELD_SECTIONS = 50


def orientations(parts):
    """All sizes as (size along x, size along y), the largest ones first."""
    sizes = {size for short, long in parts for size in ((short, long), (long, short))}
    return sorted(sizes, key=lambda size: (-size[0] * size[1], size))


PLATE_SIZES = orientations(PLATES)
TILE_SIZES = orientations(TILES)
POWERS = 1 << numpy.arange(WINDOW)

Piece = collections.namedtuple("Piece", "x y z width depth color tile")


class Builder:
    def __init__(self, voxels, tiles=True):
        """The array has the axes z, y and x."""
        filled = numpy.flatnonzero(voxels.any(axis=(1, 2)))

        if not len(filled):
            raise ValueError("there are no voxels")

        # The space around the voxels makes it unnecessary to check whether a window is inside.
        self.bottom = int(filled[0])
        voxels = voxels[self.bottom:filled[-1] + 1]
        self.colors = numpy.pad(voxels, ((1, 2), (WINDOW, WINDOW), (WINDOW, WINDOW)))
        self.owners = numpy.zeros(self.colors.shape, numpy.int32)
        self.pieces = [None]
        self.tiles = tiles
        self.statistics = collections.Counter()
        solid = self.colors != 0
        solid[0] = True  # Nobody sees what is on the ground.
        hidden = solid.copy()

        for axis in range(3):
            for shift in (-1, 1):
                hidden &= numpy.roll(solid, shift, axis)

        self.hidden = hidden

    def add(self, piece):
        self.pieces.append(piece)
        self.owners[self.cells(piece)] = len(self.pieces) - 1
        return len(self.pieces) - 1

    @staticmethod
    def cells(piece, up=0):
        return numpy.s_[piece.z + up, piece.y:piece.y + piece.depth, piece.x:piece.x + piece.width]

    def remove(self, index):
        self.owners[self.cells(self.pieces[index])] = 0
        self.pieces[index] = None

    def cover(self, z, y_range, x_range):
        """Fills the cells without a piece in a part of a layer. Returns the new pieces."""
        area = numpy.s_[z, y_range[0]:y_range[1], x_range[0]:x_range[1]]
        starts = numpy.argwhere((self.colors[area] != 0) & (self.owners[area] == 0)) + (y_range[0], x_range[0])
        added = []

        for y, x in starts.tolist():
            if self.owners[z, y, x]:
                continue

            window = numpy.s_[z, y:y + WINDOW, x:x + WINDOW]
            above = numpy.s_[z + 1, y:y + WINDOW, x:x + WINDOW]
            color = int(self.colors[z, y, x])
            tile = self.tiles and not self.colors[z + 1, y, x]
            free = (self.owners[window] == 0) & ((self.colors[window] == color) | self.hidden[window])

            if self.tiles:
                free &= (self.colors[above] == 0) == tile

            rows = (free @ POWERS).tolist()
            below = self.owners[z - 1, y:y + WINDOW + 1, x:x + WINDOW + 1].tolist()
            best, best_score = None, 0

            for width, depth in TILE_SIZES if tile else PLATE_SIZES:
                if width * depth * 2 <= best_score:  # No smaller part can have a better score.
                    break

                mask = (1 << width) - 1

                if any(row & mask != mask for row in rows[:depth]):
                    continue

                supports = {owner for row in below[:depth] for owner in row[:width]}
                supports.discard(0)
                joints = sum(row[width - 1] != row[width] != 0 for row in below[:depth]) / depth
                joints += sum(first != second != 0 for first, second in zip(below[depth - 1][:width], below[depth])) / width
                score = width * depth * (1 + 0.2 * min(len(supports), 5) - 0.3 * joints) + (0.1 if (width > depth) == bool(z % 2) else 0)

                if score > best_score:
                    best, best_score = (width, depth), score

            added.append(self.add(Piece(x, y, z, best[0], best[1], color, tile)))

        return added

    def neighbors(self, index):
        """The pieces that are connected to a piece by studs."""
        piece = self.pieces[index]
        found = set()

        if not piece.tile:
            found.update(self.owners[self.cells(piece, 1)].ravel().tolist())

        found.update(owner for owner in set(self.owners[self.cells(piece, -1)].ravel().tolist()) if owner and not self.pieces[owner].tile)
        found.discard(0)
        return found

    def is_held(self, index, known):
        """Follows the connections to the ground, always from the lowest piece that was found.
        Pieces that are held are added to the known ones, which are only valid until the next change."""
        queue = [(self.pieces[index].z, index)]
        visited = {index}

        while queue:
            z, current = heapq.heappop(queue)

            if z == 1 or current in known:
                known |= visited
                return True

            for neighbor in self.neighbors(current):
                if neighbor not in visited:
                    visited.add(neighbor)
                    heapq.heappush(queue, (self.pieces[neighbor].z, neighbor))

        return False

    def loose_groups(self):
        """All pieces that aren't connected to the ground, as lists of pieces that are connected to each other."""
        count = len(self.pieces)
        parents = list(range(count))
        studs = numpy.array([piece is not None and not piece.tile for piece in self.pieces])

        def find(item):
            while parents[item] != item:
                parents[item] = parents[parents[item]]
                item = parents[item]

            return item

        for z in range(1, len(self.owners) - 1):
            lower, upper = self.owners[z], self.owners[z + 1]
            connected = (upper != 0) & studs[lower]

            for pair in numpy.unique(lower[connected].astype(numpy.int64) * count + upper[connected]).tolist():
                first, second = find(pair // count), find(pair % count)
                parents[max(first, second)] = min(first, second)

        held = {find(index) for index, piece in enumerate(self.pieces) if piece and piece.z == 1}
        groups = collections.defaultdict(list)

        for index, piece in enumerate(self.pieces):
            if piece and find(index) not in held:
                groups[find(index)].append(index)

        return list(groups.values())

    def borders(self, group):
        """Pairs of cells next to each other where one is in the group and the other one in another piece."""
        members = set(group)

        for index in group:
            piece = self.pieces[index]
            cells = [(piece.x + i, y, piece.x + i, y + dy) for y, dy in ((piece.y, -1), (piece.y + piece.depth - 1, 1)) for i in range(piece.width)]
            cells += [(x, piece.y + i, x + dx, piece.y + i) for x, dx in ((piece.x, -1), (piece.x + piece.width - 1, 1)) for i in range(piece.depth)]

            for x, y, other_x, other_y in cells:
                other = int(self.owners[piece.z, other_y, other_x])

                if other and other not in members:
                    yield piece.z, (x, y), (other_x, other_y), other

    @staticmethod
    def placements(sizes, first, second):
        """Places where a part covers two cells next to each other, the smallest parts first."""
        left, right = sorted((first[0], second[0]))
        front, back = sorted((first[1], second[1]))

        for width, depth in reversed(sizes):
            for x in range(right - width + 1, left + 1):
                for y in range(back - depth + 1, front + 1):
                    yield x, y, width, depth

    def join_in_layer(self, members, z, first, second, any_color):
        """Replaces the pieces at two cells by others, so that one of them covers both. Returns True if that holds the first cell."""
        for color in {int(self.colors[z, first[1], first[0]]), int(self.colors[z, second[1], second[0]])}:
            for x, y, width, depth in self.placements(PLATE_SIZES, first, second):
                cells = numpy.s_[z, y:y + depth, x:x + width]
                colors = self.colors[cells]

                if not colors.all() or not (any_color or ((colors == color) | self.hidden[cells]).all()):
                    continue

                above, below = (numpy.s_[z + up, y:y + depth, x:x + width] for up in (1, -1))

                # The new piece can only be held by something else above or below it.
                if members.issuperset(self.owners[above].ravel().tolist() + self.owners[below].ravel().tolist()):
                    continue

                tile = self.tiles and (min(width, depth), max(width, depth)) in TILES and not self.colors[above].any()
                old = [(index, self.pieces[index]) for index in set(self.owners[cells].ravel().tolist())]
                affected = {neighbor for index, _ in old for neighbor in self.neighbors(index)}
                known = set()
                affected = {index for index in affected if self.is_held(index, known)}
                count = len(self.pieces)

                for index, _ in old:
                    self.remove(index)

                bridge = self.add(Piece(x, y, z, width, depth, color, tile))
                area = [piece for _, piece in old]
                added = self.cover(z, (min(piece.y for piece in area), max(piece.y + piece.depth for piece in area)), (min(piece.x for piece in area), max(piece.x + piece.width for piece in area)))

                known = set()

                if all(self.is_held(index, known) for index in (bridge, *added, *affected) if self.pieces[index]):
                    return True

                for index in range(count, len(self.pieces)):
                    self.remove(index)

                del self.pieces[count:]

                for index, piece in old:
                    self.pieces[index] = piece
                    self.owners[self.cells(piece)] = index

        return False

    def join_with_plate(self, members, z, first, second, up):
        """Adds a plate below two pieces or a tile on top of them, if there is space for it."""
        if z + up < 1:
            return False

        lower = [int(self.owners[z, y, x]) for x, y in (first, second)]

        for x, y, width, depth in self.placements(TILE_SIZES if up > 0 else PLATE_SIZES, first, second):
            cells = numpy.s_[z + up, y:y + depth, x:x + width]

            if self.colors[cells].any():
                continue

            if up > 0:
                for index in lower:
                    self.pieces[index] = self.pieces[index]._replace(tile=False)

                if z + 2 == len(self.colors):
                    self.grow()

            color = int(self.colors[z, first[1], first[0]])
            self.colors[cells] = color
            self.add(Piece(x, y, z + up, width, depth, color, up > 0 and self.tiles))
            return True

        return False

    def grow(self):
        layers = ((0, 1), (0, 0), (0, 0))
        self.colors, self.owners, self.hidden = (numpy.pad(array, layers) for array in (self.colors, self.owners, self.hidden))

    def add_column(self, group):
        """Puts transparent plates below a group, down to another piece or to the ground."""
        piece = self.pieces[min(group, key=lambda index: self.pieces[index].z)]
        z = piece.z - 1

        while z > 0 and not self.owners[z, piece.y, piece.x]:
            self.colors[z, piece.y, piece.x] = 255
            self.add(Piece(piece.x, piece.y, z, 1, 1, 255, False))
            self.statistics["supports"] += 1
            z -= 1

        lower = int(self.owners[z, piece.y, piece.x])

        if lower:
            self.pieces[lower] = self.pieces[lower]._replace(tile=False)

    def join(self, group):
        """Connects a loose group to something that is held. Returns False if there is nothing like that next to it."""
        members = {0, *group}
        borders = []
        held = {}
        known = set()

        for z, first, second, other in self.borders(group):
            if other not in held:
                held[other] = self.is_held(other, known)

            if held[other]:
                borders.append((members, z, first, second))

        # Try different places if there are many.
        borders = borders[::len(borders) // MAX_BORDERS + 1]

        methods = (("divided again", lambda *border: self.join_in_layer(*border, False)), ("plates below", lambda *border: self.join_with_plate(*border, -1)),
                   ("tiles above", lambda *border: self.join_with_plate(*border, 1)), ("other color", lambda *border: self.join_in_layer(*border, True)))

        for name, method in methods:
            for border in borders:
                if method(*border):
                    self.statistics[name] += 1
                    return True

        return False

    def build(self):
        for z in range(1, len(self.colors) - 2):
            self.cover(z, (WINDOW, self.colors.shape[1] - WINDOW), (WINDOW, self.colors.shape[2] - WINDOW))

        while True:
            groups = self.loose_groups()

            if not groups:
                return

            self.statistics.setdefault("loose at first", len(groups))
            joined = 0

            for group in groups:
                # Another group can already hold it, or use its pieces.
                if all(self.pieces[index] for index in group) and not self.is_held(group[0], set()):
                    joined += self.join(group)

            if not joined:
                self.add_column(min(groups, key=lambda group: min(self.pieces[index].z for index in group)))

    def result(self):
        """The pieces with their place in the array of voxels."""
        return [piece._replace(x=piece.x - WINDOW, y=piece.y - WINDOW, z=piece.z - 1 + self.bottom) for piece in self.pieces if piece]


def split(pieces, limit):
    """Divides the space in halves until there are at most as many pieces as the limit in each part."""
    if len(pieces) <= limit:
        return [pieces]

    # A layer is lower than wide, so the same number of layers and studs isn't the same distance.
    centers = [[piece.x * 5 + piece.width * 2.5 for piece in pieces], [piece.y * 5 + piece.depth * 2.5 for piece in pieces], [piece.z * 2 for piece in pieces]]
    axis = max(range(3), key=lambda axis: max(centers[axis]) - min(centers[axis]))
    order = sorted(range(len(pieces)), key=lambda index: (centers[axis][index], index))
    parts = -(-len(pieces) // limit)
    middle = len(pieces) * (parts // 2) // parts
    return split([pieces[index] for index in order[:middle]], limit) + split([pieces[index] for index in order[middle:]], limit)


def piece_line(piece, origin, colors):
    size = min(piece.width, piece.depth), max(piece.width, piece.depth)
    matrix = "0 0 1 0 1 0 -1 0 0" if piece.depth > piece.width else "1 0 0 0 1 0 0 0 1"
    x, y, z = (piece.x - origin[0]) * 20 + piece.width * 10, -8 * (piece.z - origin[2] + 1), (piece.y - origin[1]) * 20 + piece.depth * 10
    return "1 %s %d %d %d %s %s.dat" % (colors[piece.color], x, y, z, matrix, (TILES if piece.tile else PLATES)[size])


def write_mpd(file, name, pieces, colors):
    """Sections of pieces in fields in the root. The origin of each one is its corner, so that the numbers are small."""
    fields = split(pieces, SECTION_PIECES * FIELD_SECTIONS)
    sections = []

    def corner(items):
        return tuple(min(getattr(piece, axis) for piece in items) for axis in "xyz")

    def reference(origin, parent, model):
        return "1 16 %d %d %d 1 0 0 0 1 0 0 0 1 %s\n" % ((origin[0] - parent[0]) * 20, (parent[2] - origin[2]) * 8, (origin[1] - parent[1]) * 20, model)

    def begin(model, title):
        file.write("0 FILE %s\n0 %s\n0 Name: %s\n" % (model, title, model))

    begin(name + ".ldr", name)

    for index, field in enumerate(fields):
        file.write(reference(corner(field), (0, 0, 0), "%s-field-%03d.ldr" % (name, index + 1)))

    file.write("0 NOFILE\n")

    for index, field in enumerate(fields):
        model = "%s-field-%03d" % (name, index + 1)
        begin(model + ".ldr", "%s field %d" % (name, index + 1))

        for number, section in enumerate(split(field, SECTION_PIECES)):
            section_model = "%s-%03d.ldr" % (model.replace("-field-", "-section-"), number + 1)
            file.write(reference(corner(section), corner(field), section_model))
            sections.append((section_model, section))

        file.write("0 NOFILE\n")

    for model, section in sections:
        begin(model, model[:-4])
        section.sort(key=lambda piece: (piece.z, piece.y, piece.x))
        origin = corner(section)
        file.writelines(piece_line(piece, origin, colors) + "\n" for piece in section)
        file.write("0 NOFILE\n")

    return len(fields), len(sections)


def palette_colors(palette):
    colors = {255: SUPPORT_COLOR}

    for index, entry in enumerate(palette):
        if entry is None:
            continue

        color = entry["color"] if isinstance(entry, dict) else entry

        if not re.fullmatch("#[0-9a-fA-F]{6}", color) or index in (0, 255):
            raise ValueError("invalid color %r at index %d of the palette" % (color, index))

        colors[index] = "0x2" + color[1:].upper()

    return colors


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("raw", help="file with the voxels")
    parser.add_argument("meta", help="JSON file with the size and the colors")
    parser.add_argument("output", help="LDraw file to write")
    parser.add_argument("--name", help="name of the models, default: the name of the output")
    parser.add_argument("--no-tiles", dest="tiles", action="store_false", help="use plates on the surface")
    options = parser.parse_args()
    start = time.monotonic()

    try:
        with open(options.meta, encoding="utf-8") as file:
            meta = json.load(file)

        size_x, size_y, size_z = meta["dim"]
        colors = palette_colors(meta["pal"])
        voxels = numpy.fromfile(options.raw, numpy.uint8)

        if len(voxels) != size_x * size_y * size_z:
            raise ValueError("%s has %d bytes instead of %d x %d x %d" % (options.raw, len(voxels), size_x, size_y, size_z))

        unknown = [index for index in numpy.unique(voxels).tolist() if index and (index not in colors or index == 255)]

        if unknown:
            raise ValueError("the palette has no color %s" % unknown[0])

        builder = Builder(voxels.reshape(size_z, size_y, size_x), options.tiles)
        builder.build()
    except (OSError, ValueError, KeyError, TypeError) as error:
        print("Error: %s" % error, file=sys.stderr)
        return 1

    pieces = builder.result()
    name = re.sub("[^a-z0-9]+", "-", (options.name or os.path.splitext(os.path.basename(options.output))[0]).lower()).strip("-") or "model"

    with open(options.output, "w", encoding="utf-8", newline="\n") as file:
        fields, sections = write_mpd(file, name, pieces, colors)

    print(json.dumps({"pieces": len(pieces), "voxels": int(numpy.count_nonzero(voxels)), "fields": fields, "sections": sections, "loose_groups_joined": builder.statistics, "seconds": round(time.monotonic() - start, 1)}))
    return 0


if __name__ == "__main__":
    sys.exit(main())
