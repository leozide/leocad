#!/usr/bin/env python3
"""Tests of the scripts in tools/mcp that don't need LeoCAD."""

import argparse
import contextlib
import io
import os
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "mcp"))
sys.dont_write_bytecode = True

import leocad_client
import mpd_import
from leocad_client import ToolError

try:
    import numpy
    import grid_check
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
        text = "0 FILE a.ldr\r\n1 4" + MATRIX + "my wall.ldr\r\n1 4" + MATRIX + "My Wall.ldr\r\n0 !GLOWBRICKS {\"x\":1}\r\n0 NOFILE\r\n0 ignored\r\n0 FILE my wall.ldr\n3 4 0 0 0 1 0 0 0 0 1\n0 !DATA a.png\n0 !: AAAA\n"
        sections, warnings, texts = self.scan(text)
        self.assertEqual([section.name for section in sections], ["a.ldr", "my wall.ldr"])
        self.assertEqual(sections[0].references, {"my wall.ldr": 2})
        self.assertEqual([section.pieces for section in sections], [2, 0])
        self.assertEqual([section.geometry for section in sections], [False, True])
        self.assertEqual(texts[0], "1 4" + MATRIX + "my wall.ldr\r\n1 4" + MATRIX + "My Wall.ldr\r\n0 !GLOWBRICKS {\"x\":1}\r\n")
        self.assertEqual(texts[1], "3 4 0 0 0 1 0 0 0 0 1\n")
        self.assertEqual(len(warnings), 1)

    def test_lines_before_models(self):
        """They don't belong to a model."""
        sections, warnings, _ = self.scan("0 Title\n\n0 Author\n0 FILE a.ldr\n0 Other\n")
        self.assertEqual([section.name for section in sections], ["a.ldr"])
        self.assertEqual(warnings, ["2 lines before the first model were left out"])
        self.assertEqual(self.scan("\n0 FILE a.ldr\n0 Other\n")[1], [])
        self.assertEqual(self.scan("0 Title\n1 4" + MATRIX + "3001.dat\n0 NOFILE\n")[1], [])

    def test_unnamed_model(self):
        """It's called like the file, in LeoCAD too."""
        piece = "1 4" + MATRIX + "3001.dat\n"
        sections, warnings, texts = self.scan("0 Title\n" + piece + "0 NOFILE\n0 FILE a.ldr\n" + piece)
        self.assertEqual([section.name for section in sections], ["default.ldr", "a.ldr"])
        self.assertEqual(warnings, [])
        self.assertEqual(texts, ["0 Title\n" + piece, piece])

    def test_errors(self):
        """LeoCAD doesn't open these files, and pieces must not get lost without an error."""
        piece = "1 4" + MATRIX + "3001.dat\n"
        model = "0 FILE a.ldr\n" + piece

        for text, error in (
            (model + "0 FILE A.ldr\n" + piece, "line 3: duplicate model 'A.ldr'"),
            (model + "0 NOFILE\n0 Comment\n" + piece, "line 5: piece reference outside a model"),
            (model + "0 !DATA a.png\n0 !: AAAA\n" + piece, "line 5: piece reference outside a model"),
            (piece + model, "line 2: geometry before the first FILE statement"),
            ("3 16 0 0 0 1 0 0 0 0 1\n" + model, "line 2: geometry before the first FILE statement"),
            (piece + "0 NOFILE\n0 FILE Default.ldr\n" + piece, "line 3: duplicate model 'Default.ldr'"),
        ):
            with self.subTest(text), self.assertRaises(ToolError) as context:
                self.scan(text)

            self.assertIn(error, str(context.exception))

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


