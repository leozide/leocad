#!/usr/bin/env python3
"""Process tests for the MCP server and the window of LeoCAD, with an X server of their own and software OpenGL.

Only uses the standard library, and what tools/mcp needs: xvfb-run and the X11 and XTest libraries.

    tests/mcp_window_test.py build/release/leocad --library library.bin [test ...]
"""

import argparse
import glob
import http.client
import json
import os
import shutil
import signal
import sys
import tempfile
import time
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "mcp"))

from leocad_client import Instance
from window_input import FrameLog, WindowInput

LEOCAD = ""
LIBRARY = ""
BRICK = "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n"


def nested_models(count, levels, near):
    """Each model uses the next one so many times, all of them in two places or, with near, all of them next to each other."""
    text = ""

    for level in range(levels):
        text += "0 FILE m%d.ldr\n" % level

        for index in range(count):
            number = index * count ** (levels - 1 - level)
            place = (number % 101, number // 101 % 37, number // 3737 % 50) if near else (index * 40 % 80, -(index % 2) * 24, 0)
            text += "1 16 %d %d %d 1 0 0 0 1 0 0 0 1 m%d.ldr\n" % (*place, level + 1)

        text += "0 NOFILE\n"

    return text + "0 FILE m%d.ldr\n1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat\n0 NOFILE\n" % levels


class WindowTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="leocad-window-")
        self.addCleanup(directory.cleanup)
        self.directory = directory.name

    def start(self, preferences=False, **variables):
        path = os.path.join(self.directory, "frames.log")
        app = Instance(LEOCAD, LIBRARY, self.directory, limit=300, preferences=preferences, variables={"LEOCAD_FRAME_LOG": path, "XDG_CURRENT_DESKTOP": "", **variables})
        self.addCleanup(app.stop)
        self.frames = FrameLog(path)

        return app

    def write_file(self, name, text):
        path = os.path.join(self.directory, name)

        with open(path, "w", encoding="ascii") as file:
            file.write(text)

        return path

    def test_submodels_in_one_place(self):
        """Files with a few KB can have half a million submodels, also with all of their bricks in the same place."""
        app = self.start()

        for count, levels, near in ((79, 3, False), (22, 4, False), (79, 3, True)):
            with self.subTest(count=count, near=near):
                path = self.write_file("nested.mpd", nested_models(count, levels, near))
                app.settle(time.monotonic() + 60)
                self.frames.read()
                start = time.monotonic()
                app.call("open_project", {"path": path, "discard_changes": True})

                # The answer doesn't wait for the window.
                self.assertEqual([frame for frame in self.frames.read() if frame["view"] == "view"], [])
                self.assertLess(time.monotonic() - start, 10)
                app.ping()
                self.assertLess(time.monotonic() - start, 30)

                start = time.monotonic()
                result, duration = app.call("get_snapshot", {"width": 320, "height": 240})
                self.assertEqual(result["content"][-1]["type"], "image")
                self.assertLess(time.monotonic() - start, 30)
                self.assertLess(app.memory()["peak_mb"], 1500)

    def test_pieces_in_one_place(self):
        """The same with 20,000 pieces with many studs directly in the model that is edited, less than 1 MB."""
        app = self.start()

        for colors in (False, True):
            with self.subTest(colors=colors):
                lines = ["1 %s 0 0 0 1 0 0 0 1 0 0 0 1 3811.dat\n" % ("0x2%06X" % index if colors else "4") for index in range(20000)]
                path = self.write_file("flat.ldr", "".join(lines))
                app.settle(time.monotonic() + 60)
                app.call("open_project", {"path": path, "discard_changes": True})
                self.assertLess(app.ping(), 15)

                for size in ((320, 240), (1280, 1024)):
                    result, duration = app.call("get_snapshot", {"width": size[0], "height": size[1]})
                    self.assertLess(duration, 15)
                    self.assertEqual(result["structuredContent"]["left_out_pieces"], 0)

    def test_clicks(self):
        """A click has to look for the piece under the mouse, also among 234,256 copies of a part with many faces."""
        app = self.start()
        path = self.write_file("nested.mpd", nested_models(22, 4, False).replace("3001.dat", "3811.dat"))
        app.call("open_project", {"path": path})
        window = WindowInput(app, self.frames)
        self.addCleanup(window.close)
        window.set_view_size(900, 700, 60)

        for x, y in ((450, 350), (400, 300), (10, 10), (500, 400)):
            window.move(x, y)
            window.click()
            window.sync()
            time.sleep(0.1)
            self.assertLess(app.ping(), 10)

        # The last click selected something.
        self.assertIn("select", app.call("undo")[0]["structuredContent"]["undone"].lower())

    def test_client_gone(self):
        """A client that doesn't wait for the answer doesn't keep LeoCAD busy."""
        app = self.start()
        path = self.write_file("nested.mpd", nested_models(79, 3, True))
        connection = http.client.HTTPConnection("127.0.0.1", app.port, timeout=10)
        message = {"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {"name": "open_project", "arguments": {"path": path}}}
        connection.request("POST", "/mcp", json.dumps(message), {"Content-Type": "application/json", "Authorization": "Bearer " + app.token})
        time.sleep(0.05)
        connection.close()
        self.assertLess(app.ping(), 30)

    def wait_for(self, condition):
        end = time.monotonic() + 20

        while not condition():
            self.assertLess(time.monotonic(), end)
            time.sleep(0.05)

    def open_save_dialog(self, app):
        """Opens the dialog of the system, which has an event loop that isn't the one of Qt. Without the GTK plugin of Qt it's the dialog of Qt."""
        window = WindowInput(app, self.frames)
        self.addCleanup(window.close)
        main = window.window
        window.focus(main)
        window.press(["Control_L", "s"])
        self.wait_for(lambda: not app.call("get_project", {})[0]["structuredContent"]["state"]["accepts_changes"])
        time.sleep(1)
        dialog = max(item for item in window.list_windows() if item[1] != main)[1]
        window.focus(dialog)

        return window

    def check_quit(self, number, name, statuses):
        """Edits a new project, opens the dialog for its file and ends LeoCAD. If there is a name, the dialog asks if it should replace the file."""
        app = self.start(QT_QPA_PLATFORMTHEME="gtk3")
        app.call("edit_model", {"ops": [{"op": "add", "part": "3001.dat", "color": 4, "position": [0, 0, 0]}]})
        window = self.open_save_dialog(app)

        if name:
            for character in name:
                window.press({"/": ["slash"], ".": ["period"], "-": ["minus"], "_": ["Shift_L", "underscore"]}.get(character, [character]))

            time.sleep(0.5)
            window.press(["Return"])
            time.sleep(1.5)

        runtime = os.path.join(self.directory, "runtime", "leocad-mcp")
        self.assertEqual(len(os.listdir(runtime)), 1)
        window.close()  # The X server ends with LeoCAD.
        os.kill(app.pid, number)
        start = time.monotonic()

        while os.path.exists("/proc/%d" % app.pid):
            self.assertLess(time.monotonic() - start, 12, "LeoCAD is still running")
            time.sleep(0.05)

        status = app.process.wait(20)
        self.assertIn(status, statuses)
        self.assertEqual(os.listdir(runtime), [])
        copies = glob.glob(os.path.join(self.directory, "data", "**", "mcp-recovery-*.mpd"), recursive=True)
        self.assertEqual(len(copies), 1)

        with open(copies[0], encoding="utf-8") as file:
            self.assertIn("3001.dat", file.read())

        os.remove(copies[0])

    def start_with_copy(self):
        """Starts LeoCAD like a user does, when there is a copy of a project with two bricks from the last time. Returns it with its window and the one of the question."""
        folder = os.path.join(self.directory, "data", "LeoCAD Software", "LeoCAD")
        os.makedirs(folder)
        self.copy = os.path.join(folder, "mcp-recovery-20260101-000000-1.mpd")

        with open(self.copy, "w", encoding="ascii") as file:
            file.write("0 FILE rescued.ldr\n" + BRICK + BRICK.replace(" 0 0 0 ", " 0 -24 0 ", 1) + "0 NOFILE\n")

        app = self.start(preferences=True)
        window = WindowInput(app, self.frames)
        self.addCleanup(window.close)

        def find_questions():
            return [item[1] for item in window.list_windows() if item[1] != window.window and item[2] > 200 and item[3] > 40]

        self.wait_for(find_questions)
        time.sleep(1)

        return app, window, find_questions()[0]

    def get_project(self, app):
        return app.call("get_project", {})[0]["structuredContent"]

    def count_pieces(self, app):
        return len(app.call("get_model", {})[0]["structuredContent"]["pieces"])

    def test_recovery_question(self):
        """The question at the start doesn't stop a client, and its answer can be about a time when there was another project."""
        app, window, question = self.start_with_copy()
        path = self.write_file("other.ldr", BRICK)
        app.call("open_project", {"path": path})
        self.assertEqual(self.count_pieces(app), 1)
        self.assertEqual(self.get_project(app)["recovery_files"], [self.copy])

        window.focus(question)
        window.press(["Return"])
        self.wait_for(lambda: self.count_pieces(app) == 2)
        project = self.get_project(app)
        self.assertEqual([model["name"] for model in project["models"]], ["rescued.ldr"])
        self.assertFalse(project.get("file"))
        self.assertTrue(project["modified"])

        # The project is still only in the copy, which has the name of a file in use now.
        self.assertFalse(os.path.exists(self.copy))
        self.assertEqual(len(os.listdir(os.path.dirname(self.copy))), 1)

        with open(path, encoding="ascii") as file:
            self.assertEqual(file.read(), BRICK)

    def test_recovery_question_with_changes(self):
        """The changes of a client are only lost if the user agrees."""
        app, window, question = self.start_with_copy()
        app.call("new_project", {})
        app.call("edit_model", {"ops": [{"op": "add", "part": "3001.dat", "color": 4, "position": [0, 0, 0]}]})

        window.focus(question)
        window.press(["Return"])
        self.wait_for(lambda: not self.get_project(app)["state"]["accepts_changes"])
        time.sleep(0.5)
        dialog = max(item for item in window.list_windows() if item[1] not in (window.window, question) and item[2] > 200 and item[3] > 40)[1]
        window.focus(dialog)
        window.press(["Escape"])
        self.wait_for(lambda: self.get_project(app)["state"]["accepts_changes"])
        self.assertEqual(self.count_pieces(app), 1)
        self.assertTrue(self.get_project(app)["modified"])
        self.assertEqual(self.get_project(app)["recovery_files"], [self.copy])

    def test_signals_during_dialog(self):
        for number in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
            with self.subTest(signal=number):
                self.check_quit(number, "", (0,))

    def test_signal_during_question_of_dialog(self):
        """The dialog of the system doesn't close while it asks a question itself, then the process ends without it."""
        path = self.write_file("old.ldr", "old")
        self.check_quit(signal.SIGTERM, path[:-len(".ldr")], (0, 128 + signal.SIGTERM))

        with open(path, encoding="ascii") as file:
            self.assertEqual(file.read(), "old")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("leocad")
    parser.add_argument("--library", required=True)
    options, remaining = parser.parse_known_args()
    LEOCAD = os.path.abspath(options.leocad)
    LIBRARY = os.path.abspath(options.library)

    if not shutil.which("xvfb-run"):
        sys.exit("xvfb-run is needed")

    unittest.main(argv=[sys.argv[0], *remaining])
