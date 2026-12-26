#!/usr/bin/env python3
"""Tests of the scripts in tools/mcp that don't need LeoCAD."""

import argparse
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "mcp"))
sys.dont_write_bytecode = True

import mpd_import
from leocad_client import ToolError

try:
    import numpy
    import voxels2mpd
except ImportError:
    numpy = None

MATRIX = " 0 0 0 1 0 0 0 1 0 0 0 1 "


class ImportTest(unittest.TestCase):
    def scan(self, text):
        with tempfile.NamedTemporaryFile(suffix=".mpd", delete=False) as file:
            file.write(text if isinstance(text, bytes) else text.encode())

        self.addCleanup(os.remove, file.name)
        sections, warnings = mpd_import.scan(file.name, "default.ldr")

        with open(file.name, "rb") as file:
            data = file.read()

        return sections, warnings, [data[section.begin:section.end].decode("latin-1") for section in sections]

    def test_sections(self):
        text = "0 FILE a.ldr\r\n1 4" + MATRIX + "my wall.ldr\r\n1 4" + MATRIX + "My Wall.ldr\r\n0 !GLOWBRICKS {\"x\":1}\r\n0 NOFILE\r\n1 4" + MATRIX + "ignored.dat\r\n0 FILE my wall.ldr\n3 4 0 0 0 1 0 0 0 0 1\n0 !DATA a.png\n0 !: AAAA\n"
        sections, warnings, texts = self.scan(text)
        self.assertEqual([section.name for section in sections], ["a.ldr", "my wall.ldr"])
        self.assertEqual(sections[0].references, {"my wall.ldr": 2})
        self.assertEqual([section.pieces for section in sections], [2, 0])
        self.assertEqual([section.geometry for section in sections], [False, True])
        self.assertEqual(texts[0], "1 4" + MATRIX + "my wall.ldr\r\n1 4" + MATRIX + "My Wall.ldr\r\n0 !GLOWBRICKS {\"x\":1}\r\n")
        self.assertEqual(texts[1], "3 4 0 0 0 1 0 0 0 0 1\n")
        self.assertEqual(len(warnings), 1)

    def test_one_model(self):
        sections, _, texts = self.scan("0 Title\n1 4" + MATRIX + "3001.dat")
        self.assertEqual([section.name for section in sections], ["default.ldr"])
        self.assertEqual(texts, ["0 Title\n1 4" + MATRIX + "3001.dat"])

    def test_text_encoding(self):
        sections, _, _ = self.scan(b"0 FILE M\xfchle.ldr\n")
        self.assertEqual(sections[0].name, "M\u00fchle.ldr")
        sections, _, _ = self.scan("0 FILE M\u00fchle.ldr\n")
        self.assertEqual(sections[0].name, "M\u00fchle.ldr")

    def test_order(self):
        text = ""

        for name, children in (("root", "bc"), ("b", "d"), ("c", "db"), ("d", ""), ("unused", "d")):
            text += "0 FILE %s.ldr\n" % name + "".join("1 4" + MATRIX + child.upper() + ".ldr\n" for child in children) + "1 4" + MATRIX + "3001.dat\n"

        ordered = mpd_import.sort_sections(self.scan(text)[0])
        self.assertEqual([section.name for section in ordered], ["d.ldr", "b.ldr", "c.ldr", "root.ldr", "unused.ldr"])
        self.assertEqual(mpd_import.count_parts(ordered, set())["root.ldr"], 1 + 2 + (1 + 1 + 2))
        self.assertEqual(mpd_import.count_parts(ordered, {"b.ldr"})["root.ldr"], 1 + 1 + (1 + 1 + 1))

    def test_deep_order(self):
        text = "".join("0 FILE %d.ldr\n1 4%s%d.ldr\n" % (index, MATRIX, index + 1) for index in range(5000))
        self.assertEqual(mpd_import.sort_sections(self.scan(text)[0])[0].name, "4999.ldr")

    def test_start_project(self):
        """The file that names the main model is next to the saved one, or its folder would be written to the saved file."""
        with tempfile.TemporaryDirectory() as directory:
            opened = []

            class Client:
                def call(self, tool, arguments=None):
                    if tool == "open_project":
                        opened.append((os.path.dirname(arguments["path"]), open(arguments["path"]).read()))

                    return {"structuredContent": {"file": "", "modified": False, "models": [{"pieces": 0}]}}, 0

            options = argparse.Namespace(file="a.mpd", save=os.path.join(directory, "b.mpd"))
            importer = mpd_import.Importer(options, Client())
            importer.prepare_project(mpd_import.Section("root.ldr", 0))
            self.assertEqual(opened, [(directory, "0 FILE root.ldr\n0 NOFILE\n")])
            self.assertEqual(len(os.listdir(directory)), 1)
            importer.remove_start_file()
            self.assertEqual(os.listdir(directory), [])

    def test_circle(self):
        text = "".join("0 FILE %s.ldr\n1 4%s%s.ldr\n" % (first, MATRIX, second) for first, second in ("ab", "bc", "ca"))

        with self.assertRaisesRegex(ToolError, "contains itself"):
            mpd_import.sort_sections(self.scan(text)[0])


