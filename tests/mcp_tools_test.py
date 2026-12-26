#!/usr/bin/env python3
"""Tests of the scripts in tools/mcp that don't need LeoCAD."""

import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "mcp"))
sys.dont_write_bytecode = True

import mpd_import
from leocad_client import ToolError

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

    def test_circle(self):
        text = "".join("0 FILE %s.ldr\n1 4%s%s.ldr\n" % (first, MATRIX, second) for first, second in ("ab", "bc", "ca"))

        with self.assertRaisesRegex(ToolError, "contains itself"):
            mpd_import.sort_sections(self.scan(text)[0])


if __name__ == "__main__":
    unittest.main()
