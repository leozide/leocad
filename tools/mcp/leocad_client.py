"""Talks to the MCP server of LeoCAD over HTTP, and starts instances with their own configuration. Only uses the standard library."""

import ctypes
import http.client
import json
import os
import secrets
import signal
import socket
import subprocess
import sys
import threading
import time
import urllib.parse

DEFAULT_URL = "http://127.0.0.1:3845/mcp"
SCREEN = "-screen 0 1280x1024x24"


class ToolError(Exception):
    """A call that has no result, the text says why."""


def available_memory():
    with open("/proc/meminfo", encoding="ascii") as file:
        return next(int(line.split()[1]) * 1024 for line in file if line.startswith("MemAvailable:"))


def free_port():
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        return listener.getsockname()[1]


def allow_debugger(command):
    """Runs in the process that becomes LeoCAD, so that gdb can attach where only a parent process may do that. All programs of the user can then."""
    try:
        PR_SET_PTRACER = 0x59616D61
        ctypes.CDLL(None).prctl(PR_SET_PTRACER, ctypes.c_ulong(-1), 0, 0, 0)
    except (OSError, AttributeError):
        pass

    os.execv(command[0], command)


class Client:
    """A LeoCAD that is already running."""

    def __init__(self, url=DEFAULT_URL, token=None, limit=1200, name="leocad-client"):
        address = urllib.parse.urlsplit(url)

        if address.scheme != "http" or not address.hostname:
            raise ToolError("the address must be like %s" % DEFAULT_URL)

        self.host = address.hostname
        self.port = address.port or 80
        self.path = address.path or "/"
        self.token = token
        self.limit = limit
        self.name = name
        self.next_id = 1
        self.stop_reason = None

    def initialize(self, timeout=60):
        return self.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": self.name, "version": "1"}}, timeout)

    def request(self, method, params, timeout):
        body = json.dumps({"jsonrpc": "2.0", "id": self.next_id, "method": method, "params": params}).encode()
        self.next_id += 1
        headers = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream"}

        if self.token:
            headers["Authorization"] = "Bearer " + self.token

        connection = http.client.HTTPConnection(self.host, self.port, timeout=max(timeout, 0.01))

        try:
            connection.request("POST", self.path, body, headers)
            response = connection.getresponse()
            data = response.read()
        finally:
            connection.close()

        if response.status != 200:
            raise ToolError("HTTP status %d: %s" % (response.status, data[:200].decode(errors="replace")))

        return json.loads(data)

    def call(self, name, arguments=None, deadline=None):
        """Returns the result of a tool and the time that it took."""
        reply, duration = self.timed_request(name, "tools/call", {"name": name, "arguments": arguments or {}}, deadline)
        result = reply.get("result")

        if result is None:
            raise ToolError("%s failed: %s" % (name, json.dumps(reply.get("error", reply))[:400]))

        if result.get("isError"):
            raise ToolError("%s failed: %s" % (name, " ".join(item.get("text", "") for item in result.get("content", []))[:1000]))

        return result, duration

    def ping(self, deadline=None):
        """Returns the time until LeoCAD answers a request that it has nothing to do for."""
        return self.timed_request("ping", "ping", {}, deadline)[1]

    def settle(self, deadline=None):
        """Waits until LeoCAD has nothing more to do for a few seconds, the time doesn't include these."""
        start = last_busy = time.monotonic()
        longest = 0

        while time.monotonic() - last_busy < 3:
            duration = self.ping(deadline)
            longest = max(longest, duration)

            if duration > 0.1:
                last_busy = time.monotonic()

            time.sleep(0.05)

        return {"seconds": last_busy - start, "longest_wait": longest}

    def timed_request(self, name, method, params, deadline):
        timeout = deadline - time.monotonic() if deadline else self.limit
        start = time.monotonic()

        try:
            if timeout <= 0:
                raise socket.timeout()

            return self.request(method, params, timeout), time.monotonic() - start
        except socket.timeout as error:
            raise ToolError("no answer to %s within the time limit" % name) from error
        except (OSError, http.client.HTTPException) as error:
            raise ToolError(self.stop_reason or "LeoCAD closed the connection during %s: %r" % (name, error)) from error

    def memory(self):
        """Only known for a LeoCAD that was started by this module."""
        return {}

    def stop(self):
        pass


