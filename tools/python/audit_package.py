"""Check a staged desktop tree before signing or building the installer."""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import zipfile

import prepare_python
import stage_python


def output(*args):
    env = {k: v for k, v in os.environ.items() if not k.startswith("LD_")}
    return subprocess.check_output(args, env=dict(env, LC_ALL="C"),
                                   encoding="utf-8", errors="replace")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def inside(root, path):
    return root.resolve() in path.resolve().parents


def check_files(target, root):
    """Compare with a fresh layout, independent of the destination inventory."""
    source = prepare_python.OUTPUT / target
    lock = json.loads(prepare_python.SOURCES.read_text(encoding="utf-8"))
    prepare_python.verify_output(source, target, lock)
    files = stage_python.read_staged_files(root / stage_python.STAGE_MANIFEST)
    with tempfile.TemporaryDirectory() as temp:
        layout = Path(temp)
        stage_python.build_layout(target, source, layout)
        expected = {p.relative_to(layout) for p in layout.rglob("*") if p.is_file()}
        require(files == expected, f"Incorrect staged inventory: {files ^ expected}")
        for name in expected:
            path = root / name
            require(path.is_file() and inside(root, path) and path.stat().st_size,
                    f"Missing or empty file: {path}")
            if name.suffix == ".zip":
                check_zip(layout / name, path)
            else:
                require(prepare_python.sha256(path) == prepare_python.sha256(layout / name),
                        f"Incorrect staged file: {path}")

    required = ["1-LICENSE.txt", "pybind11-LICENSE", "leocad.pyi"]
    if target.startswith("windows"):
        required.extend(("2-LICENSE.txt", "_ssl.pyd", "_sqlite3.pyd"))
    for name in required:
        require(any(p.name == name for p in files), f"Missing {name}")
    for path in root.rglob("*"):
        if path.is_dir():
            continue
        name = path.name.lower()
        if (path.suffix.lower() in (".pyd", ".pyi", ".py", ".pyc", ".a", ".lib",
                                    ".h", ".hpp", ".o", "._pth", ".pdb", ".pri")
                or name.startswith(("python", "libpython", "libtcl", "libtk",
                                    "_tkinter", "tcl8", "tk8", "_test"))
                or "lib-dynload" in path.relative_to(root).parts
                or "site-packages" in path.relative_to(root).parts):
            require(path.relative_to(root) in files, f"Unexpected package file: {path}")
    return files


def check_zip(expected, actual):
    with zipfile.ZipFile(expected) as source, zipfile.ZipFile(actual) as archive:
        names = source.namelist()
        require(names == archive.namelist(), f"Unexpected ZIP contents: {actual}")
        for name in names:
            require(not stage_python.excluded_module_path(name)
                    and source.read(name) == archive.read(name), f"Bad ZIP entry: {name}")


def windows_dependencies(root, path):
    imports = output("dumpbin", "/nologo", "/dependents", str(path))
    names = re.findall(r"^\s+([^\s]+\.dll)\s*$", imports, re.I | re.M)
    system = Path(os.environ["SystemRoot"]) / "System32"
    for name in names:
        lower = name.lower()
        require(Path(name).name == name and ":" not in name, f"Invalid DLL: {name}")
        if lower.startswith(("api-ms-win-", "ext-ms-win-")):
            continue
        if (root / name).is_file():
            yield root / name
        else:
            require(not lower.startswith(("python", "qt", "libssl", "libcrypto",
                                          "sqlite", "libffi")) and (system / name).is_file(),
                    f"{path}: missing {name}")


# Libraries supplied by the Linux base system, graphics and desktop stacks.
SYSTEM_SO = re.compile(
    r"lib(?:c|m|dl|pthread|rt|resolv|util|nsl|anl|gcc_s|stdc\+\+|z|crypt|"
    r"GL\w*|EGL|OpenGL|drm|glapi|gbm|X\w+|xcb[\w-]*|xkbcommon[\w-]*|"
    r"wayland-[\w-]+|fontconfig|freetype|expat|dbus-1|glib-2.0|gobject-2.0|"
    r"gthread-2.0|gmodule-2.0|gio-2.0|pcre\w*|pcre2-\d+|udev|uuid|selinux|"
    r"bsd|md|systemd|cap|mount|blkid|lzma|zstd|png\d*|ffi|gcrypt|gpg-error|"
    r"lz4|brotli\w+|bz2|attr|apparmor|harfbuzz|graphite2)\.so(?:\.\d+)*"
)