class InstanceTest(unittest.TestCase):
    def start(self, **options):
        """Returns the client, and the command and the environment that it would start LeoCAD with."""
        with tempfile.TemporaryDirectory() as directory, mock.patch.dict(os.environ, {"LEOCAD_MCP_TOKEN": "outside"}), \
                mock.patch("subprocess.Popen") as popen, mock.patch.object(leocad_client.Instance, "wait_until_ready", return_value=0), \
                mock.patch.object(leocad_client.Instance, "watch_memory"):
            instance = leocad_client.Instance("leocad", None, directory, **options)
            instance.log.close()

        return instance, popen.call_args[0][0], popen.call_args[1]["env"]

    def test_token(self):
        """Other users of the computer can connect to the port, but they can't see the environment."""
        instance, command, environment = self.start()
        self.assertGreaterEqual(len(instance.token or ""), 32)
        self.assertNotIn(instance.token, " ".join(command))
        self.assertEqual(environment["LEOCAD_MCP_TOKEN"], instance.token)
        self.assertNotEqual(self.start()[0].token, instance.token)

    def test_no_update_check(self):
        """The scripts must not contact other computers."""
        self.assertEqual(self.start()[2]["LEOCAD_NO_UPDATE_CHECK"], "1")

    def test_debugger(self):
        self.assertNotIn("--exec", self.start()[1])
        self.assertIn("--exec", self.start(debugger=True)[1])

    def test_import_token(self):
        for environment, expected in (({"LEOCAD_MCP_TOKEN": "variable"}, "variable"), ({}, "option")):
            with mock.patch.dict(os.environ, environment), mock.patch.object(sys, "argv", ["mpd_import.py", "a.mpd", "--token", "option"]), \
                    mock.patch.object(leocad_client, "Client", side_effect=ToolError("stop")) as client, contextlib.redirect_stderr(io.StringIO()):
                if not environment:
                    os.environ.pop("LEOCAD_MCP_TOKEN", None)

                self.assertEqual(mpd_import.main(), 1)

            self.assertEqual(client.call_args[0][1], expected)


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


