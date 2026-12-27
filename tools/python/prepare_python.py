"""Prepare pinned CPython and pybind11 inputs for an opt-in LeoCAD build."""

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import platform
import re
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[2]
SOURCES = Path(__file__).with_name("python-sources.json")
CACHE = ROOT / "build" / "python-cache"
OUTPUT = ROOT / "build" / "python"


class PrepareError(Exception):
    """A pinned dependency could not be prepared or verified."""


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def json_sha256(value):
    payload = json.dumps(value, sort_keys=True, separators=(",", ":")).encode("utf-8")
    return hashlib.sha256(payload).hexdigest()


def target_for_host():
    system = platform.system().lower()
    machine = platform.machine().lower()
    if system == "windows" and machine in ("amd64", "x86_64"):
        return "windows-x86_64"
    if system == "linux" and machine in ("amd64", "x86_64"):
        return "linux-x86_64"
    if system == "darwin" and machine in ("x86_64", "amd64"):
        return "macos-x86_64"
    if system == "darwin" and machine in ("arm64", "aarch64"):
        return "macos-arm64"
    raise PrepareError("Unsupported build host: {} {}".format(system, machine))


def safe_name(name):
    if not name or "\\" in name or ":" in name or name.startswith("/"):
        raise PrepareError("Unsafe archive path: {}".format(name))
    path = PurePosixPath(name)
    if any(part in ("", ".", "..") for part in path.parts):
        raise PrepareError("Unsafe archive path: {}".format(name))
    return path


def within(root, relative):
    path = root.joinpath(*safe_name(relative).parts)
    resolved_root = os.path.realpath(str(root))
    resolved_path = os.path.realpath(str(path))
    if os.path.commonpath((resolved_root, resolved_path)) != resolved_root:
        raise PrepareError("Archive path escapes extraction root: {}".format(relative))
    return path


def _extract_zip(archive_path, destination):
    with zipfile.ZipFile(str(archive_path)) as archive:
        for info in archive.infolist():
            path = within(destination, info.filename.rstrip("/"))
            mode = info.external_attr >> 16
            if mode & 0o170000 == 0o120000:
                raise PrepareError("ZIP symbolic links are not accepted: {}".format(info.filename))
            if info.is_dir():
                path.mkdir(parents=True, exist_ok=True)
            else:
                path.parent.mkdir(parents=True, exist_ok=True)
                with archive.open(info) as source, path.open("wb") as output:
                    shutil.copyfileobj(source, output)


def _extract_tar(archive_path, destination):
    pending_links = []
    with tarfile.open(str(archive_path), "r:gz") as archive:
        members = archive.getmembers()
        for member in members:
            path = within(destination, member.name.rstrip("/"))
            if member.isdir():
                path.mkdir(parents=True, exist_ok=True)
            elif member.isfile():
                path.parent.mkdir(parents=True, exist_ok=True)
                source = archive.extractfile(member)
                if source is None:
                    raise PrepareError("Missing archive data: {}".format(member.name))
                with source, path.open("wb") as output:
                    shutil.copyfileobj(source, output)
            elif member.issym():
                target = member.linkname
                if target.startswith("/") or "\\" in target or ":" in target:
                    raise PrepareError("Escaping symbolic link: {}".format(member.name))
                # Create every parent before installing any archive links.
                path.parent.mkdir(parents=True, exist_ok=True)
                pending_links.append((path, member.linkname))
            else:
                raise PrepareError("Unsupported tar member: {}".format(member.name))
        for path, target in pending_links:
            if not path.exists() and not path.is_symlink():
                os.symlink(target, str(path))

        # A later link can change the meaning of an earlier target's "..".
        root = destination.resolve()
        for path, _ in pending_links:
            try:
                path.resolve().relative_to(root)
            except (ValueError, RuntimeError, OSError) as error:
                raise PrepareError("Escaping symbolic link: {}".format(path)) from error