@unittest.skipUnless(numpy, "needs numpy")
class VoxelTest(unittest.TestCase):
    def check(self, voxels, tiles=True):
        """Looks at each piece without using the code that finds loose groups. Returns the pieces."""
        builder = voxels2mpd.Builder(voxels, tiles)
        builder.build()
        pieces = builder.result()
        owners = {}

        for index, piece in enumerate(pieces):
            self.assertIn((min(piece.width, piece.depth), max(piece.width, piece.depth)), voxels2mpd.TILES if piece.tile else voxels2mpd.PLATES)

            for x in range(piece.x, piece.x + piece.width):
                for y in range(piece.y, piece.y + piece.depth):
                    self.assertNotIn((x, y, piece.z), owners)
                    owners[x, y, piece.z] = index

        for z, y, x in numpy.argwhere(voxels).tolist():
            self.assertIn((x, y, z), owners)

        bottom = min(piece.z for piece in pieces)
        held = [index for index, piece in enumerate(pieces) if piece.z == bottom]
        found = set(held)
        links = {index: set() for index in range(len(pieces))}

        for (x, y, z), index in owners.items():
            above = owners.get((x, y, z + 1))

            if above is not None and not pieces[index].tile:
                links[index].add(above)
                links[above].add(index)

        for index in held:
            new = links[index] - found
            found |= new
            held.extend(new)

        self.assertEqual(len(found), len(pieces))
        return pieces

    def test_block(self):
        voxels = numpy.full((6, 32, 32), 1, numpy.uint8)
        pieces = self.check(voxels)
        self.assertEqual(sum(piece.width * piece.depth for piece in pieces), 6 * 32 * 32)
        self.assertLess(len(pieces), 6 * 32 * 32 / 8)
        self.assertTrue(all(piece.tile == (piece.z == 5) for piece in pieces))
        self.assertFalse(any(piece.tile for piece in self.check(voxels, False)))

    def test_colors(self):
        voxels = numpy.random.default_rng(1).integers(1, 4, (4, 20, 20), numpy.uint8)

        # Colors can only be different where nobody can see it, or where a piece had to be changed to hold another one.
        wrong = sum(int((voxels[piece.z, piece.y:piece.y + piece.depth, piece.x:piece.x + piece.width] != piece.color).any()) for piece in self.check(voxels) if piece.z == 3)
        self.assertLess(wrong, 10)

    def test_overhang(self):
        voxels = numpy.zeros((12, 20, 40), numpy.uint8)
        voxels[:10, 8:12, :8] = 1
        voxels[10, 5:15, :] = 2  # One layer that is much longer than a part.
        voxels[3, 0:2, 30:40] = 3  # There is nothing next to it.
        self.check(voxels)

    def test_random(self):
        for seed in range(6):
            generator = numpy.random.default_rng(seed)
            voxels = generator.integers(1, 5, (8, 16, 16), numpy.uint8)
            voxels[generator.random(voxels.shape) > (0.02, 0.1, 0.3, 0.5, 0.7, 0.9)[seed]] = 0
            self.check(voxels, seed != 3)

    def test_split(self):
        pieces = [voxels2mpd.Piece(x, y, z, 1, 1, 1, False) for x in range(30) for y in range(20) for z in range(10)]
        parts = voxels2mpd.split(pieces, 2000)
        self.assertEqual(sorted(piece for part in parts for piece in part), sorted(pieces))
        self.assertEqual([len(part) for part in parts], [2000] * 3)


if __name__ == "__main__":
    unittest.main()
