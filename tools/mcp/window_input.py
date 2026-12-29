"""Uses the window of a LeoCAD that leocad_client started, like a person with a mouse. Needs the X11 and XTest libraries, but only the standard library of Python."""

import ctypes
import ctypes.util
import json
import os
import time

from leocad_client import ToolError

LEFT_BUTTON, RIGHT_BUTTON, WHEEL_UP, WHEEL_DOWN = 1, 3, 4, 5


class FrameLog:
    """The file that LeoCAD adds a line to for each frame, see LEOCAD_FRAME_LOG in lcView::LogFrame()."""

    def __init__(self, path):
        self.path = path
        self.position = 0

    def read(self):
        """Returns the frames since the last call."""
        try:
            with open(self.path, "rb") as file:
                file.seek(self.position)
                data = file.read()
        except FileNotFoundError:
            return []

        data = data[:data.rfind(b"\n") + 1]
        self.position += len(data)

        return [json.loads(line) for line in data.splitlines()]


class WindowInput:
    def __init__(self, app, log):
        self.app = app
        self.log = log
        self.view = None

        with open("/proc/%d/environ" % app.pid, "rb") as file:
            environment = dict(entry.split(b"=", 1) for entry in file.read().split(b"\0") if b"=" in entry)

        try:
            self.x11 = ctypes.CDLL(ctypes.util.find_library("X11") or "libX11.so.6")
            self.xtest = ctypes.CDLL(ctypes.util.find_library("Xtst") or "libXtst.so.6")
        except OSError as error:
            raise ToolError("the X11 and XTest libraries are needed") from error

        pointer, window, integer = ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int
        self.x11.XOpenDisplay.restype = pointer
        self.x11.XDefaultRootWindow.restype = window
        self.x11.XStringToKeysym.restype = window
        self.x11.XKeysymToKeycode.restype = ctypes.c_ubyte
        prototypes = {
            self.x11: {"XOpenDisplay": [ctypes.c_char_p], "XDefaultRootWindow": [pointer], "XSync": [pointer, integer], "XCloseDisplay": [pointer], "XStringToKeysym": [ctypes.c_char_p],
                       "XKeysymToKeycode": [pointer, window], "XSetInputFocus": [pointer, window, integer, window], "XMoveResizeWindow": [pointer, window, integer, integer, ctypes.c_uint, ctypes.c_uint],
                       "XQueryTree": [pointer, window, pointer, pointer, pointer, pointer], "XGetGeometry": [pointer, window] + [pointer] * 7, "XFree": [pointer]},
            self.xtest: {"XTestFakeMotionEvent": [pointer, integer, integer, integer, window], "XTestFakeButtonEvent": [pointer, ctypes.c_uint, integer, window], "XTestFakeKeyEvent": [pointer, ctypes.c_uint, integer, window]}}

        for library, functions in prototypes.items():
            for name, arguments in functions.items():
                getattr(library, name).argtypes = arguments

        # Xlib only reads the file with the password from the environment.
        previous = os.environ.get("XAUTHORITY")
        os.environ["XAUTHORITY"] = environment.get(b"XAUTHORITY", b"").decode()
        self.display = self.x11.XOpenDisplay(environment[b"DISPLAY"])

        if previous is None:
            del os.environ["XAUTHORITY"]
        else:
            os.environ["XAUTHORITY"] = previous

        if not self.display:
            raise ToolError("the X server of LeoCAD can't be used")

        self.window, self.width, self.height = self.find_window()

    def close(self):
        if self.display:
            self.x11.XCloseDisplay(self.display)
            self.display = None

    def list_windows(self):
        """Returns size, id, width and height of all windows, also of hidden ones."""
        root, parent, children, count = ctypes.c_ulong(), ctypes.c_ulong(), ctypes.POINTER(ctypes.c_ulong)(), ctypes.c_uint()
        self.x11.XQueryTree(self.display, self.x11.XDefaultRootWindow(self.display), *map(ctypes.byref, (root, parent, children, count)))
        windows = []

        for index in range(count.value):
            x, y, width, height, border, depth = ctypes.c_int(), ctypes.c_int(), ctypes.c_uint(), ctypes.c_uint(), ctypes.c_uint(), ctypes.c_uint()
            self.x11.XGetGeometry(self.display, children[index], *map(ctypes.byref, (root, x, y, width, height, border, depth)))
            windows.append((width.value * height.value, children[index], width.value, height.value))

        self.x11.XFree(children)

        return windows

    def find_window(self):
        """The main window is the largest one."""
        return max(self.list_windows())[1:]

    def sync(self):
        self.x11.XSync(self.display, 0)

    def wait_for_frame(self, timeout):
        """Returns the next frames, with at least one of the main view."""
        deadline = time.monotonic() + timeout
        frames = []

        while time.monotonic() < deadline:
            frames += self.log.read()

            for frame in frames:
                if frame["view"] == "view" and not frame["image"]:
                    self.view = frame
                    return frames

            if self.app.stop_reason:
                break

            time.sleep(0.002)

        raise ToolError(self.app.stop_reason or "LeoCAD didn't draw its window within the time limit")

    def set_view_size(self, width, height, timeout):
        """Changes the size of the window so that the main view has this size."""
        self.log.read()

        for _ in range(4):
            self.width += width - self.view["width"] if self.view else 1
            self.height += height - self.view["height"] if self.view else 0
            self.x11.XMoveResizeWindow(self.display, self.window, 0, 0, self.width, self.height)
            self.sync()
            self.wait_for_frame(timeout)

            if (self.view["width"], self.view["height"]) == (width, height):
                return

        raise ToolError("the view doesn't get a size of %dx%d" % (width, height))

    def key(self, name):
        self.focus(self.window)
        self.press([name])

    def focus(self, window):
        self.x11.XSetInputFocus(self.display, window, 1, 0)
        self.sync()
        time.sleep(0.2)

    def press(self, names):
        """Presses keys together, in the window with the focus."""
        codes = [self.x11.XKeysymToKeycode(self.display, self.x11.XStringToKeysym(name.encode())) for name in names]

        for code in codes:
            self.xtest.XTestFakeKeyEvent(self.display, code, 1, 0)

        for code in reversed(codes):
            self.xtest.XTestFakeKeyEvent(self.display, code, 0, 0)

        self.sync()

    def move(self, x, y):
        """Moves the pointer to a place in the main view."""
        self.xtest.XTestFakeMotionEvent(self.display, -1, self.view["x"] + int(x), self.view["y"] + int(y), 0)
        self.sync()

    def button(self, button, pressed):
        self.xtest.XTestFakeButtonEvent(self.display, button, pressed, 0)
        self.sync()

    def click(self, button=LEFT_BUTTON, count=1):
        for _ in range(count):
            self.button(button, 1)
            self.button(button, 0)
