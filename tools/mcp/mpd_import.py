#!/usr/bin/env python3
"""Sends an LDraw file of any size to LeoCAD, one model per call of its MCP tools. Only uses the standard library.

    tools/mcp/mpd_import.py city.mpd --url http://127.0.0.1:3845/mcp
    tools/mcp/mpd_import.py city.mpd --start build/release/leocad --library library.bin --check --snapshot city.png --save /tmp/city.mpd

Submodels are sent before the models that use them. A model that is already in the project with the same number of pieces
is left out, so an import that was stopped can be started again. A part with drawn geometry that is already there is always left out.
"""

import argparse
import base64
import json
import os
import shutil
import signal
import statistics
import sys
import tempfile
import time

import leocad_client
from leocad_client import ToolError

MESSAGE_LIMIT = 3_500_000  # Bytes of a message, LeoCAD accepts 4 MiB.


class Section:
    """What is known about a model without having its lines in memory."""

    def __init__(self, name, begin):
        self.name = name
        self.begin = begin
        self.end = begin
        self.pieces = 0
        self.geometry = False
        self.references = {}  # Name in lower case to the number of times that it's used.


def decode(data):
    try:
        return data.decode("utf-8")
    except UnicodeDecodeError:
        return data.decode("latin-1")


def scan(path, default_name):
    """Reads the file line by line and returns the models in it, and warnings."""
    sections, warnings = [], []
    names = {}
    early_geometry = False
    early_lines = 0  # Before the first marker, or outside of all models if the first one isn't FILE.
    current = Section(default_name, 0)
    implicit = current
    outside = False
    position = 0

    with open(path, "rb") as file:
        for number, line in enumerate(file, 1):
            begin = position
            position += len(line)
            tokens = line.split(None, 2)

            if not tokens:
                continue

            kind = tokens[0]

            if current is implicit and implicit and not (kind == b"0" and tokens[1:2] and tokens[1] in (b"FILE", b"NOFILE", b"!DATA")):
                early_lines += 1
                early_geometry = early_geometry or kind in (b"1", b"2", b"3", b"4", b"5")

            if kind == b"0":
                command = tokens[1] if len(tokens) > 1 else b""

                if command in (b"FILE", b"NOFILE", b"!DATA"):
                    if current:
                        current.end = begin

                    # LeoCAD doesn't open such files either.
                    if command == b"FILE" and early_geometry and not outside:
                        raise ToolError("line %d: geometry before the first FILE statement" % number)

                    # A model without a name can also end before the first one with a name.
                    if current is implicit and implicit and early_geometry:
                        names[implicit.name.lower()] = implicit
                        sections.append(implicit)
                        early_lines = 0
                        implicit = None

                    current = None
                    outside = command != b"FILE"
                    implicit = None if command == b"FILE" else implicit

                    if command == b"!DATA":
                        warnings.append("embedded data was left out: " + (decode(tokens[2]).strip() if len(tokens) > 2 else ""))
                    elif command == b"FILE":
                        current = Section(decode(tokens[2]).strip() if len(tokens) > 2 else "", position)

                        if current.name.lower() in names:
                            raise ToolError("line %d: duplicate model '%s', names are case-insensitive" % (number, current.name))

                        names[current.name.lower()] = current
                        sections.append(current)
            elif current is None:
                if kind == b"1":
                    raise ToolError("line %d: piece reference outside a model" % number)
            elif kind == b"1":
                fields = line.split(None, 14)

                if len(fields) > 14:
                    name = decode(fields[14]).strip().lower()
                    current.references[name] = current.references.get(name, 0) + 1
                    current.pieces += 1
            elif kind in (b"2", b"3", b"4", b"5"):
                current.geometry = True

    if current:
        current.end = position

    if sections and early_lines:
        warnings.append("%d lines before the first model were left out" % early_lines)

    # A file without names has a single model.
    return sections or ([implicit] if implicit else []), warnings


def sort_sections(sections):
    """Submodels before the ones that use them, otherwise in the order of the file."""
    by_name = {section.name.lower(): section for section in sections}
    state = {}
    result = []

    for first in sections:
        stack = [(first, None)]

        while stack:
            section, children = stack.pop()

            if children is None:
                if state.get(section) == "done":
                    continue

                state[section] = "open"
                children = iter([by_name[name] for name in section.references if name in by_name])

            for child in children:
                if state.get(child) == "open":
                    raise ToolError("the model %s contains itself, through %s" % (child.name, section.name))

                if state.get(child) is None:
                    stack.append((section, children))
                    stack.append((child, None))
                    break
            else:
                state[section] = "done"
                result.append(section)

    return result


