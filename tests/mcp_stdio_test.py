#!/usr/bin/env python3
"""Process tests for the stdio transport of the MCP server.

Runs a LeoCAD executable with an isolated configuration. Only uses the standard library.

    tests/mcp_stdio_test.py build/release/leocad [--library library.bin] [test ...]

Uses Qt's offscreen platform unless QT_QPA_PLATFORM is set.
"""

import argparse
import hashlib
import hmac
import json
import os
import queue
import signal
import socket
import stat
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import urllib.error
import urllib.request

LEOCAD = ""
LIBRARY = ""
TIMEOUT = 30
LATENCY = 3  # Seconds that LeoCAD can need for an answer while it's working, also on a slow computer.


def free_port():
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        return listener.getsockname()[1]


def request(message_id, method, params=None):
    return {"jsonrpc": "2.0", "id": message_id, "method": method, "params": params or {}}


INITIALIZE = request(1, "initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "test", "version": "1"}})
INITIALIZED = {"jsonrpc": "2.0", "method": "notifications/initialized"}


def call(message_id, name, arguments=None):
    return request(message_id, "tools/call", {"name": name, "arguments": arguments or {}})


def add_brick(message_id, height=-24):
    return call(message_id, "edit_model", {"ops": [{"op": "add", "part": "3001.dat", "color": 4, "position": [0, height, 0]}]})


def make_environment(directory):
    env = dict(os.environ)
    env.pop("LEOCAD_MCP_TOKEN", None)
    env.pop("LEOCAD_LIB", None)
    env.setdefault("QT_QPA_PLATFORM", "offscreen")
    env["LEOCAD_NO_UPDATE_CHECK"] = "1"

    for name in ("CONFIG", "CACHE", "DATA"):
        env["XDG_%s_HOME" % name] = os.path.join(directory, name.lower())

    # Qt refuses to use this directory if other users can read it.
    env["XDG_RUNTIME_DIR"] = os.path.join(directory, "runtime")
    os.makedirs(env["XDG_RUNTIME_DIR"], mode=0o700, exist_ok=True)

    return env


class Process:
    """A LeoCAD process, everything it writes to standard output must be a JSON-RPC message."""

    def __init__(self, directory, *arguments, environment=None):
        env = make_environment(directory)
        env.update(environment or {})
        command = [LEOCAD, *arguments]

        if LIBRARY:
            command += ["-l", LIBRARY]

        self.process = subprocess.Popen(command, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.lines = queue.Queue()
        self.output = b""
        self.errors = b""
        self.threads = [threading.Thread(target=self.read_output, daemon=True), threading.Thread(target=self.read_errors, daemon=True)]

        for thread in self.threads:
            thread.start()

    def read_output(self):
        for line in self.process.stdout:
            self.output += line
            self.lines.put(line)

        self.lines.put(None)

    def read_errors(self):
        for line in self.process.stderr:
            self.errors += line

    def send(self, *messages):
        for message in messages:
            self.send_bytes(json.dumps(message).encode() + b"\n")

    def send_bytes(self, data):
        self.process.stdin.write(data)
        self.process.stdin.flush()

    def receive(self):
        line = self.lines.get(timeout=TIMEOUT)

        if line is None:
            raise AssertionError("LeoCAD closed standard output: " + self.errors.decode(errors="replace"))

        return json.loads(line)

    def ask(self, message):
        self.send(message)
        reply = self.receive()
        assert reply["id"] == message["id"], reply
        return reply

    def wait_error(self, text):
        end = time.monotonic() + TIMEOUT

        while text not in self.errors:
            if time.monotonic() > end:
                raise AssertionError("%r is not in %r" % (text, self.errors))

            time.sleep(0.02)

    def finish(self, timeout=TIMEOUT):
        """Closes standard input like clients do and returns the exit code."""
        self.process.stdin.close()
        return self.wait(timeout)

    def wait(self, timeout=TIMEOUT):
        code = self.process.wait(timeout)

        for thread in self.threads:
            thread.join(timeout)

        for line in self.output.splitlines():
            message = json.loads(line)

            for entry in message if isinstance(message, list) else [message]:
                assert entry["jsonrpc"] == "2.0", line

        assert self.output == b"" or self.output.endswith(b"\n")

        return code

    def stop(self):
        if self.process.poll() is None:
            self.process.kill()

        self.process.wait()

        for thread in self.threads:
            thread.join(TIMEOUT)

        for stream in (self.process.stdin, self.process.stdout, self.process.stderr):
            try:
                stream.close()
            except OSError:
                pass


def post(port, message, token=None):
    headers = {"Content-Type": "application/json"}

    if token:
        headers["Authorization"] = "Bearer " + token

    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    with opener.open(urllib.request.Request("http://127.0.0.1:%d/mcp" % port, json.dumps(message).encode(), headers), timeout=TIMEOUT) as response:
        return json.loads(response.read())


def read_request(connection):
    connection.settimeout(TIMEOUT)
    data = b""

    while b"\r\n\r\n" not in data:
        data += connection.recv(65536)

    headers, body = data.split(b"\r\n\r\n", 1)
    size = next((int(line.split(b":")[1]) for line in headers.split(b"\r\n") if line.lower().startswith(b"content-length:")), 0)

    while len(body) < size:
        body += connection.recv(65536)

    return headers + b"\r\n\r\n" + body


def start_time(process_id):
    """Returns the start time of a process like LeoCAD does."""
    with open("/proc/%d/stat" % process_id, "rb") as file:
        return int(file.read().rsplit(b")", 1)[1].split()[19])


def remote_addresses(process_id):
    """Returns the addresses of other computers that a process has a socket for, only on Linux."""
    sockets = set()
    addresses = set()

    for name in os.listdir("/proc/%d/fd" % process_id):
        try:
            sockets.add(os.readlink("/proc/%d/fd/%s" % (process_id, name)))
        except OSError:
            pass

    for protocol in ("tcp", "tcp6", "udp", "udp6"):
        with open("/proc/%d/net/%s" % (process_id, protocol), encoding="ascii") as file:
            for fields in (line.split() for line in list(file)[1:]):
                address = bytes.fromhex(fields[2].split(":")[0])

                if "socket:[%s]" % fields[9] not in sockets or not any(address):
                    continue

                # The address is in words of the computer. 127.0.0.0/8, also in the form for IPv6, and ::1 are this one.
                address = b"".join(address[index:index + 4][::-1] if sys.byteorder == "little" else address[index:index + 4] for index in range(0, len(address), 4))

                if address[-4] != 127 and address != bytes(15) + b"\x01":
                    addresses.add("%s %s" % (protocol, address.hex()))

    return addresses


def header(data, name):
    return next((line.split(b":", 1)[1].strip() for line in data.split(b"\r\n") if line.lower().startswith(name.lower() + b":")), None)


def server_info():
    body = json.dumps({"jsonrpc": "2.0", "id": 0, "result": {"protocolVersion": "2025-06-18", "capabilities": {}, "serverInfo": {"name": "leocad", "version": "1"}}}).encode()
    return b"HTTP/1.1 200 OK\r\nMcp-Session-Id: 1\r\nContent-Type: application/json\r\nContent-Length: %d\r\n\r\n" % len(body) + body


class StdioTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.port = free_port()

    def start(self, *arguments, environment=None):
        process = Process(self.directory.name, "--mcp-port", str(self.port), *arguments, environment=environment)
        self.addCleanup(process.stop)
        return process

    def start_server(self, environment=None, option="--mcp-http"):
        """Starts an instance with a window that isn't connected to standard input."""
        arguments = [option] if option else []

        if not LIBRARY:
            # Without a library this instance would show a dialog at startup.
            library = os.path.join(self.directory.name, "ldraw")
            os.makedirs(os.path.join(library, "parts"), exist_ok=True)
            os.makedirs(os.path.join(library, "p"), exist_ok=True)

            with open(os.path.join(library, "parts", "3001.dat"), "w", encoding="utf-8") as file:
                file.write("0 Brick  2 x  4\n4 16 -40 0 -20 40 0 -20 40 0 20 -40 0 20\n")

            arguments += ["-l", library]

        server = self.start(*arguments, environment=environment)
        server.wait_error(b"/mcp\n")
        return server

    def runtime_file(self):
        return os.path.join(self.directory.name, "runtime", "leocad-mcp", str(self.port))

    def wait_token(self):
        """Returns the token that LeoCAD publishes for other processes of the same user."""
        end = time.monotonic() + TIMEOUT

        while not os.path.exists(self.runtime_file()):
            self.assertLess(time.monotonic(), end)
            time.sleep(0.02)

        with open(self.runtime_file(), encoding="ascii") as file:
            return file.read().split("\n")[3]

    def write_runtime_file(self, token, process_id, process_time, secret=b"file-secret"):
        os.makedirs(make_environment(self.directory.name)["XDG_RUNTIME_DIR"], mode=0o700, exist_ok=True)
        os.makedirs(os.path.dirname(self.runtime_file()), mode=0o700, exist_ok=True)
        descriptor = os.open(self.runtime_file(), os.O_CREAT | os.O_TRUNC | os.O_WRONLY, 0o600)
        os.write(descriptor, b"%d\n%d\n%s\n%s\n" % (process_id, process_time, secret, token))
        os.close(descriptor)

    def recovery_files(self):
        return sorted(os.path.join(root, name) for root, _, names in os.walk(self.directory.name) for name in names if name.startswith("mcp-recovery"))

    def piece_count(self, token=None):
        reply = post(self.port, call(1, "get_model"), token)
        return len(reply["result"]["structuredContent"]["pieces"])

    def test_host(self):
        host = self.start("--mcp-stdio")
        self.assertEqual(host.ask(INITIALIZE)["result"]["serverInfo"]["name"], "leocad")
        host.send(INITIALIZED)
        tools = [tool["name"] for tool in host.ask(request(2, "tools/list"))["result"]["tools"]]
        self.assertIn("edit_model", tools)
        self.assertFalse(host.ask(add_brick(3))["result"]["isError"])

        # The HTTP server is also running, but only for this user.
        token = self.wait_token()
        self.assertGreaterEqual(len(token), 32)
        self.assertEqual(self.piece_count(token), 1)
        self.assertEqual(stat.S_IMODE(os.stat(self.runtime_file()).st_mode), 0o600)

        for wrong in (None, "wrong"):
            with self.assertRaises(urllib.error.HTTPError) as context:
                self.piece_count(wrong)

            self.assertEqual(context.exception.code, 401)
            context.exception.close()

        path = os.path.join(self.directory.name, "model.ldr")
        self.assertFalse(host.ask(call(4, "save_project", {"path": path}))["result"]["isError"])
        self.assertEqual(host.finish(), 0)
        self.assertEqual(len(host.output.splitlines()), 4)
        self.assertFalse(os.path.exists(self.runtime_file()))
        self.assertNotIn(token.encode(), host.errors)

        with open(path, encoding="utf-8") as file:
            self.assertIn("3001.dat", file.read())

    @unittest.skipUnless(os.path.exists("/proc/self/net/tcp"), "needs /proc")
    def test_no_network(self):
        """The tests must not contact the server of LeoCAD, which has the version number of the latest release."""
        for option in ("--mcp-http", "--mcp-stdio"):
            process = self.start_server(option=option)
            end = time.monotonic() + 2

            while time.monotonic() < end:
                self.assertEqual(remote_addresses(process.process.pid), set())
                time.sleep(0.005)

            process.process.send_signal(signal.SIGTERM)
            self.assertEqual(process.wait(), 0)

    def test_framing(self):
        host = self.start("--mcp-stdio")
        host.send_bytes(b"\r\n\n" + json.dumps(request(1, "ping")).encode() + b"\r\nnot json\n")
        self.assertEqual(host.receive()["id"], 1)
        self.assertEqual(host.receive()["error"]["code"], -32700)

        host.send_bytes(b"x" * (4 * 1024 * 1024 + 1) + b"\n" + json.dumps(request(2, "ping")).encode() + b"\n")
        self.assertEqual(host.receive()["error"]["code"], -32600)
        self.assertEqual(host.receive()["id"], 2)

        # The last line doesn't need an end of line, and all requests are handled before LeoCAD exits.
        for index in range(3, 50):
            host.send(request(index, "ping"))

        host.send_bytes(json.dumps(request(50, "ping")).encode())
        self.assertEqual(host.finish(), 0)
        self.assertEqual([json.loads(line)["id"] for line in host.output.splitlines()], [1, None, None, *range(2, 51)])

    def start_raw(self):
        """Starts a process without the threads that read its output."""
        process = subprocess.Popen([LEOCAD, "--mcp-stdio", "--mcp-port", str(self.port)], env=make_environment(self.directory.name),
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.addCleanup(lambda: (process.kill(), process.wait(), process.stdin.close(), process.stdout.close()))
        return process

    def test_closed_output(self):
        process = self.start_raw()
        process.stdin.write(json.dumps(INITIALIZE).encode() + b"\n")
        process.stdin.flush()
        self.assertEqual(json.loads(process.stdout.readline())["id"], 1)
        process.stdout.close()
        process.stdin.write(json.dumps(request(2, "tools/list")).encode() + b"\n")
        process.stdin.flush()
        self.assertEqual(process.wait(TIMEOUT), 0)

    def test_slow_client(self):
        """A client that doesn't read must not block LeoCAD."""
        process = self.start_raw()

        for index in range(50):
            process.stdin.write(json.dumps(request(index, "tools/list")).encode() + b"\n")

        process.stdin.flush()
        token = self.wait_token()
        post(self.port, request(1, "ping"), token)
        time.sleep(1)
        self.assertEqual(post(self.port, request(2, "ping"), token)["id"], 2)

    def test_unsaved_changes(self):
        host = self.start("--mcp-stdio")
        self.assertFalse(host.ask(add_brick(1))["result"]["isError"])
        host.process.stdin.close()
        host.wait_error(b"Saved a copy of the project to ")
        self.assertIsNone(host.process.poll())

        copies = self.recovery_files()
        self.assertEqual(len(copies), 1)
        self.assertEqual(stat.S_IMODE(os.stat(copies[0]).st_mode), 0o600)

        with open(copies[0], encoding="utf-8") as file:
            self.assertIn("3001.dat", file.read())

        # Another client can continue with the same window.
        proxy = self.start("--mcp-stdio")
        reply = proxy.ask(call(1, "get_model"))
        self.assertEqual(len(reply["result"]["structuredContent"]["pieces"]), 1)
        self.assertFalse(proxy.ask(add_brick(2, -48))["result"]["isError"])
        self.assertEqual(proxy.finish(), 0)

        # The first client ends the process at some point, the copy has the latest changes and stays.
        host.process.send_signal(signal.SIGTERM)
        self.assertEqual(host.wait(), 0)
        copies = self.recovery_files()
        self.assertEqual(len(copies), 1)

        with open(copies[0], encoding="utf-8") as file:
            self.assertEqual(file.read().count("3001.dat"), 2)

        # The next session finds out about it.
        host = self.start("--mcp-stdio")
        text = host.ask(call(1, "get_project"))["result"]["content"][0]["text"]
        self.assertIn(copies[0], text)
        host.wait_error(copies[0].encode())
        self.assertFalse(host.ask(call(2, "open_project", {"path": copies[0]}))["result"]["isError"])
        self.assertEqual(len(host.ask(call(3, "get_model"))["result"]["structuredContent"]["pieces"]), 2)
        self.assertFalse(host.ask(call(4, "save_project", {"path": os.path.join(self.directory.name, "saved.mpd")}))["result"]["isError"])
        self.assertEqual(self.recovery_files(), [])
        self.assertEqual(host.finish(), 0)

    def test_signals(self):
        for number in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
            for modified in (False, True):
                host = self.start("--mcp-stdio")
                host.ask(INITIALIZE)

                if modified:
                    self.assertFalse(host.ask(add_brick(2))["result"]["isError"])

                host.process.send_signal(number)
                self.assertEqual(host.wait(), 0)
                self.assertFalse(os.path.exists(self.runtime_file()))
                copies = self.recovery_files()
                self.assertEqual(len(copies), 1 if modified else 0)

                for copy in copies:
                    os.remove(copy)

    def test_signal_with_http(self):
        server = self.start_server()
        self.assertFalse(post(self.port, add_brick(1))["result"]["isError"])
        server.process.send_signal(signal.SIGTERM)
        self.assertEqual(server.wait(), 0)
        self.assertEqual(len(self.recovery_files()), 1)

        # There is no question that could keep the next client waiting.
        server = self.start_server()
        copy = self.recovery_files()[0]
        end = time.monotonic() + 2

        while time.monotonic() < end:
            result = post(self.port, call(1, "get_project"))["result"]
            self.assertFalse(result["isError"], result)
            self.assertIn(copy, result["content"][0]["text"])
            time.sleep(0.1)

        server.wait_error(copy.encode())
        server.process.send_signal(signal.SIGTERM)
        self.assertEqual(server.wait(), 0)
        self.assertEqual(len(self.recovery_files()), 1)

        # The user is asked what to do with the copy without an option for MCP, it's kept if there is no answer.
        settings = os.path.join(self.directory.name, "config", "LeoCAD Software")
        os.makedirs(settings, exist_ok=True)

        with open(os.path.join(settings, "LeoCAD.conf"), "a", encoding="utf-8") as file:
            file.write("\n[MCP]\nEnabled=1\nPort=%d\n" % self.port)

        server = self.start_server(option=None)
        end = time.monotonic() + TIMEOUT

        # The question is a window that doesn't stop the tools.
        while post(self.port, call(1, "set_step", {"step": 1}))["result"]["isError"]:
            self.assertLess(time.monotonic(), end)
            time.sleep(0.02)

        time.sleep(1)
        result = post(self.port, call(1, "get_project"))["result"]
        self.assertTrue(result["structuredContent"]["state"]["accepts_changes"], result)
        self.assertEqual(result["structuredContent"]["recovery_files"], [copy])
        server.process.send_signal(signal.SIGTERM)
        self.assertEqual(server.wait(), 0)
        self.assertEqual(len(self.recovery_files()), 1)

    def test_recovery_with_reused_id(self):
        """The process that saved a copy is gone, another one can have its id."""
        host = self.start("--mcp-stdio")
        host.ask(add_brick(1))
        host.process.send_signal(signal.SIGTERM)
        self.assertEqual(host.wait(), 0)
        copy = self.recovery_files()[0]

        for process_id in (1, os.getpid()):
            renamed = "%s-%d.mpd" % (copy.rsplit("-", 1)[0], process_id)
            os.rename(copy, renamed)
            copy = renamed
            host = self.start("--mcp-stdio")
            self.assertIn(copy, host.ask(call(1, "get_project"))["result"]["content"][0]["text"])
            self.assertEqual(host.finish(), 0)

    def test_recovery_file_limit(self):
        folder = None

        for index in range(8):
            host = self.start("--mcp-stdio")
            host.ask(add_brick(1))
            host.process.send_signal(signal.SIGTERM)
            self.assertEqual(host.wait(), 0)
            newest = self.recovery_files()
            folder = folder or os.path.dirname(newest[0])

            # Make them older, all of these were written in the same seconds.
            for name in newest:
                time_text, process_id = os.path.basename(name)[len("mcp-recovery-"):-len(".mpd")].rsplit("-", 1)

                if not time_text.startswith("2001"):
                    os.rename(name, os.path.join(folder, "mcp-recovery-2001010%d-000000-%s.mpd" % (index + 1, process_id)))

        self.assertEqual([os.path.basename(name)[13:21] for name in self.recovery_files()], ["2001010%d" % day for day in range(4, 9)])

    def test_command_line(self):
        for arguments in (["--version"], ["--help"], ["-i", "image.png", "model.ldr"]):
            process = self.start("--mcp-stdio", *arguments)
            self.assertEqual(process.finish(), 1)
            self.assertEqual(process.output, b"")
            self.assertIn(b"--mcp-stdio cannot be combined", process.errors)

    def test_headless_option(self):
        """--mcp is the server without a window, which needs Python. It never starts the one in the window."""
        help_text = subprocess.run([LEOCAD, "--help"], env=make_environment(self.directory.name), stdout=subprocess.PIPE, timeout=TIMEOUT, check=True).stdout

        if b"  --mcp: " in help_text:
            combinations = {"--mcp-http": b"--mcp cannot be combined with --mcp-http", "--mcp-stdio": b"--mcp cannot be combined with --mcp-stdio"}
        else:
            message = b"--mcp needs a Python-enabled build of LeoCAD. For the MCP server in the window use --mcp-http or --mcp-stdio."
            combinations = {None: message, "--mcp-http": message, "--mcp-stdio": message}

        for option, message in combinations.items():
            process = self.start("--mcp", *([option] if option else []))
            self.assertEqual(process.finish(), 1)
            self.assertEqual(process.output, b"")
            self.assertIn(message, process.errors)

            # The server in the window writes its address or an error, and the port to a file.
            self.assertNotIn(b"MCP: ", process.errors)
            self.assertFalse(os.path.exists(self.runtime_file()))

    def test_missing_files(self):
        """Problems at startup are neither shown in a dialog nor written to standard output."""
        host = self.start("--mcp-stdio", "-l", os.path.join(self.directory.name, "missing.bin"), os.path.join(self.directory.name, "missing.ldr"))
        self.assertEqual(host.ask(INITIALIZE)["id"], 1)
        self.assertFalse(host.ask(call(2, "get_project"))["result"]["isError"])
        self.assertEqual(host.finish(), 0)
        self.assertIn(b"missing.ldr", host.errors)

    def test_both_transports(self):
        host = self.start("--mcp-http", "--mcp-stdio")
        host.ask(INITIALIZE)
        token = self.wait_token()
        failures = []

        def edit_over_http():
            for index in range(20):
                reply = post(self.port, add_brick(index, -24 * index), token)

                if reply["result"]["isError"]:
                    failures.append(reply)

        thread = threading.Thread(target=edit_over_http)
        thread.start()

        for index in range(20):
            self.assertFalse(host.ask(add_brick(100 + index, 24 * index))["result"]["isError"])

        thread.join(TIMEOUT)
        self.assertEqual(failures, [])
        self.assertEqual(self.piece_count(token), 40)

    def test_other_server(self):
        """The port is used by something else, so only standard input works."""
        with socket.socket() as listener:
            listener.bind(("127.0.0.1", 0))
            listener.listen()
            self.port = listener.getsockname()[1]

            def answer():
                while True:
                    try:
                        connection, _ = listener.accept()
                    except OSError:
                        return

                    connection.recv(65536)
                    connection.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}")
                    connection.close()

            threading.Thread(target=answer, daemon=True).start()
            host = self.start("--mcp-stdio")
            self.assertFalse(host.ask(call(1, "get_project"))["result"]["isError"])
            self.assertEqual(host.finish(), 0)
            self.assertIn(b"not an instance of LeoCAD", host.errors)
            self.assertIn(b"Could not listen", host.errors)
            listener.shutdown(socket.SHUT_RDWR)

    def listen(self, handle):
        """Listens on the port and calls a function with each connection and what it sent."""
        listener = socket.socket()
        self.addCleanup(listener.close)
        listener.bind(("127.0.0.1", 0))
        listener.listen()
        port = listener.getsockname()[1]

        def accept():
            while True:
                try:
                    connection, _ = listener.accept()
                except OSError:
                    return

                handle(connection, read_request(connection))

        thread = threading.Thread(target=accept, daemon=True)
        thread.start()
        self.addCleanup(lambda: (listener.shutdown(socket.SHUT_RDWR), thread.join(TIMEOUT)))
        return port

    def test_forged_server(self):
        """Another program says that it's LeoCAD, but it isn't one of this user."""
        requests = []

        def handle(connection, data):
            requests.append(data)
            connection.sendall(server_info())
            connection.close()

        self.port = self.listen(handle)

        # The file of an instance that crashed doesn't make a difference, and is not a problem later.
        process = subprocess.Popen([sys.executable, "-c", ""])
        process.wait()
        self.write_runtime_file(b"file-token", process.pid, 1)

        host = self.start("--mcp-stdio", environment={"LEOCAD_MCP_TOKEN": "env-token"})
        self.assertFalse(host.ask(call(1, "get_project"))["result"]["isError"])
        self.assertEqual(host.finish(), 0)
        self.assertIn(b"not an instance of LeoCAD", host.errors)
        self.assertEqual(len(requests), 1)
        self.assertNotIn(b"token", requests[0])

    def test_stale_runtime_file(self):
        process = subprocess.Popen([sys.executable, "-c", ""])
        process.wait()
        self.write_runtime_file(b"old", process.pid, 1)
        host = self.start("--mcp-stdio")
        host.ask(INITIALIZE)
        end = time.monotonic() + TIMEOUT

        while self.wait_token() == "old":
            self.assertLess(time.monotonic(), end)
            time.sleep(0.02)

        proxy = self.start("--mcp-stdio")
        self.assertFalse(proxy.ask(add_brick(1))["result"]["isError"])
        proxy.wait_error(b"Forwarding to the instance")
        self.assertEqual(self.piece_count(self.wait_token()), 1)
        self.assertEqual(proxy.finish(), 0)

    def test_redirect(self):
        """Redirects are not followed, and nothing is sent to the other server."""
        redirected = []
        target = self.listen(lambda connection, data: (redirected.append(data), connection.close()))

        def handle(connection, data):
            connection.sendall(b"HTTP/1.1 307 Temporary Redirect\r\nLocation: http://127.0.0.1:%d/mcp\r\nContent-Length: 0\r\n\r\n" % target)
            connection.close()

        self.port = self.listen(handle)
        self.write_runtime_file(b"file-token", os.getpid(), start_time(os.getpid()))
        host = self.start("--mcp-stdio")
        self.assertFalse(host.ask(call(1, "get_project"))["result"]["isError"])
        self.assertEqual(host.finish(), 0)
        self.assertEqual(redirected, [])

    def test_port_squatter(self):
        """Another program uses the port after LeoCAD was killed. It must not get the token or a message, no matter what the file says."""
        self.start_server(environment={"LEOCAD_MCP_TOKEN": "sekrit"}).process.kill()

        with open(self.runtime_file(), "rb") as file:
            lines = file.read().split(b"\n")

        requests = []
        unauthorized = b"HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Bearer\r\nContent-Length: 0\r\n\r\n"

        # The file of a process that is gone, of others that have the same id, and one that is right in every detail.
        for process_id, process_time in ((None, None), (1, None), (os.getpid(), None), (os.getpid(), start_time(os.getpid()))):
            for response in (unauthorized, server_info()):
                changed = list(lines)

                if process_id is not None:
                    changed[0] = b"%d" % process_id

                if process_time is not None and len(changed) == 5:
                    changed[1] = b"%d" % process_time

                self.port = self.listen(lambda connection, data, response=response: (requests.append(data), connection.sendall(response), connection.close()))
                descriptor = os.open(self.runtime_file(), os.O_CREAT | os.O_TRUNC | os.O_WRONLY, 0o600)
                os.write(descriptor, b"\n".join(changed))
                os.close(descriptor)

                host = self.start("--mcp-stdio")
                self.assertFalse(host.ask(call(1, "get_project"))["result"]["isError"])
                self.assertEqual(host.finish(), 0)
                self.assertNotIn(b"Forwarding", host.errors)

        self.assertEqual(len(requests), 8)

        for data in requests:
            self.assertNotIn(b"sekrit", data)
            self.assertNotIn(b"tools/call", data)

    def test_single_delivery(self):
        """A tool call is not repeated when the connection is lost, it could already be done."""
        calls = []

        def handle(connection, data):
            # The proxy only sends the call after it knows that this is the server that it's looking for.
            answer = hmac.new(b"file-secret", b"leocad-mcp:%d:%s" % (self.port, header(data, b"LeoCAD-Challenge")), hashlib.sha256).hexdigest()
            connection.sendall(b"HTTP/1.1 204 No Content\r\nLeoCAD-Proof: %s\r\n\r\n" % answer.encode())

            if header(data, b"Connection") != b"close":
                calls.append(read_request(connection))

            connection.close()

        self.port = self.listen(handle)
        self.write_runtime_file(b"file-token", os.getpid(), start_time(os.getpid()))
        proxy = self.start("--mcp-stdio")
        reply = proxy.ask(call(1, "undo"))
        self.assertIn("not repeated", reply["error"]["message"])
        self.assertEqual(proxy.finish(), 0)
        self.assertEqual(len(calls), 1)
        self.assertEqual(header(calls[0], b"Authorization"), b"Bearer file-token")

    def test_busy_server(self):
        """A second window would have another project, so there is an error if LeoCAD doesn't answer."""
        server = self.start_server()
        server.process.send_signal(signal.SIGSTOP)
        self.addCleanup(lambda: server.process.poll() is None and server.process.send_signal(signal.SIGCONT))

        proxy = self.start("--mcp-stdio")
        proxy.wait_error(b"is in use, waiting for an answer")
        server.process.send_signal(signal.SIGCONT)
        self.assertFalse(proxy.ask(add_brick(1))["result"]["isError"])
        self.assertEqual(self.piece_count(), 1)
        self.assertEqual(proxy.finish(), 0)

        server.process.send_signal(signal.SIGSTOP)
        proxy = self.start("--mcp-stdio")
        reply = proxy.ask(INITIALIZE)
        self.assertEqual(reply["error"]["code"], -32000)
        self.assertIn("process %d" % server.process.pid, reply["error"]["message"])

        # The proxy tries again, but not for each message.
        server.process.send_signal(signal.SIGCONT)
        end = time.monotonic() + TIMEOUT

        while "error" in proxy.ask(INITIALIZE):
            self.assertLess(time.monotonic(), end)
            time.sleep(0.5)

        self.assertFalse(proxy.ask(add_brick(2, -48))["result"]["isError"])
        self.assertEqual(self.piece_count(), 2)
        self.assertEqual(proxy.finish(), 0)

        server.process.send_signal(signal.SIGSTOP)
        proxy = self.start("--mcp-stdio")
        proxy.wait_error(b"doesn't answer")
        self.assertEqual(proxy.finish(), 1)
        server.process.send_signal(signal.SIGCONT)

    def test_proxy(self):
        server = self.start_server()

        # The proxy doesn't need a display.
        proxy = self.start("--mcp-stdio", environment={"QT_QPA_PLATFORM": "missing"})
        self.assertEqual(proxy.ask(INITIALIZE)["result"]["serverInfo"]["name"], "leocad")
        proxy.send(INITIALIZED)
        self.assertIn("tools", proxy.ask(request(2, "tools/list"))["result"])
        self.assertFalse(proxy.ask(add_brick(3))["result"]["isError"])
        self.assertEqual(self.piece_count(), 1)

        proxy.send_bytes(b"not json\n")
        self.assertEqual(proxy.receive()["error"]["code"], -32700)

        for index in range(10, 30):
            proxy.send(request(index, "ping"))

        self.assertEqual([proxy.receive()["id"] for _ in range(10, 30)], list(range(10, 30)))

        server.process.kill()
        server.process.wait()

        reply = proxy.ask(call("gone", "get_project"))
        self.assertEqual(reply["error"]["code"], -32000)
        self.assertIn("Could not reach LeoCAD", reply["error"]["message"])

        # Notifications don't have replies, batches have one for each request.
        proxy.send(INITIALIZED)
        proxy.send([request(1, "ping"), INITIALIZED, request(2, "ping")])
        self.assertEqual([entry["id"] for entry in proxy.receive()], [1, 2])

        # The session is unknown to a new instance.
        self.start_server()
        self.assertEqual(proxy.ask(request(4, "ping"))["result"], {})
        self.assertEqual(proxy.finish(), 0)

    def test_proxy_killed_during_call(self):
        server = self.start_server()
        proxy = self.start("--mcp-stdio")
        proxy.ask(INITIALIZE)
        server.process.send_signal(signal.SIGSTOP)
        proxy.send(call(2, "get_project"))
        time.sleep(0.5)
        server.process.kill()
        self.assertEqual(proxy.receive()["error"]["code"], -32000)
        self.assertEqual(proxy.finish(), 0)

    def test_proxy_token(self):
        token = {"LEOCAD_MCP_TOKEN": "secret"}
        self.start_server(environment=token)

        with self.assertRaises(urllib.error.HTTPError) as context:
            self.piece_count()

        context.exception.close()

        proxy = self.start("--mcp-stdio", environment=token)
        self.assertFalse(proxy.ask(add_brick(1))["result"]["isError"])
        self.assertEqual(self.piece_count("secret"), 1)
        self.assertEqual(proxy.finish(), 0)

        # The configuration isn't needed because the token is also in the runtime file.
        proxy = self.start("--mcp-stdio")
        self.assertEqual(len(proxy.ask(call(1, "get_model"))["result"]["structuredContent"]["pieces"]), 1)
        self.assertEqual(proxy.finish(), 0)

        # It's not used if other users could have read or changed the file.
        os.chmod(self.runtime_file(), 0o644)
        host = self.start("--mcp-stdio", environment=token)
        self.assertFalse(host.ask(call(1, "get_project"))["result"]["isError"])
        self.assertEqual(host.finish(), 0)
        self.assertIn(b"not an instance of LeoCAD", host.errors)

    def write_long_model(self):
        """Writes a model that check_model needs several seconds for, 1.2 million bricks that only need a few lines."""
        def line(x, y, z, name):
            return "1 4 %d %d %d 1 0 0 0 1 0 0 0 1 %s\n" % (x, y, z, name)

        path = os.path.join(self.directory.name, "long.mpd")

        with open(path, "w", encoding="utf-8") as file:
            file.write("0 FILE main.ldr\n" + "".join(line(0, level * -24, 0, "level.ldr") for level in range(120)))
            file.write("0 FILE level.ldr\n" + "".join(line(row * 800, 0, column * 400, "field.ldr") for row in range(10) for column in range(10)))
            file.write("0 FILE field.ldr\n" + "".join(line(row * 80, 0, column * 40, "3001.dat") for row in range(10) for column in range(10)))

        return path

    def get_state(self, token=None):
        """Returns the state of LeoCAD, which has to answer soon at any time."""
        start = time.monotonic()
        state = post(self.port, call("state", "get_project"), token)["result"]["structuredContent"]["state"]
        self.assertLess(time.monotonic() - start, LATENCY)
        return state

    def wait_state(self, running, token=None):
        end = time.monotonic() + TIMEOUT

        while ("tool" in self.get_state(token)) != running:
            self.assertLess(time.monotonic(), end)
            time.sleep(0.02)

    def start_post(self, message, session=None):
        """Sends a request and returns the connection without waiting for the reply."""
        body = json.dumps(message).encode()
        connection = socket.create_connection(("127.0.0.1", self.port), timeout=TIMEOUT)
        self.addCleanup(connection.close)
        connection.sendall(b"POST /mcp HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nContent-Type: application/json\r\nContent-Length: %d\r\n%s\r\n" % (self.port, len(body), b"Mcp-Session-Id: %s\r\n" % session if session else b"") + body)
        return connection

    def test_long_tool(self):
        """Other clients get answers while a tool is running, and they can't change anything."""
        self.start_server()
        self.assertFalse(post(self.port, call(1, "open_project", {"path": self.write_long_model()}))["result"]["isError"])
        check = self.start_post(call(1, "check_model"))
        proxy = self.start("--mcp-stdio")
        proxy.ask(INITIALIZE)
        self.wait_state(True)
        start = time.monotonic()
        self.assertEqual(post(self.port, request(1, "ping"))["result"], {})
        self.assertEqual(proxy.ask(request(2, "ping"))["result"], {})
        self.assertIn("tools", proxy.ask(request(3, "tools/list"))["result"])
        self.assertEqual(proxy.ask(call(4, "get_project"))["result"]["structuredContent"]["state"]["tool"]["name"], "check_model")
        self.assertLess(time.monotonic() - start, LATENCY)

        for message in (add_brick(5), call(6, "check_model"), call(7, "suggest_steps", {"apply": True})):
            result = proxy.ask(message)["result"]
            self.assertTrue(result["isError"])
            self.assertIn("LeoCAD is busy with check_model", result["content"][0]["text"])

        self.assertIn("tool", self.get_state())
        self.assertEqual(proxy.finish(), 0)
        reply = read_request(check)
        self.assertIn(b"200 OK", reply)
        self.assertEqual(json.loads(reply.split(b"\r\n\r\n", 1)[1])["result"]["structuredContent"]["parts"], 1200000)
        self.wait_state(False)
        self.assertFalse(post(self.port, add_brick(8))["result"]["isError"])

    def test_long_tool_cancel(self):
        """A tool ends with its client."""
        server = self.start_server()
        self.assertFalse(post(self.port, call(1, "open_project", {"path": self.write_long_model()}))["result"]["isError"])
        before = post(self.port, call(1, "get_model", {"summary": True}))["result"]
        apply = {"model": "level.ldr", "apply": True}

        # The connection is closed.
        for message in (call(1, "check_model"), call(1, "check_model", {"model": "main.ldr"})):
            connection = self.start_post(message)
            self.wait_state(True)
            connection.close()
            start = time.monotonic()
            self.wait_state(False)
            self.assertLess(time.monotonic() - start, LATENCY)

        # A notification in the same session, and the end of the session.
        for method in ("notification", "delete"):
            initialize = self.start_post(INITIALIZE)
            session = header(read_request(initialize), b"Mcp-Session-Id")
            self.start_post(call(5, "check_model"), session)
            self.wait_state(True)

            if method == "delete":
                connection = socket.create_connection(("127.0.0.1", self.port), timeout=TIMEOUT)
                self.addCleanup(connection.close)
                connection.sendall(b"DELETE /mcp HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nMcp-Session-Id: %s\r\n\r\n" % (self.port, session))
            else:
                self.start_post({"jsonrpc": "2.0", "method": "notifications/cancelled", "params": {"requestId": 5}}, session)

            self.wait_state(False)

        # A client of another LeoCAD that forwards its messages: a notification, and the end of standard input.
        proxy = self.start("--mcp-stdio")
        proxy.ask(INITIALIZE)
        proxy.send(call(2, "check_model"))
        self.wait_state(True)
        proxy.send({"jsonrpc": "2.0", "method": "notifications/cancelled", "params": {"requestId": 2}})
        self.wait_state(False)
        self.assertEqual(proxy.ask(request(3, "ping"))["result"], {})
        proxy.send(call(4, "check_model"))
        self.wait_state(True)
        start = time.monotonic()
        self.assertEqual(proxy.finish(), 0)
        self.assertLess(time.monotonic() - start, 1 + LATENCY)
        self.wait_state(False)
        self.assertEqual(len(proxy.output.splitlines()), 2)

        # Nothing was changed, and LeoCAD can be used like before.
        self.assertEqual(post(self.port, call(1, "get_model", {"summary": True}))["result"], before)
        self.assertFalse(post(self.port, call(1, "suggest_steps", apply))["result"]["isError"])
        self.start_post(call(1, "check_model"))
        self.wait_state(True)
        start = time.monotonic()
        server.process.send_signal(signal.SIGTERM)
        self.assertEqual(server.wait(), 0)
        self.assertLess(time.monotonic() - start, LATENCY)

    def test_long_tool_host(self):
        """The same for the client that started LeoCAD."""
        path = self.write_long_model()

        for end in ("notification", "input", "signal"):
            host = self.start("--mcp-stdio")
            host.ask(INITIALIZE)
            token = self.wait_token()
            self.assertFalse(host.ask(call(2, "open_project", {"path": path}))["result"]["isError"])
            host.send(call(3, "check_model"), request(4, "ping"))
            self.assertEqual(host.receive()["id"], 4)
            self.wait_state(True, token)
            self.assertIn("LeoCAD is busy with check_model", host.ask(call(5, "suggest_steps"))["result"]["content"][0]["text"])
            start = time.monotonic()

            if end == "notification":
                host.send({"jsonrpc": "2.0", "method": "notifications/cancelled", "params": {"requestId": 3}})
                self.wait_state(False, token)
                self.assertFalse(host.ask(add_brick(6))["result"]["isError"])
                self.assertFalse(host.ask(call(7, "undo"))["result"]["isError"])
            elif end == "signal":
                host.process.send_signal(signal.SIGTERM)

            self.assertEqual(host.finish() if end != "signal" else host.wait(), 0)
            self.assertLess(time.monotonic() - start, 1 + LATENCY)
            self.assertNotIn(b'"id":3', host.output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("leocad")
    parser.add_argument("--library", default="")
    options, remaining = parser.parse_known_args()
    LEOCAD = os.path.abspath(options.leocad)
    LIBRARY = os.path.abspath(options.library) if options.library else ""
    unittest.main(argv=[sys.argv[0], *remaining])