def linux_dependencies(root, path):
    dynamic = output("readelf", "-d", str(path))
    for value in re.findall(r"\((?:RUNPATH|RPATH)\).*?\[(.*?)\]", dynamic):
        for entry in value.split(":"):
            resolved = Path(entry.replace("$ORIGIN", str(path.parent)))
            require((entry == "$ORIGIN" or entry.startswith("$ORIGIN/"))
                    and inside(root, resolved), f"{path}: unsafe search path {entry}")
    needed = set(re.findall(r"\(NEEDED\).*?\[(.*?)\]", dynamic))
    for name in needed:
        require("/" not in name, f"{path}: absolute dependency {name}")
    linked = output("ldd", str(path))
    # ldd prints the system loader without a "name => path" mapping.
    needed.discard("ld-linux-x86-64.so.2")
    require("not found" not in linked, f"{path}: {linked}")
    for name, resolved in re.findall(r"^\s*(\S+) => (.+?) \(0x", linked, re.M):
        if name not in needed:
            continue
        needed.remove(name)
        dep = Path(resolved)
        if inside(root, dep):
            yield dep.resolve()
        else:
            require(SYSTEM_SO.fullmatch(name) and
                    str(dep.resolve()).startswith(("/lib/", "/lib64/", "/usr/lib/",
                                                    "/usr/lib64/")),
                    f"{path}: external dependency {dep}")
    require(not needed, f"{path}: unresolved dependencies {needed}")


def mac_dependencies(root, path):
    for arch in ("arm64", "x86_64"):
        commands = output("otool", "-arch", arch, "-l", str(path))
        for entry in re.findall(r"cmd LC_RPATH\s+cmdsize \d+\s+path (.*?) \(offset", commands):
            base = entry.replace("@loader_path", str(path.parent)).replace(
                "@executable_path", str(root / "MacOS"))
            require(entry.startswith(("@loader_path", "@executable_path"))
                    and inside(root, Path(base)), f"{path}: unsafe rpath {entry}")
        if path.name == "LeoCAD":
            require("@executable_path/../Frameworks" in commands, "Missing Frameworks rpath")
        linked = output("otool", "-arch", arch, "-L", str(path))
        for line in linked.splitlines()[1:]:
            name = line.strip().split(" (compatibility version")[0]
            if name.startswith(("/usr/lib/", "/System/Library/")):
                continue
            dep = Path(name.replace("@rpath", str(root / "Frameworks"))
                       .replace("@loader_path", str(path.parent))
                       .replace("@executable_path", str(root / "MacOS")))
            require(name.startswith("@") and inside(root, dep) and dep.is_file(),
                    f"{path} ({arch}): unresolved {name}")
            yield dep


def audit(target, root):
    files = check_files(target, root)
    executable, library, dependencies = {
        "macos-universal": ("MacOS/LeoCAD", "Frameworks/libpython3.13.dylib",
                            mac_dependencies),
        "linux-x86_64": ("usr/bin/leocad", "usr/lib/libpython3.13.so.1.0",
                         linux_dependencies),
        "windows-x86_64": ("leocad.exe", "python313.dll", windows_dependencies),
    }[target]
    arches = {"arm64", "x86_64"} if target == "macos-universal" else {"x86_64"}
    pending = {root / p for p in files if p.suffix in (".so", ".dll", ".pyd", ".dylib")}
    pending.update((root / executable, root / library))
    if target == "macos-universal":
        for path in root.rglob("*"):
            if (path.is_file() and not path.is_symlink()
                    and prepare_python.binary_architectures(path)):
                pending.add(path)
    checked = set()
    while pending:
        path = pending.pop().resolve()
        if path in checked:
            continue
        require(inside(root, path) and prepare_python.binary_architectures(path) == arches,
                f"Invalid architecture or missing binary: {path}")
        checked.add(path)
        linked = set(dependencies(root, path))
        if path == root / executable:
            require(root / library in linked, f"{path}: missing bundled libpython dependency")
        pending.update(linked)
    print(f"Verified {len(files)} staged files and {len(checked)} binaries for {target}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", required=True, choices=(
        "macos-universal", "linux-x86_64", "windows-x86_64"))
    parser.add_argument("--destination", required=True, type=Path)
    args = parser.parse_args()
    audit(args.target, args.destination.resolve())