def count_parts(ordered, inline_parts):
    """Number of parts in each model, including the ones in its submodels."""
    counts = {}

    for section in ordered:
        name = section.name.lower()
        counts[name] = 1 if name in inline_parts else sum(counts.get(reference, 1) * number for reference, number in section.references.items())

    return counts


class Importer:
    def __init__(self, options, client):
        self.options = options
        self.client = client
        self.start_file = None
        self.result = {"file": options.file, "phases": {}}

    def phase(self, name, start, **values):
        entry = {"seconds": round(time.monotonic() - start, 3), **values, **self.client.memory()}
        self.result["phases"][name] = entry
        print("%s: %s" % (name, json.dumps(entry)), flush=True)

    def get_models(self):
        models = self.client.call("list_models")[0]["structuredContent"]["models"]
        return {model["name"].lower(): model for model in models}

    def prepare_project(self, root):
        """Makes the root the main model if the project is still empty, by opening a file that only has this name."""
        project = self.client.call("get_project")[0]["structuredContent"]
        models = project["models"]

        if self.options.save and not project["file"] and not project["modified"] and len(models) == 1 and not models[0]["pieces"]:
            # LeoCAD writes the previous folder of a project to all models if it's saved to another one.
            handle, path = tempfile.mkstemp(".mpd", "leocad-import-", os.path.dirname(os.path.abspath(self.options.save)))

            # It's removed after the project is saved to another file, LeoCAD would ask the user what to do about it before.
            self.start_file = path

            with open(handle, "w", encoding="utf-8") as file:
                file.write("0 FILE %s\n0 NOFILE\n" % root.name)

            self.client.call("open_project", {"path": path})

    def remove_start_file(self):
        if self.start_file:
            os.remove(self.start_file)
            self.start_file = None

    def send(self, section, text, replace, temporary):
        # The text is escaped in the message, which makes it longer.
        if len(json.dumps(text)) < MESSAGE_LIMIT:
            return self.client.call("put_model", {"name": section.name, "ldraw": text, "replace": replace})

        path = os.path.join(temporary, "section.mpd")

        with open(path, "w", encoding="utf-8", newline="") as file:
            file.write("0 FILE %s\n" % section.name)
            file.write(text)

        try:
            return self.client.call("import_models", {"path": path, "replace": replace})
        finally:
            os.remove(path)

    def send_all(self, ordered, temporary):
        start = time.monotonic()
        existing = self.get_models()
        times, skipped, missing = [], 0, set()

        for section in ordered:
            model = existing.get(section.name.lower())
            empty = model is not None and not model["pieces"] and not model.get("inline_part")

            if model is not None and not empty:
                if model.get("inline_part") or model["pieces"] == section.pieces:
                    skipped += 1
                    continue

                if not self.options.replace:
                    raise ToolError("the project already has another model named %s, use --replace to replace it" % section.name)

        with open(self.options.file, "rb") as file:
            for section in ordered:
                model = existing.get(section.name.lower())

                if model is not None and (model.get("inline_part") or (model["pieces"] == section.pieces and section.pieces)):
                    continue

                file.seek(section.begin)
                result, duration = self.send(section, decode(file.read(section.end - section.begin)), model is not None, temporary)
                times.append((duration, section.name))
                missing.update(result["structuredContent"].get("missing_parts", []))
                missing.update(result["structuredContent"].get("unknown_models", []))

                if len(times) % 500 == 0:
                    print("  %d of %d models, %.0f s" % (len(times), len(ordered) - skipped, time.monotonic() - start), flush=True)

        durations = [duration for duration, _ in times]
        details = {"calls": len(times), "skipped": skipped}

        if times:
            details.update(median=round(statistics.median(durations), 3), p95=round(sorted(durations)[int(len(times) * 0.95)], 3), slowest=round(max(times)[0], 3), slowest_model=max(times)[1])

        self.phase("import", start, **details)

        for name in sorted(missing):
            print("Warning: not found: " + name)

    def snapshot(self, path, model):
        result, _ = self.client.call("get_snapshot", {"model": model, "width": self.options.width, "height": self.options.height, "viewpoint": self.options.viewpoint})
        image = next(item for item in result["content"] if item["type"] == "image")

        with open(path, "wb") as file:
            file.write(base64.b64decode(image["data"]))

    def run(self, temporary):
        options = self.options
        start = time.monotonic()
        sections, warnings = scan(options.file, os.path.basename(options.file))

        for warning in warnings:
            print("Warning: " + warning)

        if not sections:
            raise ToolError("the file has no models")

        root = sections[0]
        ordered = sort_sections(sections)
        self.phase("scan", start, models=len(sections), lines_with_parts=sum(section.pieces for section in sections))

        if not options.keep_project:
            self.prepare_project(root)

        self.send_all(ordered, temporary)
        start = time.monotonic()
        self.client.settle()
        self.phase("settle", start)
        self.client.call("set_active_model", {"model": root.name})

        start = time.monotonic()
        inline_parts = {name for name, model in self.get_models().items() if model.get("inline_part")}
        expected = count_parts(ordered, inline_parts)[root.name.lower()]
        summary = self.client.call("get_model", {"model": root.name, "summary": True})[0]["structuredContent"]
        self.phase("summary", start, root=root.name, total_parts=summary["total_parts"], parts_in_file=expected, bounding_box=summary["bounding_box"], missing_parts=summary.get("missing_parts", []))
        complete = summary["total_parts"] == expected

        if not complete:
            print("Error: LeoCAD has %d parts, but there are %d in the file" % (summary["total_parts"], expected))

        # Saved first, so that a problem later doesn't lose the import.
        if options.save:
            start = time.monotonic()
            self.client.call("save_project", {"path": os.path.abspath(options.save), "overwrite": options.overwrite})
            self.remove_start_file()
            self.phase("save", start, file_mb=round(os.path.getsize(options.save) / 1e6, 1))

        if options.check:
            start = time.monotonic()
            result, _ = self.client.call("check_model", {"model": root.name, "limit": 20})
            print(result["content"][0]["text"])
            self.phase("check", start, **{key: value for key, value in result["structuredContent"].items() if not isinstance(value, (list, dict))})

        if options.snapshot:
            start = time.monotonic()
            self.snapshot(options.snapshot, options.snapshot_model or root.name)
            self.phase("snapshot", start, file=options.snapshot)

        return complete


