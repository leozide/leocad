"""Stage a prepared CPython runtime in the desktop release directory layout."""

import argparse
import json
import os
from pathlib import Path
from pathlib import PurePosixPath
import re
import shutil
import stat
import tempfile
import zipfile

import prepare_python

OPTIONAL_COMPONENTS = {
    "__pycache__", "ensurepip", "idlelib", "site-packages", "test", "tests",
    "tkinter", "turtle", "turtledemo", "venv", "pip", "tcl", "tk", "lib-dynload",
}
NATIVE_SUFFIXES = (".dll", ".dylib", ".pyd", ".so")
STAGE_MANIFEST = ".leocad-python-stage.json"


def excluded_module_path(name):
    path = PurePosixPath(name)
    parts = tuple(part.lower() for part in path.parts)
    if parts and parts[0].startswith("config-3.13-"):
        return True
    if path.name.lower() in (
        "turtle.py", "turtle.pyc", "turtle.cfg", "mypy.ini",
        "fetch_macholib", "fetch_macholib.bat",
    ):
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


def copy_extensions(source, destination, suffix):
    for item in source.glob("*" + suffix):
        if item.name.lower().startswith(("_tkinter", "_test", "xxlimited", "xxsubtype")):
            continue
        destination.mkdir(parents=True, exist_ok=True)
        shutil.copy2(str(item), str(destination / item.name))


def write_posix_runtime(runtime, destination, include_libpython=True):
    destination.mkdir(parents=True, exist_ok=True)
    stdlib = runtime / "python3.13"
    write_stdlib_zip(stdlib, destination / "python3.13.zip")
    extensions = Path("python3.13/lib-dynload")
    copy_extensions(runtime / extensions, destination / extensions, ".so")
    if include_libpython:
        for item in runtime.glob("libpython3.13.so*"):
            if item.is_file() and not item.is_symlink():
                shutil.copy2(str(item), str(destination / item.name))


def copy_windows_runtime(runtime, destination):
    destination.mkdir(parents=True, exist_ok=True)
    write_filtered_zip(runtime / "python313.zip", destination / "python313.zip")
    copy_extensions(runtime, destination, ".pyd")
    if (runtime / "DLLs").is_dir():
        copy_extensions(runtime / "DLLs", destination / "DLLs", ".pyd")
    for item in runtime.glob("*.dll"):
        if not item.name.lower().startswith(("tcl", "tk")):
            shutil.copy2(str(item), str(destination / item.name))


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


def build_layout(target, source, destination):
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
    examples = examples_directory(target, destination)
    examples.mkdir(parents=True, exist_ok=True)
    sources = prepare_python.ROOT / "docs/python"
    for script in [sources / "leocad.pyi", *sources.glob("*.py")]:
        shutil.copyfile(str(script), str(examples / script.name))


def examples_directory(target, destination):
    if target.startswith("linux-"):
        destination /= "usr/share/leocad"
    elif target.startswith("macos-"):
        destination /= "Resources"
    return destination / "examples/python"


def read_staged_files(manifest):
    if manifest.is_symlink():
        raise ValueError("Staging manifest is a symbolic link: {}".format(manifest))
    if not manifest.exists():
        return set()
    if not manifest.is_file():
        raise ValueError("Staging manifest is not a regular file: {}".format(manifest))

    names = json.loads(manifest.read_text(encoding="utf-8"))
    if not isinstance(names, list):
        raise ValueError("Invalid staging manifest: {}".format(manifest))

    files = set()
    for name in names:
        if not isinstance(name, str) or any(char in name for char in "\\:\0"):
            raise ValueError("Invalid path in staging manifest: {!r}".format(name))
        parts = name.split("/")
        if (any(not part or part in (".", "..") for part in parts) or
                parts[0].lower() == STAGE_MANIFEST or
                (os.name == "nt" and any(part.endswith((" ", ".")) for part in parts))):
            raise ValueError("Invalid path in staging manifest: {!r}".format(name))
        files.add(Path(*parts))
    return files


def check_stage_directory(directory):
    try:
        info = directory.lstat()
    except FileNotFoundError:
        return
    if (not stat.S_ISDIR(info.st_mode) or
            getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT):
        raise ValueError("Staging path is not a regular directory: {}".format(directory))


def write_staged_files(manifest, temporary, files):
    names = sorted(path.as_posix() for path in files)
    temporary.write_text(json.dumps(names, indent=2) + "\n", encoding="utf-8")
    temporary.replace(manifest)


def install_layout(layout, destination):
    manifest = destination / STAGE_MANIFEST
    previous_files = read_staged_files(manifest)
    files = set()
    directories = set()
    for path in layout.rglob("*"):
        relative = path.relative_to(layout)
        if path.is_dir() and not path.is_symlink():
            directories.add(relative)
        else:
            files.add(relative)

    stale_files = previous_files - files
    checked_directories = directories | {
        parent for path in stale_files for parent in path.parents if parent.parts
    }
    for relative in sorted(checked_directories):
        check_stage_directory(destination / relative)
    for relative in files:
        path = destination / relative
        if path.is_dir() and not path.is_symlink():
            raise ValueError("Staging file would replace a directory: {}".format(path))

    # Record both sets before changing loose files so an interrupted run can be retried.
    temporary_manifest = layout.parent / STAGE_MANIFEST
    write_staged_files(manifest, temporary_manifest, previous_files | files)
    for relative in sorted(stale_files):
        path = destination / relative
        if path.is_symlink() or path.is_file():
            path.unlink()
    for relative in sorted(directories):
        (destination / relative).mkdir(exist_ok=True)
    for relative in sorted(files):
        (layout / relative).replace(destination / relative)
    write_staged_files(manifest, temporary_manifest, files)
    return files


def write_nsis_inventory(output, files):
    """Record only the Python payload, never other files in the Qt appdir."""
    lines = []
    for path in sorted(files):
        if not all(re.fullmatch(r"[A-Za-z0-9_.-]+", part) and part != ".."
                   for part in path.parts):
            raise ValueError(f"Unsupported installer path: {path}")
        name = path.as_posix().replace("/", "\\")
        lines.append(f'WriteRegStr HKLM "${{PYTHON_KEY}}" "{name}" ""\n')
    output.write_text("".join(lines), encoding="ascii")


def stage(target, destination):
    lock = json.loads(prepare_python.SOURCES.read_text(encoding="utf-8"))
    source = prepare_python.OUTPUT / target
    prepare_python.verify_output(source, target, lock)
    destination.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".leocad-python-", dir=str(destination)) as temporary:
        layout = Path(temporary) / "layout"
        build_layout(target, source, layout)
        files = install_layout(layout, destination)
    print("Staged {} Python runtime at {}".format(target, destination))
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--target", required=True,
        choices=("windows-x86_64", "linux-x86_64", "macos-x86_64", "macos-arm64", "macos-universal")
    )
    parser.add_argument("--destination", required=True, type=Path,
                        help="App directory, AppDir, or macOS Contents directory")
    parser.add_argument("--nsis-inventory", type=Path,
                        help="Write the Windows installer include outside the app directory")
    args = parser.parse_args()
    if args.nsis_inventory and args.target != "windows-x86_64":
        parser.error("--nsis-inventory requires --target windows-x86_64")
    try:
        files = stage(args.target, args.destination)
        if args.nsis_inventory:
            write_nsis_inventory(args.nsis_inventory, files)
    except (OSError, ValueError, KeyError, prepare_python.PrepareError) as error:
        parser.exit(1, "Could not stage Python runtime: {}\n".format(error))


if __name__ == "__main__":
    main()