def extract(archive_path, kind, destination):
    destination.mkdir(parents=True, exist_ok=True)
    if kind == "zip":
        _extract_zip(archive_path, destination)
    elif kind == "tar.gz":
        _extract_tar(archive_path, destination)
    else:
        raise PrepareError("Unsupported pinned archive type: {}".format(kind))


def obtain(item, offline):
    digest = item.get("sha256")
    if not isinstance(digest, str) or len(digest) != 64 or any(c not in "0123456789abcdef" for c in digest):
        raise PrepareError("Missing verified SHA-256 pin for {}".format(item["url"]))
    suffix = ".zip" if item["archive"] == "zip" else ".tar.gz"
    cached = CACHE / (digest + suffix)
    CACHE.mkdir(parents=True, exist_ok=True)
    if cached.exists():
        if sha256(cached) == digest:
            return cached
        cached.unlink()
    if offline:
        raise PrepareError("Offline cache miss for {} ({})".format(item["url"], digest))
    temporary = CACHE / (digest + ".download")
    try:
        request = urllib.request.Request(item["url"], headers={"User-Agent": "LeoCAD Python dependency preparer"})
        with urllib.request.urlopen(request, timeout=60) as response, temporary.open("wb") as output:
            shutil.copyfileobj(response, output)
        if sha256(temporary) != digest:
            raise PrepareError("SHA-256 mismatch for {}".format(item["url"]))
        os.replace(str(temporary), str(cached))
    finally:
        if temporary.exists():
            temporary.unlink()
    return cached


def require(root, names):
    for name in names:
        if not within(root, name).exists():
            raise PrepareError("Archive is missing required path: {}".format(name))


def copy_tree(source, destination):
    if destination.exists():
        shutil.rmtree(str(destination))
    shutil.copytree(str(source), str(destination), symlinks=True)


def copy_contents(source, destination):
    destination.mkdir(parents=True, exist_ok=True)
    for child in source.iterdir():
        target = destination / child.name
        if child.is_dir() and not child.is_symlink():
            shutil.copytree(str(child), str(target), symlinks=True)
        elif child.is_symlink():
            os.symlink(os.readlink(str(child)), str(target))
        else:
            shutil.copy2(str(child), str(target))


def binary_architectures(path):
    """Read architecture identifiers from ELF, PE, and Mach-O file headers."""
    try:
        with path.open("rb") as stream:
            data = stream.read(4096)
    except OSError:
        return set()
    if data.startswith(b"\x7fELF") and len(data) >= 20:
        endian = "little" if data[5] == 1 else "big"
        machine = int.from_bytes(data[18:20], endian)
        return {"x86_64"} if machine == 62 else {"arm64"} if machine == 183 else set()
    if data.startswith(b"MZ") and len(data) >= 64:
        offset = int.from_bytes(data[60:64], "little")
        if len(data) >= offset + 6 and data[offset:offset + 4] == b"PE\0\0":
            machine = int.from_bytes(data[offset + 4:offset + 6], "little")
            return {"x86_64"} if machine == 0x8664 else {"arm64"} if machine == 0xAA64 else set()
    if len(data) >= 8 and data[:4] in (b"\xcf\xfa\xed\xfe", b"\xfe\xed\xfa\xcf"):
        endian = "little" if data[:4] == b"\xcf\xfa\xed\xfe" else "big"
        cpu = int.from_bytes(data[4:8], endian)
        return {"x86_64"} if cpu == 0x01000007 else {"arm64"} if cpu == 0x0100000C else set()
    if len(data) >= 8 and data[:4] in (b"\xca\xfe\xba\xbe", b"\xbe\xba\xfe\xca"):
        endian = "big" if data[:4] == b"\xca\xfe\xba\xbe" else "little"
        count = int.from_bytes(data[4:8], endian)
        found = set()
        for index in range(min(count, 64)):
            start = 8 + index * 20
            if len(data) < start + 4:
                break
            cpu = int.from_bytes(data[start:start + 4], endian)
            if cpu == 0x01000007:
                found.add("x86_64")
            elif cpu == 0x0100000C:
                found.add("arm64")
        return found
    return set()