def parse_arguments():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("file", help="LDraw file to import, the first model in it is the main one")
    parser.add_argument("--url", default=leocad_client.DEFAULT_URL, help="address of the MCP server, default: %(default)s")
    parser.add_argument("--token", help="token of the server. Others can see it in the list of processes, so better set the LEOCAD_MCP_TOKEN environment variable, which is used instead of this option")
    parser.add_argument("--start", metavar="LEOCAD", help="start this executable with its own configuration and without a window on the screen, and stop it at the end")
    parser.add_argument("--library", help="parts library for --start")
    parser.add_argument("--work", help="folder for the configuration of --start, default: a temporary one")
    parser.add_argument("--replace", action="store_true", help="replace models that are already in the project with another number of pieces")
    parser.add_argument("--keep-project", action="store_true", help="add the models to the project that is open, also if it's empty")
    parser.add_argument("--check", action="store_true", help="look for overlapping and loose pieces")
    parser.add_argument("--save", help="save the project to this file")
    parser.add_argument("--overwrite", action="store_true", help="replace the file of --save if it already exists")
    parser.add_argument("--snapshot", help="save a picture as this PNG file")
    parser.add_argument("--snapshot-model", help="model in the picture, default: the main one")
    parser.add_argument("--viewpoint", default="home", help="side of the picture, see the get_snapshot tool, default: %(default)s")
    parser.add_argument("--width", type=int, default=1600)
    parser.add_argument("--height", type=int, default=1200)
    parser.add_argument("--out", help="write the times and results to this JSON file")
    parser.add_argument("--limit", type=float, default=1200, help="time limit of a call in seconds, default: %(default)g")
    options = parser.parse_args()
    options.file = os.path.abspath(options.file)

    if options.start:
        options.start = os.path.abspath(options.start)

    if options.save and not options.overwrite and os.path.exists(options.save):
        parser.error("%s already exists, use --overwrite to replace it" % options.save)

    return options


def main():
    options = parse_arguments()
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))
    temporary = tempfile.mkdtemp(prefix="leocad-import-")
    client = None
    importer = None

    try:
        if options.start:
            work = os.path.abspath(options.work) if options.work else temporary
            os.makedirs(work, exist_ok=True)
            client = leocad_client.Instance(options.start, os.path.abspath(options.library) if options.library else None, work, limit=options.limit, name="mpd_import")
        else:
            client = leocad_client.Client(options.url, os.environ.get("LEOCAD_MCP_TOKEN") or options.token, options.limit, "mpd_import")

            try:
                client.initialize()
            except OSError as error:
                raise ToolError("LeoCAD can't be reached at %s: %s" % (options.url, error)) from error

        importer = Importer(options, client)
        complete = importer.run(temporary)

        if options.out:
            with open(options.out, "w", encoding="utf-8") as file:
                json.dump(importer.result, file, indent=1)
                file.write("\n")

        return 0 if complete else 1
    except (ToolError, OSError) as error:
        print("Error: %s" % error, file=sys.stderr)
        return 1
    finally:
        if client:
            client.stop()

        if importer and importer.start_file:
            if options.start:
                importer.remove_start_file()
            else:
                print("The project wasn't saved, LeoCAD has it open as %s" % importer.start_file, file=sys.stderr)

        shutil.rmtree(temporary, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
