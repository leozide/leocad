"""Prepare the cached parts and connections bundle for AppVeyor packaging."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
from tempfile import TemporaryDirectory
from urllib.request import Request, urlopen
from zipfile import BadZipFile, ZIP_DEFLATED, ZipFile, ZipInfo


SOURCES = Path(__file__).with_name("library-sources.json")
CACHE = Path("build/library-cache/Library.zip")
OUTPUT_NAMES = {"library.bin": "library.bin", "connections.bin": "shadow.bin"}


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def download(url, path):
    request = Request(url, headers={"User-Agent": "LeoCAD library preparation"})
    with urlopen(request, timeout=60) as response, path.open("wb") as stream:
        shutil.copyfileobj(response, stream)


def verify_ldraw(path):
    with ZipFile(str(path)) as archive:
        entries = {name.lower() for name in archive.namelist()}
        if ("ldraw/ldconfig.ldr" not in entries
                or not any(name.startswith("ldraw/parts/") and name.endswith(".dat") for name in entries)
                or not any(name.startswith("ldraw/p/") and name.endswith(".dat") for name in entries)):
            raise ValueError("LDraw ZIP is missing its configuration, parts, or primitives")
        invalid = archive.testzip()
        if invalid is not None:
            raise ValueError("Invalid LDraw ZIP member: {}".format(invalid))


def build_connections(source, output, commit):
    prefix = "shadow-{}/".format(commit)
    seen = set()
    digest = hashlib.sha256()
    with ZipFile(str(source)) as archive, ZipFile(str(output), "w") as connections:
        for name in sorted(archive.namelist()):
            if not name.startswith(prefix):
                raise ValueError("Unexpected Shadow ZIP path: {}".format(name))
            entry = name[len(prefix):]
            if name.endswith("/") or not (
                entry.startswith(("parts/", "p/")) or entry in ("LICENSE.md", "README.md")
            ):
                continue
            normalized = entry.lower()
            if ("\\" in entry or any(part in ("", ".", "..") for part in entry.split("/"))
                    or normalized in seen):
                raise ValueError("Invalid or duplicate Shadow ZIP path: {}".format(name))
            seen.add(normalized)
            payload = archive.read(name)
            # Hash sorted relative paths and their uncompressed file digests.
            digest.update(entry.encode("utf-8") + b"\0" + hashlib.sha256(payload).digest())
            connections.writestr(ZipInfo(entry), payload, ZIP_DEFLATED)
    if ("license.md" not in seen
            or not any(name.startswith("parts/") and name.endswith(".dat") for name in seen)
            or not any(name.startswith("p/") and name.endswith(".dat") for name in seen)):
        raise ValueError("Shadow ZIP is missing its license, parts, or primitives")
    return digest.hexdigest()


def build_bundle(target, work, sources, identity):
    ldraw_source = work / "ldraw-source.zip"
    library = work / "library.bin"
    shadow_source = work / "shadow-source.zip"
    connections = work / "connections.bin"
    ldraw = sources["ldraw"]
    download(ldraw["url"], ldraw_source)
    if sha256(ldraw_source) != ldraw["sha256"]:
        raise ValueError("SHA-256 mismatch for {}".format(ldraw["url"]))
    with ZipFile(str(ldraw_source)) as archive:
        if archive.namelist().count("library.bin") != 1:
            raise ValueError("LDraw release ZIP must contain one library.bin")
        with archive.open("library.bin") as source, library.open("wb") as output:
            shutil.copyfileobj(source, output)
    verify_ldraw(library)
    shadow = sources["shadow"]
    download(shadow["url"], shadow_source)
    if build_connections(shadow_source, connections, shadow["commit"]) != shadow["files_sha256"]:
        raise ValueError("Shadow file contents SHA-256 mismatch for {}".format(shadow["url"]))

    manifest = dict(identity, files={name: sha256(work / name) for name in OUTPUT_NAMES})
    with ZipFile(str(target), "w") as bundle:
        for name in sorted(OUTPUT_NAMES):
            bundle.writestr(ZipInfo(name), (work / name).read_bytes())
        bundle.writestr(ZipInfo("sources.json"), json.dumps(manifest, sort_keys=True) + "\n")


def unpack_bundle(bundle_path, work, identity):
    with ZipFile(str(bundle_path)) as bundle:
        if sorted(bundle.namelist()) != sorted(list(OUTPUT_NAMES) + ["sources.json"]):
            raise ValueError("Unexpected library bundle contents")
        manifest = json.loads(bundle.read("sources.json").decode("utf-8"))
        if not isinstance(manifest, dict):
            raise ValueError("Invalid library bundle manifest")
        if any(manifest.get(key) != value for key, value in identity.items()):
            raise ValueError("Library bundle uses different sources or generator")
        for name in OUTPUT_NAMES:
            path = work / name
            with bundle.open(name) as source, path.open("wb") as output:
                shutil.copyfileobj(source, output)
            if sha256(path) != manifest["files"][name]:
                raise ValueError("Invalid cached {}".format(name))


def prepare(lock, cache, output):
    sources = json.loads(lock.read_text(encoding="utf-8"))
    identity = {"sources": sources, "generator_sha256": sha256(Path(__file__))}
    cache.parent.mkdir(parents=True, exist_ok=True)
    output.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=str(output)) as stage_dir:
        stage = Path(stage_dir)
        try:
            unpack_bundle(cache, stage, identity)
        except (OSError, BadZipFile, KeyError, TypeError, ValueError) as error:
            print("Generating library bundle: {}".format(error))
            with TemporaryDirectory(dir=str(cache.parent)) as cache_dir:
                work = Path(cache_dir)
                bundle = work / "Library.zip"
                build_bundle(bundle, work, sources, identity)
                unpack_bundle(bundle, stage, identity)
                os.replace(str(bundle), str(cache))
        else:
            print("Using cached library bundle: {}".format(cache))
        for source, destination in OUTPUT_NAMES.items():
            os.replace(str(stage / source), str(output / destination))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sources", type=Path, default=SOURCES)
    parser.add_argument("--cache", type=Path, default=CACHE)
    parser.add_argument("--output", type=Path, default=Path("."))
    args = parser.parse_args()
    try:
        prepare(args.sources, args.cache, args.output)
    except (OSError, BadZipFile, KeyError, TypeError, ValueError) as error:
        parser.exit(1, "Could not prepare libraries: {}\n".format(error))


if __name__ == "__main__":
    main()