def file_inventory(root):
    """Hash all prepared files and record links without following directory links."""
    entries = {}
    for directory, directories, files in os.walk(str(root), followlinks=False):
        base = Path(directory)
        for name in directories[:] + files:
            path = base / name
            relative = path.relative_to(root).as_posix()
            if relative == "manifest.json":
                continue
            if path.is_symlink():
                within(root, relative)
                entries[relative] = {"link": os.readlink(str(path))}
            elif path.is_file():
                entries[relative] = {"sha256": sha256(path)}
    return entries


def import_library_architectures(path):
    """Read COFF import objects from an MSVC archive."""
    data = path.read_bytes()
    if not data.startswith(b"!<arch>\n") or b"python313.dll\0" not in data.lower():
        return set()
    found = set()
    offset = 8
    while offset + 60 <= len(data):
        header = data[offset:offset + 60]
        if header[58:60] != b"\x60\n":
            return set()
        try:
            size = int(header[48:58].strip())
        except ValueError:
            return set()
        member = data[offset + 60:offset + 60 + size]
        if len(member) != size:
            return set()
        if member.startswith(b"\0\0\xff\xff") and len(member) >= 8:
            machine = int.from_bytes(member[6:8], "little")
            if machine == 0x8664:
                found.add("x86_64")
            elif machine == 0xAA64:
                found.add("arm64")
        offset += 60 + size + size % 2
    return found


def is_shared_library(path, target):
    """Check the file type as well as its CPU before accepting a link input."""
    with path.open("rb") as stream:
        header = stream.read(4096)
        if target.startswith("linux"):
            if len(header) < 20 or not header.startswith(b"\x7fELF"):
                return False
            endian = "little" if header[5] == 1 else "big"
            return header[4] == 2 and int.from_bytes(header[16:18], endian) == 3

        thin_magic = (b"\xcf\xfa\xed\xfe", b"\xfe\xed\xfa\xcf")
        if header[:4] in thin_magic:
            endian = "little" if header[:4] == thin_magic[0] else "big"
            return len(header) >= 16 and int.from_bytes(header[12:16], endian) == 6
        if header[:4] not in (b"\xca\xfe\xba\xbe", b"\xbe\xba\xfe\xca") or len(header) < 8:
            return False
        endian = "big" if header[:4] == b"\xca\xfe\xba\xbe" else "little"
        count = int.from_bytes(header[4:8], endian)
        if not 0 < count <= 64 or len(header) < 8 + count * 20:
            return False
        for index in range(count):
            offset = 8 + index * 20
            slice_offset = int.from_bytes(header[offset + 8:offset + 12], endian)
            stream.seek(slice_offset)
            thin = stream.read(16)
            if len(thin) < 16 or thin[:4] not in thin_magic:
                return False
            slice_endian = "little" if thin[:4] == thin_magic[0] else "big"
            if int.from_bytes(thin[12:16], slice_endian) != 6:
                return False
        return True


def validate_link(result, target):
    if target.startswith("windows"):
        path = result / "link" / "python313.lib"
        architectures = import_library_architectures(path) if path.is_file() else set()
    else:
        name = "libpython3.13.so" if target.startswith("linux") else "libpython3.13.dylib"
        path = result / "link" / name
        architectures = binary_architectures(path) if path.is_file() else set()
        runtime = result / "runtime" / name
        if not path.is_file() or not is_shared_library(path, target):
            raise PrepareError("Missing or invalid CPython link library: {}".format(path))
        if not runtime.is_file() or sha256(path) != sha256(runtime):
            raise PrepareError("CPython link library does not match runtime: {}".format(path))
    expected = {"arm64"} if target == "macos-arm64" else {"x86_64"}
    if target == "macos-universal":
        expected = {"arm64", "x86_64"}
    if not expected.issubset(architectures):
        raise PrepareError("Missing or invalid CPython link library: {}".format(path))