@unittest.skipUnless(numpy, "needs numpy")
class GridTest(unittest.TestCase):
    def check(self, text, model=None, ground=None):
        with tempfile.NamedTemporaryFile("w", suffix=".mpd", delete=False) as file:
            file.write(text)

        self.addCleanup(os.remove, file.name)
        models, first = grid_check.read(file.name)
        boxes, studs, unknown = grid_check.collect(models, model or first)
        return grid_check.check(boxes, studs, ground), unknown

    def numbers(self, text, **options):
        result, _ = self.check(text, **options)
        return result["parts"], result["overlaps"], result["loose"]

    def test_wall(self):
        plate = "1 4 %d %d %d 1 0 0 0 1 0 0 0 1 3020.dat\n"
        self.assertEqual(self.numbers(plate % (0, -8, 0) + plate % (40, -16, 0)), (2, 0, 0))
        self.assertEqual(self.numbers(plate % (0, -8, 0) + plate % (80, -16, 0)), (2, 0, 1))
        self.assertEqual(self.numbers(plate % (0, -8, 0) + plate % (0, -24, 0)), (2, 0, 1))
        self.assertEqual(self.numbers(plate % (0, -8, 0) + plate % (60, -8, 0)), (2, 1, 0))
        self.assertEqual(self.numbers(plate % (0, -8, 0) + plate % (0, -8, 0)), (2, 1, 0))
        self.assertEqual(self.numbers(plate % (0, -8, 0) + plate % (0, -24, 0), ground=-16), (2, 0, 0))

    def test_tile_has_no_studs(self):
        text = "1 4 0 -8 0 1 0 0 0 1 0 0 0 1 %s.dat\n1 4 0 -16 0 1 0 0 0 1 0 0 0 1 3022.dat\n"
        self.assertEqual(self.numbers(text % "3022"), (2, 0, 0))
        self.assertEqual(self.numbers(text % "3068b"), (2, 0, 1))

    def test_hanging(self):
        # The last plate only hangs on the studs of the first one's neighbor above it.
        text = "1 4 10 -24 10 1 0 0 0 1 0 0 0 1 3005.dat\n1 4 40 -32 10 1 0 0 0 1 0 0 0 1 3710.dat\n1 4 70 -24 10 1 0 0 0 1 0 0 0 1 3024.dat\n"
        self.assertEqual(self.numbers(text), (3, 0, 0))

    def test_submodels(self):
        # A quarter turn makes the 1x4 plate long in z. The submodel is used twice and stands on itself.
        text = "0 FILE Main.ldr\n1 16 0 0 0 0 0 -1 0 1 0 1 0 0 Sub.ldr\n1 16 0 -8 0 0 0 -1 0 1 0 1 0 0 sub.ldr\n0 NOFILE\n0 FILE sub.ldr\n1 4 40 -8 10 1 0 0 0 1 0 0 0 1 3710.DAT\n"
        self.assertEqual(self.numbers(text), (2, 0, 0))
        self.assertEqual(self.numbers(text, model="sub.ldr"), (1, 0, 0))
        self.assertEqual(self.numbers(text + "0 FILE x.ldr\n1 1 0 0 0 1 0 0 0 1 0 0 0 1 main.ldr\n1 1 -10 -16 70 1 0 0 0 1 0 0 0 1 3024.dat\n", model="x.ldr")[:2], (3, 1))

        with self.assertRaises(ValueError):
            self.check("0 FILE a.ldr\n1 4" + MATRIX + "b.ldr\n0 FILE b.ldr\n1 4" + MATRIX + "a.ldr\n")

    def test_not_checked(self):
        text = "1 4 10 -8 10 1 0 0 0 1 0 0 0 1 3024.dat\n1 4 30 -8 10 1 0 0 0 1 0 0 0 1 3024.dat\n1 4 5 -8 10 1 0 0 0 1 0 0 0 1 3024.dat\n"
        text += "1 4 10 -8 10 1 0 0 0 1 0 0 0 1 3039.dat\n1 4 10 -8 10 1 0 0 0 0 1 0 -1 0 3024.dat\n"
        result, unknown = self.check(text)
        self.assertEqual((result["parts"], result["off_grid"], result["overlaps"]), (2, 1, 0))
        self.assertEqual(unknown, {"3039.dat": 1, "turned or scaled parts": 1})

    def test_random(self):
        for seed in range(20):
            generator = numpy.random.default_rng(seed)
            names = ["3024", "3023b", "3020", "3070b", "3068b", "3005", "3001"]
            text, owners, pieces = "", {}, []

            for index in range(60):
                name = names[generator.integers(len(names))]
                width, depth, height, studs = grid_check.PARTS[name + ".dat"]
                turn = bool(generator.integers(2))
                size = (depth, width) if turn else (width, depth)
                x, z, level = (int(value) for value in generator.integers(0, (14, 14, 6)))
                text += "1 4 %d %d %d %s %s.dat\n" % (x * 20 + size[0] * 10, -8 * (level + height), z * 20 + size[1] * 10, "0 0 -1 0 1 0 1 0 0" if turn else "1 0 0 0 1 0 0 0 1", name)
                cells = {(x + i, z + j, level + k) for i in range(size[0]) for j in range(size[1]) for k in range(height)}
                pieces.append((cells, level, height, studs))

                for cell in cells:
                    owners.setdefault(cell, []).append(index)

            overlapping = any(len(owner) > 1 for owner in owners.values())
            result, _ = self.check(text)
            self.assertEqual(result["overlaps"] > 0, overlapping)

            if overlapping:
                # Try again without the parts that share a cell with an earlier one.
                kept, used, lines = [], set(), text.splitlines(True)

                for index, piece in enumerate(pieces):
                    if not piece[0] & used:
                        used |= piece[0]
                        kept.append(index)

                text = "".join(lines[index] for index in kept)
                pieces = [pieces[index] for index in kept]
                result, _ = self.check(text)
                self.assertEqual(result["overlaps"], 0)

            lowest = min(piece[1] for piece in pieces)
            held = {index for index, piece in enumerate(pieces) if piece[1] == lowest}
            size = 0

            while size != len(held):
                size = len(held)

                for low, (cells, _, _, studs) in enumerate(pieces):
                    for high, (others, level, _, _) in enumerate(pieces):
                        if studs and (low in held) != (high in held) and any((x, z, y - 1) in cells for x, z, y in others if y == level):
                            held |= {low, high}

            self.assertEqual((result["parts"], result["loose"]), (len(pieces), len(pieces) - len(held)), seed)


if __name__ == "__main__":
    unittest.main()
