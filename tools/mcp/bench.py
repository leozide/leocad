#!/usr/bin/env python3
"""Measures LeoCAD with large models, through its MCP server. Only uses the standard library.

    tools/mcp/bench.py --binary qt6=build/release/leocad --library library.bin --out result.json

Starts LeoCAD with an isolated configuration under xvfb-run, so everything is drawn by software OpenGL.
See README.md in this folder for the options and for results.
"""

import argparse
import base64
import collections
import ctypes
import datetime
import http.client
import json
import os
import platform
import random
import re
import shutil
import signal
import socket
import statistics
import subprocess
import sys
import tempfile
import threading
import time

SEED = 20261225
SECTION_PIECES = 2000
FIELD_SECTIONS = 50
FLAT_STEP_PIECES = 100
STEP_PIECES = 40000  # Number of pieces that are moved to another step.
FOOTPRINT = 20  # Studs on each side of a section, a multiple of 4.
PLATE_HEIGHT = 8
STUD = 20
SCREEN = "-screen 0 1280x1024x24"

# LDraw codes of common solid colors, and direct colors.
COLORS = ["0", "1", "2", "4", "5", "6", "7", "14", "15", "19", "25", "27", "28", "70", "71", "72", "73", "84", "85", "288", "308", "320", "326", "378"]
COLORS += ["0x2%06X" % color for color in random.Random(SEED).sample(range(0x1000000), 24)]


class PhaseError(Exception):
    """A phase that has no result, the text says why."""


def section_lines(index, count=SECTION_PIECES, steps=0):
    """Full layers of plates on top of each other, so that each plate is on the studs of the layer below."""
    generator = random.Random(SEED * 1000003 + index)
    lines = []
    layer = 0

    def add(part, x, z, turned):
        if len(lines) < count:
            matrix = "0 0 1 0 1 0 -1 0 0" if turned else "1 0 0 0 1 0 0 0 1"
            lines.append("1 %s %g %d %g %s %s.dat" % (generator.choice(COLORS), x * STUD, -PLATE_HEIGHT * (layer + 1), z * STUD, matrix, part))

    while len(lines) < count:
        # The strips are two studs deep. Moving the cuts and turning every other layer locks the layers together.
        along_x = layer % 2 == 0

        for strip in range(0, FOOTPRINT, 2):
            position = 0

            while position < FOOTPRINT:
                kind = generator.randrange(4)
                left = FOOTPRINT - position

                if kind == 0 and left >= 4:
                    plates = [("3020", 4, position + 2, strip + 1)]
                elif kind <= 1 and left >= 2:
                    plates = [("3022", 2, position + 1, strip + 1)]
                elif kind == 2 and left >= 2:
                    plates = [("3023", 2, position + 1, strip + 0.5), ("3023", 0, position + 1, strip + 1.5)]
                else:
                    plates = [("3024", 1, position + 0.5, strip + 0.5), ("3024", 0, position + 0.5, strip + 1.5)]

                for part, length, along, across in plates:
                    if along_x:
                        add(part, along, across, False)
                    else:
                        add(part, across, along, True)

                    position += length

        layer += 1

    if steps:
        return [line for number, piece in enumerate(lines, 1) for line in ([piece, "0 STEP"] if number % steps == 0 and number < count else [piece])]

    return lines