def validate_prepared(result, target, version):
    header = result / "include" / "patchlevel.h"
    if not header.is_file():
        raise PrepareError("CPython headers are missing patchlevel.h")
    text = header.read_text(encoding="ascii", errors="replace")
    expected = tuple(version.split("."))
    for name, value in zip(("PY_MAJOR_VERSION", "PY_MINOR_VERSION", "PY_MICRO_VERSION"), expected):
        pattern = r"^\s*#define\s+{}\s+{}(?:\s|$)".format(name, re.escape(value))
        if re.search(pattern, text, re.MULTILINE) is None:
            raise PrepareError("CPython header ABI version does not match {}".format(version))
    config = result / "include" / "pyconfig.h"
    if config.is_file() and re.search(
        r"^\s*#\s*define\s+Py_GIL_DISABLED\b",
        config.read_text(encoding="ascii", errors="replace"), re.MULTILINE
    ):
        raise PrepareError("Free-threaded CPython headers do not match the GIL-enabled pin")
    architectures_required = {"arm64"} if target.endswith("arm64") else {"x86_64"}
    if target == "macos-universal":
        architectures_required = {"arm64", "x86_64"}
    checked = 0
    for tree in (result / "runtime", result / "link"):
        for path in tree.rglob("*"):
            if path.suffix.lower() not in (".so", ".dylib", ".dll", ".pyd") or not path.is_file():
                continue
            architectures = binary_architectures(path)
            if not architectures:
                raise PrepareError("Unrecognized native input: {}".format(path))
            checked += 1
            if not architectures_required.issubset(architectures):
                raise PrepareError("Native input has the wrong architecture: {} ({})".format(path, sorted(architectures)))
    if checked == 0:
        raise PrepareError("No native CPython runtime or extension binaries were recognized")


def verify_output(output, target, lock):
    manifest_path = output / "manifest.json"
    if not manifest_path.is_file():
        raise PrepareError("Prepared target is missing manifest.json: {}".format(output))
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("target") != target or manifest.get("python_version") != lock["python_version"]:
        raise PrepareError("Prepared target manifest does not match requested target or Python version")
    if manifest.get("lock_sha256") != json_sha256(lock) or manifest.get("generator_sha256") != sha256(Path(__file__)):
        raise PrepareError("Prepared target is stale; rerun tools/python/prepare_python.py --target {}".format(target))
    for relative in manifest.get("required_output", []):
        if not within(output, relative).exists():
            raise PrepareError("Prepared target is missing required output: {}".format(relative))
    if manifest.get("files") != file_inventory(output):
        raise PrepareError("Prepared file hashes do not match; rerun tools/python/prepare_python.py --target {}".format(target))
    validate_link(output, target)
    validate_prepared(output, target, lock["python_version"])
    pri = output / "python.pri"
    if not pri.is_file() or "LC_PYTHON_INCLUDE" not in pri.read_text(encoding="utf-8"):
        raise PrepareError("Prepared target is missing a valid python.pri")
    return manifest


