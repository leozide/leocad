"""Stage a prepared CPython runtime in the desktop release directory layout."""

import argparse
import json
import os
from pathlib import Path
from pathlib import PurePosixPath
import shutil
import zipfile

import prepare_python

OPTIONAL_COMPONENTS = {
    "__pycache__", "ensurepip", "idlelib", "site-packages", "test", "tests",
    "tkinter", "turtle", "turtledemo", "venv",
}
NATIVE_SUFFIXES = (".dll", ".dylib", ".pyd", ".so")


def excluded_module_path(name):
    path = PurePosixPath(name)
    parts = tuple(part.lower() for part in path.parts)
    if parts and parts[0].startswith("config-3.13-"):
        return True
    if path.name.lower() in ("turtle.py", "turtle.pyc", "turtle.cfg"):
        return True
    return any(part in OPTIONAL_COMPONENTS for part in parts) or any(
        path.name.lower().endswith(suffix) for suffix in NATIVE_SUFFIXES
    )


def write_filtered_zip(source, destination):
    with zipfile.ZipFile(str(source), "r") as archive:
        with zipfile.ZipFile(
            str(destination), "w", zipfile.ZIP_DEFLATED, compresslevel=9
        ) as output:
            for item in archive.infolist():
                if item.is_dir() or excluded_module_path(item.filename):
                    continue
                output.writestr(item.filename, archive.read(item), zipfile.ZIP_DEFLATED)


def write_stdlib_zip(source, destination):
    with zipfile.ZipFile(
        str(destination), "w", zipfile.ZIP_DEFLATED, compresslevel=9
    ) as output:
        for path in sorted(source.rglob("*")):
            if not path.is_file() or path.is_symlink():
                continue
            relative = path.relative_to(source).as_posix()
            if excluded_module_path(relative):
                continue
            output.write(str(path), relative, zipfile.ZIP_DEFLATED)


def copy_loose_runtime(runtime, destination, include_libpython):
    destination.mkdir(parents=True, exist_ok=True)
    for item in runtime.iterdir():
        name = item.name.lower()
        if name == "pkgconfig" or name.startswith(("itcl", "tcl", "thread", "tk")):
            continue
        if name.startswith(("libtcl", "libtk")):
            continue
        if not include_libpython and name.startswith("libpython"):
            continue
        if item.name == "python3.13":
            extension_source = item / "lib-dynload"
            if extension_source.is_dir():
                extension_destination = destination / item.name / "lib-dynload"
                extension_destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copytree(str(extension_source), str(extension_destination),
                                symlinks=True, ignore=ignore_optional_extensions)
            continue
        if item.is_dir() and not item.is_symlink():
            shutil.copytree(str(item), str(destination / item.name), symlinks=True)
        elif item.is_symlink():
            (destination / item.name).symlink_to(os.readlink(str(item)))
        elif item.is_file():
            shutil.copy2(str(item), str(destination / item.name))


def ignore_optional_extensions(_directory, names):
    excluded = OPTIONAL_COMPONENTS | {"tcl", "tk", "tcl8", "tcl9"}
    return [name for name in names if name.lower() in excluded or
            name.lower().startswith(("_tkinter", "tcl", "tk"))]


def write_posix_runtime(runtime, destination, include_libpython=True):
    destination.mkdir(parents=True, exist_ok=True)
    stdlib = runtime / "python3.13"
    stdlib_zip = destination / "python3.13.zip"
    write_stdlib_zip(stdlib, stdlib_zip)
    copy_loose_runtime(runtime, destination, include_libpython)


def copy_windows_runtime(runtime, destination):
    destination.mkdir(parents=True, exist_ok=True)
    for item in runtime.iterdir():
        # LeoCAD supplies explicit PyConfig paths and its own executable.
        if item.suffix.lower() in ("._pth", ".exe", ".cat"):
            continue
        if item.name.lower().startswith("_tkinter"):
            continue
        if item.name.lower().startswith(("tcl", "tk")):
            continue
        target = destination / item.name
        if item.name.lower() == "python313.zip":
            write_filtered_zip(item, target)
        elif item.is_dir() and not item.is_symlink():
            shutil.copytree(str(item), str(target), symlinks=True,
                            ignore=ignore_optional_extensions)
        elif item.is_symlink():
            target.symlink_to(os.readlink(str(item)))
        else:
            shutil.copy2(str(item), str(target))


def copy_contents(source, destination):
    destination.mkdir(parents=True, exist_ok=True)
    for item in source.iterdir():
        target = destination / item.name
        if item.is_dir() and not item.is_symlink():
            shutil.copytree(str(item), str(target), symlinks=True)
        elif item.is_symlink():
            target.symlink_to(os.readlink(str(item)))
        else:
            shutil.copy2(str(item), str(target))


def stage(target, destination):
    lock = json.loads(prepare_python.SOURCES.read_text(encoding="utf-8"))
    source = prepare_python.OUTPUT / target
    prepare_python.verify_output(source, target, lock)
    runtime = source / "runtime"
    licenses = source / "licenses"

    if target.startswith("windows-"):
        copy_windows_runtime(runtime, destination)
        license_destination = destination / "licenses" / "python"
    elif target.startswith("linux-"):
        write_posix_runtime(runtime, destination / "usr" / "lib")
        license_destination = (
            destination / "usr" / "share" / "licenses" / "leocad" / "python"
        )
    else:
        frameworks = destination / "Frameworks"
        resources = destination / "Resources"
        frameworks.mkdir(parents=True, exist_ok=True)
        resources.mkdir(parents=True, exist_ok=True)
        for item in runtime.iterdir():
            if item.name.startswith("libpython") and item.is_file():
                shutil.copy2(str(item), str(frameworks / item.name))
        write_posix_runtime(runtime, resources / "python", include_libpython=False)
        license_destination = resources / "licenses" / "python"

    copy_contents(licenses, license_destination)
    print("Staged {} Python runtime at {}".format(target, destination))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--target", required=True,
        choices=("windows-x86_64", "linux-x86_64", "macos-x86_64", "macos-arm64", "macos-universal")
    )
    parser.add_argument("--destination", required=True, type=Path,
                        help="App directory, AppDir, or macOS Contents directory")
    args = parser.parse_args()
    try:
        stage(args.target, args.destination)
    except (OSError, ValueError, KeyError, prepare_python.PrepareError) as error:
        parser.exit(1, "Could not stage Python runtime: {}\n".format(error))


if __name__ == "__main__":
    main()