def grid_reference(name, number, columns, spacing):
    return "1 16 %d 0 %d 1 0 0 0 1 0 0 0 1 %s" % (number % columns * spacing, number // columns * spacing, name)


def project_models(pieces):
    """Yields the name and the lines of each model, submodels before the ones that use them. The root is last."""
    sections = pieces // SECTION_PIECES
    fields = []

    for first in range(0, sections, FIELD_SECTIONS):
        names = []

        for index in range(first, min(first + FIELD_SECTIONS, sections)):
            names.append("section-%05d.ldr" % index)
            yield names[-1], section_lines(index)

        fields.append("field-%03d.ldr" % (first // FIELD_SECTIONS))
        yield fields[-1], [grid_reference(name, number, 10, FOOTPRINT * STUD) for number, name in enumerate(names)]

    yield None, [grid_reference(name, number, 10, 10 * FOOTPRINT * STUD) for number, name in enumerate(fields)]


def write_project(path, pieces):
    """Writes the same project as a file, used if LeoCAD didn't save one."""
    # The first model in the file is the one that is shown.
    with open(path, "w", encoding="ascii") as file:
        fields = (pieces // SECTION_PIECES + FIELD_SECTIONS - 1) // FIELD_SECTIONS
        root = [grid_reference("field-%03d.ldr" % number, number, 10, 10 * FOOTPRINT * STUD) for number in range(fields)]
        file.write("0 FILE root.ldr\n%s\n0 NOFILE\n" % "\n".join(root))

        for name, lines in project_models(pieces):
            if name:
                file.write("0 FILE %s\n%s\n0 NOFILE\n" % (name, "\n".join(lines)))


def write_flat(path, pieces):
    with open(path, "w", encoding="ascii") as file:
        file.write("\n".join(section_lines(0, pieces, FLAT_STEP_PIECES)) + "\n")


def available_memory():
    with open("/proc/meminfo", encoding="ascii") as file:
        return next(int(line.split()[1]) * 1024 for line in file if line.startswith("MemAvailable:"))


def free_port():
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        return listener.getsockname()[1]


def allow_debugger(command):
    """Runs in the process that becomes LeoCAD, so that gdb can attach where only a parent process may do that."""
    try:
        PR_SET_PTRACER = 0x59616D61
        ctypes.CDLL(None).prctl(PR_SET_PTRACER, ctypes.c_ulong(-1), 0, 0, 0)
    except (OSError, AttributeError):
        pass

    os.execv(command[0], command)


class LeoCAD:
    def __init__(self, options, binary, directory):
        self.options = options
        self.port = free_port()
        self.stop_reason = None
        self.pid = None
        self.next_id = 1
        self.samples = []
        environment = dict(os.environ, QT_QPA_PLATFORM="xcb", LIBGL_ALWAYS_SOFTWARE="true")

        for name in ("LEOCAD_MCP_TOKEN", "LEOCAD_LIB", "WAYLAND_DISPLAY"):
            environment.pop(name, None)

        for name in ("CONFIG", "CACHE", "DATA"):
            environment["XDG_%s_HOME" % name] = os.path.join(directory, name.lower())

        environment["XDG_RUNTIME_DIR"] = os.path.join(directory, "runtime")
        environment["TMPDIR"] = directory
        os.makedirs(environment["XDG_RUNTIME_DIR"], mode=0o700, exist_ok=True)

        self.log = open(os.path.join(directory, "leocad.log"), "ab")
        self.process = subprocess.Popen(["xvfb-run", "-a", "-s", SCREEN, sys.executable, os.path.abspath(__file__), "--exec", binary, "--mcp", "--mcp-port", str(self.port), "-l", options.library],
                                        env=environment, stdin=subprocess.DEVNULL, stdout=self.log, stderr=self.log, start_new_session=True)
        self.finished = threading.Event()
        self.watcher = threading.Thread(target=self.watch_memory, daemon=True)
        self.watcher.start()

        try:
            self.start_time = self.wait_until_ready(binary)
        except BaseException:
            self.stop()
            raise

    def wait_until_ready(self, binary):
        start = time.monotonic()

        while time.monotonic() - start < 120:
            if self.process.poll() is not None:
                raise PhaseError("LeoCAD exited at startup, see leocad.log")

            try:
                self.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "bench", "version": "1"}}, 60)
                self.pid = self.find_process(os.path.realpath(binary))
                return time.monotonic() - start
            except OSError:
                time.sleep(0.1)

        raise PhaseError("LeoCAD didn't start its server")

    def find_process(self, binary):
        for name in os.listdir("/proc"):
            try:
                if name.isdigit() and os.getpgid(int(name)) == self.process.pid and os.readlink("/proc/%s/exe" % name) == binary:
                    return int(name)
            except OSError:
                pass

        raise PhaseError("the LeoCAD process wasn't found")

    def watch_memory(self):
        while not self.finished.wait(0.5):
            if available_memory() < self.options.min_free * 2 ** 30:
                self.stop_reason = "stopped because less than %g GB of memory was free" % self.options.min_free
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

    def request(self, method, params, timeout):
        body = json.dumps({"jsonrpc": "2.0", "id": self.next_id, "method": method, "params": params}).encode()
        self.next_id += 1
        connection = http.client.HTTPConnection("127.0.0.1", self.port, timeout=max(timeout, 0.01))

        try:
            connection.request("POST", "/mcp", body, {"Content-Type": "application/json", "Accept": "application/json, text/event-stream"})
            response = connection.getresponse()
            data = response.read()
        finally:
            connection.close()

        if response.status != 200:
            raise PhaseError("HTTP status %d: %s" % (response.status, data[:200]))

        return json.loads(data)

    def call(self, name, arguments=None, deadline=None):
        """Returns the result of a tool and the time that it took."""
        reply, duration = self.timed_request(name, "tools/call", {"name": name, "arguments": arguments or {}}, deadline)
        result = reply.get("result")

        if result is None or result.get("isError"):
            raise PhaseError("%s failed: %s" % (name, json.dumps(reply)[:400]))

        return result, duration

    def ping(self, deadline):
        """Returns the time until LeoCAD answers a request that it has nothing to do for."""
        return self.timed_request("ping", "ping", {}, deadline)[1]

    def timed_request(self, name, method, params, deadline):
        timeout = deadline - time.monotonic() if deadline else self.options.limit
        done = threading.Event()
        sampler = threading.Thread(target=self.sample, args=(name, done), daemon=True)

        if self.options.samples:
            sampler.start()

        start = time.monotonic()

        try:
            if timeout <= 0:
                raise socket.timeout()

            return self.request(method, params, timeout), time.monotonic() - start
        except socket.timeout as error:
            raise PhaseError("no answer to %s within the time limit" % name) from error
        except (OSError, http.client.HTTPException) as error:
            raise PhaseError(self.stop_reason or "LeoCAD closed the connection during %s: %r" % (name, error)) from error
        finally:
            done.set()

            if self.options.samples:
                sampler.join()

    def sample(self, name, done):
        """Records what the main thread does during calls that take long."""
        delay = self.options.sample_delay

        while not done.wait(delay):
            try:
                output = subprocess.run(["gdb", "-nx", "-batch", "-iex", "set debuginfod enabled off", "-p", str(self.pid), "-ex", "bt -frame-arguments none 60"],
                                        stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=120).stdout.decode(errors="replace")
            except (OSError, subprocess.TimeoutExpired):
                return

            frames = [match.group(1) for match in re.finditer(r"^#\d+\s+(?:0x[0-9a-f]+ in )?(.+?) \(", output, re.MULTILINE)]

            if frames:
                self.samples.append((name, frames))

            delay = self.options.sample_delay * 2

    def take_samples(self):
        """Functions of LeoCAD by the number of samples that they are in, the innermost function of each sample first."""
        inner, inclusive = collections.Counter(), collections.Counter()
        count = len(self.samples)

        for _, frames in self.samples:
            own = [re.sub(r"<.*", "", frame) for frame in frames if re.match(r"(lc|Project::|std::.*lc[A-Z])", frame)]
            inner[(frames[0][:80] + " < " + own[0]) if own and own[0] != frames[0] else frames[0][:80]] += 1
            inclusive.update(set(name for name in own if not re.match(r"lcMcp|lcApplication|std::", name)))

        self.samples = []

        return {"count": count, "innermost": inner.most_common(6), "inclusive": inclusive.most_common(12)} if count else None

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


class Scenario:
    """A model of one size with one executable. Phases that can't finish become a part of the result."""

    def __init__(self, options, name, binary, kind, pieces):
        self.options = options
        self.binary = binary
        self.kind = kind
        self.pieces = pieces
        self.directory = os.path.join(options.work, "%s-%s-%d" % (name, kind, pieces))
        self.result = {"binary": name, "kind": kind, "pieces": pieces, "phases": {}}
        self.app = None
        self.root = None

    def phase(self, name, function):
        """Returns True if the phase finished and LeoCAD can be used for the next one."""
        if not self.app:
            return False

        print("  %-14s" % name, end="", flush=True)
        start = time.monotonic()
        entry = {}

        try:
            entry.update(function(start + self.options.limit) or {})
            entry.setdefault("seconds", time.monotonic() - start)
        except PhaseError as error:
            entry = {"error": self.app.stop_reason or str(error), "after_seconds": time.monotonic() - start, **getattr(error, "details", {})}

        entry.update(self.app.memory())
        samples = self.app.take_samples()

        if samples:
            entry["samples"] = samples

        self.result["phases"][name] = entry
        print(json.dumps({key: round(value, 3) if isinstance(value, float) else value for key, value in entry.items() if key != "samples"}), flush=True)

        if "error" in entry and not entry["error"].startswith(("edit_model failed", "undo failed")):
            self.stop()
            return False

        return True

    def stop(self):
        if self.app:
            self.app.stop()
            self.app = None

    def start(self):
        self.stop()

        try:
            self.app = LeoCAD(self.options, self.binary, self.directory)
        except PhaseError as error:
            self.result["phases"]["start"] = {"error": str(error)}

    def import_models(self, deadline):
        self.root = self.app.call("get_project")[0]["structuredContent"]["active_model"]
        times, slowest = [], None
        sent = 0
        start = time.monotonic()

        try:
            for name, lines in project_models(self.pieces):
                arguments = {"name": name or self.root, "ldraw": "\n".join(lines) + "\n"}

                if name is None:
                    arguments["replace"] = True

                _, duration = self.app.call("put_model", arguments, deadline)
                times.append(duration)
                sent += len(lines) if name and name.startswith("section") else 0
                slowest = max(slowest or (0, ""), (duration, name or "root"))

                if len(times) % 500 == 0:
                    print("[%d calls %.0f s] " % (len(times), time.monotonic() - start), end="", flush=True)
        except PhaseError as error:
            error.details = {"calls": len(times), "pieces_sent": sent}
            raise

        return {"seconds": time.monotonic() - start, "calls": len(times), "in_calls": sum(times), "median": statistics.median(times), "p95": sorted(times)[int(len(times) * 0.95)],
                "max": slowest[0], "max_model": slowest[1], "root_call": times[-1]}

    def settle(self, deadline):
        """Waits until LeoCAD has nothing more to do for a few seconds, the time doesn't include these."""
        start = last_busy = time.monotonic()
        longest = 0

        while time.monotonic() - last_busy < 3:
            duration = self.app.ping(deadline)
            longest = max(longest, duration)

            if duration > 0.1:
                last_busy = time.monotonic()

            time.sleep(0.05)

        return {"seconds": last_busy - start, "longest_wait": longest}

    def open_file(self, path):
        def function(deadline):
            result, duration = self.app.call("open_project", {"path": path, "discard_changes": True}, deadline)
            self.root = result["structuredContent"]["active_model"]
            return {"seconds": duration, "start_seconds": self.app.start_time}
        return function

    def summary(self, deadline):
        result, duration = self.app.call("get_model", {"model": self.root, "summary": True}, deadline)
        return {"seconds": duration, "total_parts": result["structuredContent"]["total_parts"]}

    def snapshot(self, deadline):
        result, duration = self.app.call("get_snapshot", {"width": 800, "height": 600}, deadline)
        image = next(item for item in result["content"] if item["type"] == "image")

        with open(os.path.join(self.options.work, os.path.basename(self.directory) + ".png"), "wb") as file:
            file.write(base64.b64decode(image["data"]))

        return {"seconds": duration}

    def save(self, path):
        def function(deadline):
            _, duration = self.app.call("save_project", {"path": path, "overwrite": True}, deadline)
            return {"seconds": duration, "file_mb": round(os.path.getsize(path) / 1e6, 1)}
        return function

    def tool(self, name, arguments):
        return lambda deadline: {"seconds": self.app.call(name, arguments, deadline)[1]}

    def change_step(self, deadline):
        """Moves pieces to the last step in a single call."""
        ids = []

        for offset in range(0, min(self.pieces, STEP_PIECES), 5000):
            ids.append([piece["id"] for piece in self.app.call("get_model", {"model": self.root, "offset": offset, "limit": 5000}, deadline)[0]["structuredContent"]["pieces"]])

        step = self.pieces // FLAT_STEP_PIECES
        _, duration = self.app.call("edit_model", {"model": self.root, "ops": [{"op": "set", "pieces": pieces, "step": step} for pieces in ids]}, deadline)
        return {"seconds": duration, "moved": sum(map(len, ids))}

    def edits(self):
        self.phase("edit", self.tool("edit_model", {"model": self.root, "ops": [{"op": "add", "part": "3024.dat", "color": 4, "position": [0, 8, 0]}]}))
        self.phase("undo", self.tool("undo", {"model": self.root}))

        if self.kind == "flat":
            self.phase("insert_step", self.tool("insert_step", {"step": 2}))
            self.phase("undo_step", self.tool("undo", {"model": self.root}))
            self.phase("change_step", self.change_step)
            self.phase("undo_change", self.tool("undo", {"model": self.root}))

    def run(self):
        saved = os.path.join(self.directory, "saved.mpd")
        generated = os.path.join(self.directory, "generated.mpd")
        phases = self.result["phases"]
        os.makedirs(self.directory, exist_ok=True)

        try:
            self.start()

            if self.kind == "flat":
                write_flat(generated, self.pieces)
                self.phase("open", self.open_file(generated))
            else:
                self.phase("import", self.import_models)

            self.phase("settle", self.settle)
            self.phase("get_project", self.tool("get_project", {}))
            self.phase("summary", self.summary)
            self.phase("save", self.save(saved))
            self.phase("snapshot", self.snapshot)
            self.edits()
            self.start()

            # What the first process couldn't do is tried again with the file.
            if "seconds" not in phases.get("save", {}):
                if self.kind != "flat":
                    write_project(generated, self.pieces)

                saved = generated

            self.phase("reopen", self.open_file(saved))
            phases.get("reopen", {})["file"] = "saved" if saved != generated else "generated"
            self.phase("reopen_settle", self.settle)

            for name, function in (("summary", self.summary), ("save", self.save(os.path.join(self.directory, "again.mpd"))), ("snapshot", self.snapshot)):
                if name not in phases:
                    self.phase(name, function)

            if "edit" not in phases:
                self.edits()
        finally:
            self.stop()

            if self.options.keep:
                print("  files are in", self.directory)
            else:
                shutil.rmtree(self.directory, ignore_errors=True)


def format_table(results):
    phases = []

    for result in results:
        phases += [name for name in result["phases"] if name not in phases]

    rows = [["phase"] + ["%s %s %s" % (result["binary"], result["kind"], format(result["pieces"], ",")) for result in results]]

    for name in phases:
        row = [name + " (s)"]

        for result in results:
            entry = result["phases"].get(name)
            row.append("-" if entry is None else "failed after %.0f" % entry.get("after_seconds", 0) if "error" in entry else "%.3g" % entry["seconds"] if entry["seconds"] < 100 else "%.0f" % entry["seconds"])

        rows.append(row)

    for key, title in (("median", "put_model median (s)"), ("p95", "put_model p95 (s)"), ("max", "put_model max (s)")):
        rows.append([title] + ["%.3f" % result["phases"]["import"][key] if key in result["phases"].get("import", {}) else "-" for result in results])

    rows.append(["file (MB)"] + [str(result["phases"].get("save", {}).get("file_mb", "-")) for result in results])
    rows.append(["peak memory (MB)"] + [str(max((entry.get("peak_mb", 0) for entry in result["phases"].values()), default="-")) for result in results])
    widths = [max(len(row[column]) for row in rows) for column in range(len(rows[0]))]
    lines = ["| " + " | ".join(cell.ljust(width) for cell, width in zip(row, widths)) + " |" for row in rows]
    lines.insert(1, "|" + "|".join("-" * (width + 2) for width in widths) + "|")

    return "\n".join(lines)


def machine():
    model = next((line.split(":", 1)[1].strip() for line in open("/proc/cpuinfo", encoding="utf-8") if line.startswith("model name")), platform.machine())
    pages = os.sysconf("SC_PHYS_PAGES") * os.sysconf("SC_PAGE_SIZE")

    return {"cpu": model, "threads": os.cpu_count(), "memory_gb": round(pages / 2 ** 30), "system": platform.platform(), "opengl": "software (Mesa under Xvfb, LIBGL_ALWAYS_SOFTWARE)"}


def parse_arguments():
    def numbers(text):
        return [int(number) for number in text.split(",") if number]

    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--binary", action="append", required=True, metavar="NAME=PATH", help="executable to measure, can be repeated")
    parser.add_argument("--library", required=True, help="library.bin")
    parser.add_argument("--work", help="folder for the configuration and the models, default: a temporary one")
    parser.add_argument("--out", required=True, help="JSON file for the results")
    parser.add_argument("--append", action="store_true", help="add the results to the ones that are already in the file")
    parser.add_argument("--nested", type=numbers, default=[100000, 1000000, 10000000], help="sizes of the projects with submodels, default: 100000,1000000,10000000")
    parser.add_argument("--flat", type=numbers, default=[50000, 200000], help="sizes of the projects with one model, default: 50000,200000")
    parser.add_argument("--limit", type=float, default=1200, help="time limit of each phase in seconds, default: 1200")
    parser.add_argument("--min-free", type=float, default=3, help="stop LeoCAD if less memory than this is free, in GB, default: 3")
    parser.add_argument("--no-samples", dest="samples", action="store_false", help="don't use gdb to find out what LeoCAD does in slow calls")
    parser.add_argument("--sample-delay", type=float, default=5, help="seconds until the first sample of a call, later ones take twice as long, default: 5")
    parser.add_argument("--keep", action="store_true", help="keep the models and the logs")
    options = parser.parse_args()
    options.library = os.path.abspath(options.library)
    options.samples = options.samples and shutil.which("gdb") is not None
    options.binaries = []

    for binary in options.binary:
        name, separator, path = binary.partition("=")
        path = os.path.abspath(path)

        if not separator or not os.access(path, os.X_OK):
            parser.error("--binary must be NAME=PATH of an executable")

        options.binaries.append((name, path))

    return options


def main():
    if sys.argv[1:2] == ["--exec"]:
        allow_debugger(sys.argv[2:])

    options = parse_arguments()
    temporary = None

    if options.work:
        options.work = os.path.abspath(options.work)
        os.makedirs(options.work, exist_ok=True)
    else:
        temporary = tempfile.TemporaryDirectory(prefix="leocad-bench-")
        options.work = temporary.name

    # Stops LeoCAD if this script is asked to end.
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))

    report = {"date": datetime.date.today().isoformat(), "machine": machine(), "seed": SEED, "section_pieces": SECTION_PIECES, "phase_limit_seconds": options.limit, "results": []}
    print(json.dumps(report["machine"]))

    if options.append and os.path.exists(options.out):
        with open(options.out, encoding="utf-8") as file:
            report["results"] = json.load(file)["results"]

    try:
        # The largest ones are last, so that there are results early.
        for pieces, kind in sorted([(size, "nested") for size in options.nested] + [(size, "flat") for size in options.flat]):
            for name, path in options.binaries:
                print("%s, %s, %s pieces, software OpenGL" % (name, kind, format(pieces, ",")), flush=True)
                scenario = Scenario(options, name, path, kind, pieces)
                report["results"].append(scenario.result)
                scenario.run()

                with open(options.out, "w", encoding="utf-8") as file:
                    json.dump(report, file, indent=1)
                    file.write("\n")

        print("\nSoftware OpenGL, %(cpu)s, %(threads)d threads, %(memory_gb)d GB\n" % report["machine"])
        print(format_table(report["results"]))
    finally:
        if temporary:
            temporary.cleanup()


if __name__ == "__main__":
    main()