def prepare_target(target, lock, offline):
    try:
        spec = lock["targets"][target]
    except KeyError:
        raise PrepareError("Unsupported target: {}".format(target))
    parent = OUTPUT
    parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="python-prepare-", dir=str(parent)) as temporary:
        stage = Path(temporary)
        extracted = stage / "sources"
        extracted.mkdir()
        for item in spec["inputs"]:
            archive = obtain(item, offline)
            source_root = extracted / item["name"]
            extract(archive, item["archive"], source_root)
            require(source_root, item["required"])
        pybind = obtain(lock["pybind11"], offline)
        pybind_root = extracted / "pybind11"
        extract(pybind, lock["pybind11"]["archive"], pybind_root)
        require(pybind_root, lock["pybind11"]["required"])

        result = stage / "result"
        result.mkdir()
        layout = spec["layout"]
        if "root" in layout:
            runtime_base = within(extracted / "runtime", layout["root"])
            copy_contents(within(runtime_base, layout["include"]), result / "include")
            copy_tree(within(runtime_base, layout["runtime"]), result / "runtime")
            link_source = within(runtime_base, layout["link"])
            (result / "link").mkdir()
            shutil.copy2(str(link_source), str(result / "link" / link_source.name))
        else:
            runtime_base = extracted / "runtime"
            copy_tree(within(extracted / "development", layout["include"]), result / "include")
            copy_tree(runtime_base, result / "runtime")
            (result / "link").mkdir()
            link_source = within(extracted / "development", layout["link"])
            shutil.copy2(str(link_source), str(result / "link" / link_source.name))
        copy_tree(within(pybind_root, lock["pybind11"]["include_root"] + "/pybind11"), result / "include" / "pybind11")
        (result / "licenses").mkdir()
        for index, license_path in enumerate(spec["license_paths"]):
            input_name, separator, relative = license_path.partition("/")
            if not separator or input_name not in {item["name"] for item in spec["inputs"]}:
                raise PrepareError("Invalid pinned license path: {}".format(license_path))
            source = within(extracted / input_name, relative)
            if not source.is_file():
                raise PrepareError("Missing pinned license path: {}".format(license_path))
            shutil.copy2(str(source), str(result / "licenses" / "{}-{}".format(index + 1, source.name)))
        bind_license = within(pybind_root, lock["pybind11"]["license_path"])
        shutil.copy2(str(bind_license), str(result / "licenses" / "pybind11-LICENSE"))
        required_output = ["include/Python.h", "include/pybind11/embed.h", "licenses/pybind11-LICENSE"]
        if not any((result / "link").iterdir()):
            raise PrepareError("No link library was prepared")
        if not any((result / "runtime").rglob("*")):
            raise PrepareError("No runtime files were prepared")
        manifest = {
            "schema": 1,
            "target": target,
            "architecture": spec["architecture"],
            "python_version": lock["python_version"],
            "python_abi": "cp313",
            "gil_enabled": lock["gil_enabled"],
            "python_build_id": spec["build_id"],
            "pybind11_version": lock["pybind11"]["version"],
            "lock_sha256": json_sha256(lock),
            "generator_sha256": sha256(Path(__file__)),
            "inputs": [{"url": item["url"], "sha256": item["sha256"]} for item in spec["inputs"]] + [
                {"url": lock["pybind11"]["url"], "sha256": lock["pybind11"]["sha256"]}],
            "required_output": required_output + ["link", "runtime"],
        }
        if target.startswith("windows"):
            required_output.extend(["runtime/python313.dll", "runtime/python313.zip"])
        elif target.startswith("linux"):
            required_output.extend(["runtime/libpython3.13.so", "runtime/python3.13/encodings/__init__.py"])
        else:
            required_output.extend(["runtime/libpython3.13.dylib", "runtime/python3.13/encodings/__init__.py"])
        manifest["required_output"] = required_output
        (result / "python.pri").write_text(
            "# Generated by tools/python/prepare_python.py; do not edit.\n"
            "LC_PYTHON_ROOT = $$clean_path($$LC_PYTHON_PROJECT_ROOT/build/python/{target})\n"
            "LC_PYTHON_INCLUDE = $$LC_PYTHON_ROOT/include\n"
            "LC_PYTHON_LINK = $$files($$LC_PYTHON_ROOT/link/*)\n"
            "LC_PYTHON_RUNTIME = $$LC_PYTHON_ROOT/runtime\n"
            "LC_PYTHON_LICENSES = $$LC_PYTHON_ROOT/licenses\n"
            "INCLUDEPATH += $$LC_PYTHON_INCLUDE\n"
            "LIBS += $$LC_PYTHON_LINK\n"
            "contains(CONFIG, python_package) {{\n"
            "    unix:macx:!contains(QMAKE_RPATHDIR, @executable_path/../Frameworks):"
            "QMAKE_RPATHDIR += @executable_path/../Frameworks\n"
            "    unix:!macx:QMAKE_RPATHDIR += ../lib ../lib/leocad/python\n"
            "}} else {{\n"
            "    unix:QMAKE_RPATHDIR += $$LC_PYTHON_RUNTIME\n"
            "}}\n".format(target=target), encoding="utf-8")
        manifest["files"] = file_inventory(result)
        (result / "manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")
        verify_output(result, target, lock)
        final = OUTPUT / target
        backup = OUTPUT / (target + ".old")
        if backup.exists():
            shutil.rmtree(str(backup))
        if final.exists():
            os.replace(str(final), str(backup))
        try:
            os.replace(str(result), str(final))
        except OSError:
            if backup.exists() and not final.exists():
                os.replace(str(backup), str(final))
            raise
        if backup.exists():
            shutil.rmtree(str(backup))
    verify_output(OUTPUT / target, target, lock)
    print("Prepared {} at {}".format(target, OUTPUT / target))