class Instance(Client):
    """Starts LeoCAD with its own configuration in a folder, and an X server of its own that draws with software OpenGL.

    Other programs on the computer can't use its server, because they don't know the token.
    """

    def __init__(self, binary, library, directory, limit=1200, min_free=3, name="leocad-client", debugger=False, variables=None, preferences=False):
        super().__init__("http://127.0.0.1:%d/mcp" % free_port(), secrets.token_hex(32), limit, name)
        self.min_free = min_free
        self.pid = None
        # Not on the command line, which all users can see.
        environment = {**os.environ, "QT_QPA_PLATFORM": "xcb", "LIBGL_ALWAYS_SOFTWARE": "true", "LEOCAD_MCP_TOKEN": self.token, "LEOCAD_NO_UPDATE_CHECK": "1", **(variables or {})}

        for variable in ("LEOCAD_LIB", "WAYLAND_DISPLAY"):
            environment.pop(variable, None)

        for variable in ("CONFIG", "CACHE", "DATA"):
            environment["XDG_%s_HOME" % variable] = os.path.join(directory, variable.lower())

        environment["XDG_RUNTIME_DIR"] = os.path.join(directory, "runtime")
        environment["TMPDIR"] = directory
        os.makedirs(environment["XDG_RUNTIME_DIR"], mode=0o700, exist_ok=True)

        if preferences:
            # Like a user who turned the server on in the window, LeoCAD can ask questions then.
            self.write_preferences(environment["XDG_CONFIG_HOME"])
            command = [binary]
        else:
            command = [binary, "--mcp-http", "--mcp-port", str(self.port)]

        if debugger:
            command = [sys.executable, os.path.abspath(__file__), "--exec"] + command

        if library:
            command += ["-l", library]

        self.log = open(os.path.join(directory, "leocad.log"), "ab")
        self.process = subprocess.Popen(["xvfb-run", "-a", "-s", SCREEN] + command, env=environment, stdin=subprocess.DEVNULL, stdout=self.log, stderr=self.log, start_new_session=True)
        self.finished = threading.Event()
        self.watcher = threading.Thread(target=self.watch_memory, daemon=True)
        self.watcher.start()

        try:
            self.start_time = self.wait_until_ready(binary)
        except BaseException:
            self.stop()
            raise

    def write_preferences(self, folder):
        folder = os.path.join(folder, "LeoCAD Software")
        os.makedirs(folder, exist_ok=True)

        with open(os.path.join(folder, "LeoCAD.conf"), "a", encoding="utf-8") as file:
            file.write("\n[MCP]\nEnabled=1\nPort=%d\n" % self.port)

    def wait_until_ready(self, binary):
        start = time.monotonic()

        while time.monotonic() - start < 120:
            if self.process.poll() is not None:
                raise ToolError("LeoCAD exited at startup, see leocad.log")

            try:
                self.initialize()
                self.pid = self.find_process(os.path.realpath(binary))
                return time.monotonic() - start
            except OSError:
                time.sleep(0.1)

        raise ToolError("LeoCAD didn't start its server")

    def find_process(self, binary):
        for name in os.listdir("/proc"):
            try:
                if name.isdigit() and os.getpgid(int(name)) == self.process.pid and os.readlink("/proc/%s/exe" % name) == binary:
                    return int(name)
            except OSError:
                pass

        raise ToolError("the LeoCAD process wasn't found")

    def watch_memory(self):
        while not self.finished.wait(0.5):
            if available_memory() < self.min_free * 2 ** 30:
                self.stop_reason = "stopped because less than %g GB of memory was free" % self.min_free
                self.kill()
                return

    def memory(self):
        """Peak and current resident memory in MB."""
        try:
            with open("/proc/%d/status" % self.pid, encoding="ascii") as file:
                values = dict(line.split(":", 1) for line in file)

            return {"peak_mb": int(values["VmHWM"].split()[0]) // 1024, "current_mb": int(values["VmRSS"].split()[0]) // 1024}
        except (OSError, KeyError, TypeError):
            return {}

    def kill(self):
        # SIGTERM would make LeoCAD write a copy of the project.
        if self.pid:
            try:
                os.kill(self.pid, signal.SIGKILL)
            except OSError:
                pass

    def stop(self):
        self.finished.set()
        self.kill()

        try:
            self.process.wait(10 if self.pid else 0.1)  # This also ends the X server.
        except subprocess.TimeoutExpired:
            pass

        for number in (signal.SIGTERM, signal.SIGKILL):
            try:
                os.killpg(self.process.pid, number)
                time.sleep(0.5)
            except OSError:
                break

        self.process.wait()
        self.watcher.join()
        self.log.close()


if __name__ == "__main__" and sys.argv[1:2] == ["--exec"]:
    allow_debugger(sys.argv[2:])