def make_universal_binary(arm, intel, destination):
    """Combine the two pinned Mach-O slices with the macOS linker tool."""
    if "arm64" not in binary_architectures(arm) or "x86_64" not in binary_architectures(intel):
        raise PrepareError("Missing architecture in universal input: {}".format(destination))
    temporary = destination.with_name(destination.name + ".lipo")
    try:
        subprocess.run(
            ["lipo", "-create", str(arm), str(intel), "-output", str(temporary)],
            check=True, capture_output=True
        )
        shutil.copymode(str(arm), str(temporary))
        os.replace(str(temporary), str(destination))
    except (OSError, subprocess.CalledProcessError) as error:
        raise PrepareError("Could not combine {} with lipo: {}".format(destination, error))
    finally:
        if temporary.exists():
            temporary.unlink()


def prepare_universal(lock, offline):
    if platform.system() != "Darwin":
        raise PrepareError("Universal macOS preparation requires macOS and lipo")
    for target in ("macos-arm64", "macos-x86_64"):
        try:
            verify_output(OUTPUT / target, target, lock)
        except (PrepareError, OSError, ValueError):
            prepare_target(target, lock, offline)

    arm = OUTPUT / "macos-arm64"
    intel = OUTPUT / "macos-x86_64"
    with tempfile.TemporaryDirectory(prefix="python-universal-", dir=str(OUTPUT)) as temporary:
        result = Path(temporary) / "result"
        shutil.copytree(str(arm), str(result), symlinks=True)
        (result / "manifest.json").unlink()

        arm_include = arm / "include"
        intel_include = intel / "include"
        for path in arm_include.rglob("*"):
            if not path.is_file() or path.is_symlink():
                continue
            relative = path.relative_to(arm_include)
            other = intel_include / relative
            if not other.is_file():
                raise PrepareError("Universal header is missing: {}".format(relative))
            if sha256(path) == sha256(other):
                continue
            if path.suffix != ".h":
                raise PrepareError("Universal include inputs differ: {}".format(relative))
            destination = result / "include" / relative
            arm_header = destination.with_name(destination.stem + "-arm64.h")
            intel_header = destination.with_name(destination.stem + "-x86_64.h")
            shutil.copy2(str(path), str(arm_header))
            shutil.copy2(str(other), str(intel_header))
            destination.write_text(
                '#if defined(__arm64__) || defined(__aarch64__)\n'
                '#include "{}"\n#elif defined(__x86_64__)\n'
                '#include "{}"\n#else\n#error Unsupported macOS architecture\n#endif\n'.format(
                    arm_header.name, intel_header.name
                ), encoding="utf-8"
            )

        def native_inputs(root):
            return {
                path.relative_to(root)
                for tree in ("runtime", "link")
                for path in (root / tree).rglob("*")
                if path.is_file() and not path.is_symlink() and path.suffix in (".dylib", ".so")
            }

        arm_native = native_inputs(arm)
        intel_native = native_inputs(intel)
        if arm_native != intel_native:
            raise PrepareError("Universal native inputs differ: {}".format(
                sorted(str(path) for path in arm_native ^ intel_native)
            ))
        for relative in sorted(arm_native):
            make_universal_binary(arm / relative, intel / relative, result / relative)

        # Both builds use the same sysconfig module name with different values.
        config = result / "runtime/python3.13/_sysconfigdata__darwin_darwin.py"
        intel_config = intel / "runtime/python3.13/_sysconfigdata__darwin_darwin.py"
        if not config.is_file() or not intel_config.is_file():
            raise PrepareError("Universal macOS sysconfig data is missing")
        if sha256(config) != sha256(intel_config):
            shutil.copy2(str(config), str(config.with_name(config.stem + "_arm64.py")))
            shutil.copy2(str(intel_config), str(config.with_name(config.stem + "_x86_64.py")))
            config.write_text(
                'import os\n'
                '_machine = os.uname().machine\n'
                'if _machine == "arm64":\n'
                '    from _sysconfigdata__darwin_darwin_arm64 import *\n'
                'elif _machine == "x86_64":\n'
                '    from _sysconfigdata__darwin_darwin_x86_64 import *\n'
                'else:\n'
                '    raise RuntimeError("Unsupported macOS architecture")\n',
                encoding="utf-8"
            )

        pri = result / "python.pri"
        pri.write_text(pri.read_text(encoding="utf-8").replace("macos-arm64", "macos-universal"),
                       encoding="utf-8")
        manifest = json.loads((arm / "manifest.json").read_text(encoding="utf-8"))
        manifest["target"] = "macos-universal"
        manifest["architecture"] = "universal"
        manifest["python_build_id"] = " / ".join(
            lock["targets"][target]["build_id"] for target in ("macos-arm64", "macos-x86_64")
        )
        manifest["inputs"] = [
            {"url": item["url"], "sha256": item["sha256"]}
            for target in ("macos-arm64", "macos-x86_64")
            for item in lock["targets"][target]["inputs"]
        ] + [{"url": lock["pybind11"]["url"], "sha256": lock["pybind11"]["sha256"]}]
        manifest["files"] = file_inventory(result)
        (result / "manifest.json").write_text(
            json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8"
        )
        verify_output(result, "macos-universal", lock)
        final = OUTPUT / "macos-universal"
        backup = OUTPUT / "macos-universal.old"
        if backup.exists():
            shutil.rmtree(str(backup))
        if final.exists():
            os.replace(str(final), str(backup))
        try:
            os.replace(str(result), str(final))
        except OSError:
            if backup.exists() and not final.exists():
                os.replace(str(backup), str(final))
            raise
        if backup.exists():
            shutil.rmtree(str(backup))
    print("Prepared macos-universal at {}".format(final))


def main():
    global CACHE
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", choices=("windows-x86_64", "linux-x86_64", "macos-x86_64", "macos-arm64", "macos-universal"))
    parser.add_argument("--offline", action="store_true", help="use only digest-named files already in build/python-cache")
    parser.add_argument("--verify-only", action="store_true", help="verify prepared target without downloading or extracting")
    args = parser.parse_args()
    target = args.target or target_for_host()
    if os.environ.get("APPVEYOR"):
        CACHE /= target
    try:
        lock = json.loads(SOURCES.read_text(encoding="utf-8"))
        if args.verify_only:
            verify_output(OUTPUT / target, target, lock)
            print("Verified {}".format(OUTPUT / target))
        elif target == "macos-universal":
            prepare_universal(lock, args.offline)
        else:
            prepare_target(target, lock, args.offline)
    except (OSError, ValueError, KeyError, zipfile.BadZipFile, tarfile.TarError, PrepareError) as error:
        parser.exit(1, "Could not prepare Python: {}\n".format(error))


if __name__ == "__main__":
    main()
