"""Offline fixture tests for prepare_python.py."""

import io
import json
from pathlib import Path
import tarfile
import tempfile
import unittest
from unittest import mock
import zipfile

import prepare_python as prepare


def write_tar(path, files):
    with tarfile.open(str(path), "w:gz") as archive:
        for name, contents in files.items():
            data = contents if isinstance(contents, bytes) else contents.encode("utf-8")
            info = tarfile.TarInfo(name)
            info.size = len(data)
            archive.addfile(info, io.BytesIO(data))


class PreparePythonTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)
        self.old_cache = prepare.CACHE
        self.old_output = prepare.OUTPUT
        prepare.CACHE = self.root / "build" / "python-cache"
        prepare.OUTPUT = self.root / "build" / "python"
        self.inputs = self.root / "inputs"
        self.inputs.mkdir()
        runtime = self.inputs / "runtime.tar.gz"
        elf = bytearray(20)
        elf[:6] = b"\x7fELF\x02\x01"
        elf[16:18] = (3).to_bytes(2, "little")
        elf[18:20] = (62).to_bytes(2, "little")
        write_tar(runtime, {
            "python/install/include/python3.13/Python.h": "header",
            "python/install/include/python3.13/patchlevel.h": "#define PY_MAJOR_VERSION 3\n#define PY_MINOR_VERSION 13\n#define PY_MICRO_VERSION 17\n",
            "python/install/include/python3.13/pyconfig.h": "#define Py_ENABLE_SHARED 1\n",
            "python/install/lib/libpython3.13.so": bytes(elf),
            "python/install/lib/python3.13/encodings/__init__.py": "# fixture",
            "python/install/lib/python3.13/lib-dynload/_fixture.so": bytes(elf),
            "python/install/LICENSE": "PSF license",
        })
        bind = self.inputs / "pybind.tar.gz"
        write_tar(bind, {
            "pybind11-3.0.1/pybind11/include/pybind11/embed.h": "header",
            "pybind11-3.0.1/LICENSE": "BSD license",
        })
        self.lock = {
            "schema": 1,
            "python_version": "3.13.17",
            "gil_enabled": True,
            "pybind11": {
                "version": "3.0.1", "url": "fixture://pybind", "archive": "tar.gz",
                "sha256": prepare.sha256(bind),
                "required": ["pybind11-3.0.1/pybind11/include/pybind11/embed.h", "pybind11-3.0.1/LICENSE"],
                "include_root": "pybind11-3.0.1/pybind11/include",
                "license_path": "pybind11-3.0.1/LICENSE",
            },
            "targets": {"linux-x86_64": {
                "architecture": "x86_64", "build_id": "fixture",
                "inputs": [{"name": "runtime", "url": "fixture://runtime", "archive": "tar.gz",
                            "sha256": prepare.sha256(runtime),
                            "required": ["python/install/include/python3.13/Python.h",
                                         "python/install/lib/libpython3.13.so",
                                         "python/install/lib/python3.13/encodings/__init__.py",
                                         "python/install/lib/python3.13/lib-dynload",
                                         "python/install/LICENSE"]}],
                "layout": {"root": "python/install", "include": "include/python3.13",
                           "link": "lib/libpython3.13.so", "runtime": "lib"},
                "license_paths": ["runtime/python/install/LICENSE"],
            }},
        }
        self.cache_files = {
            self.lock["pybind11"]["sha256"] + ".tar.gz": bind,
            self.lock["targets"]["linux-x86_64"]["inputs"][0]["sha256"] + ".tar.gz": runtime,
        }
        prepare.CACHE.mkdir(parents=True)
        for name, source in self.cache_files.items():
            (prepare.CACHE / name).write_bytes(source.read_bytes())

    def tearDown(self):
        prepare.CACHE = self.old_cache
        prepare.OUTPUT = self.old_output
        self.temporary.cleanup()

    def test_cold_and_warm_cache(self):
        for name in self.cache_files:
            (prepare.CACHE / name).unlink()

        class Response(io.BytesIO):
            def __enter__(self):
                return self

            def __exit__(self, *_args):
                self.close()

        payloads = {"fixture://pybind": (self.inputs / "pybind.tar.gz").read_bytes(),
                    "fixture://runtime": (self.inputs / "runtime.tar.gz").read_bytes()}
        def open_fixture(request, timeout):
            del timeout
            return Response(payloads[request.full_url])

        with mock.patch.object(prepare.urllib.request, "urlopen", side_effect=open_fixture) as download:
            prepare.prepare_target("linux-x86_64", self.lock, False)
            self.assertEqual(download.call_count, 2)
        first = (prepare.OUTPUT / "linux-x86_64" / "manifest.json").read_bytes()
        with mock.patch.object(prepare.urllib.request, "urlopen", side_effect=AssertionError("warm cache downloaded")):
            prepare.prepare_target("linux-x86_64", self.lock, True)
        self.assertEqual(first, (prepare.OUTPUT / "linux-x86_64" / "manifest.json").read_bytes())
        prepare.verify_output(prepare.OUTPUT / "linux-x86_64", "linux-x86_64", self.lock)

    def test_generated_qmake_inputs_have_packaged_rpaths(self):
        prepare.prepare_target("linux-x86_64", self.lock, True)
        pri_path = prepare.OUTPUT / "linux-x86_64" / "python.pri"
        pri = pri_path.read_text(encoding="utf-8")
        self.assertIn("contains(CONFIG, python_package)", pri)
        self.assertIn("unix:!macx:QMAKE_RPATHDIR += ../lib ../lib/leocad/python", pri)
        self.assertIn("unix:QMAKE_RPATHDIR += $$LC_PYTHON_RUNTIME", pri)

    def test_prepared_files_and_link_are_verified(self):
        prepare.prepare_target("linux-x86_64", self.lock, True)
        output = prepare.OUTPUT / "linux-x86_64"
        link = output / "link" / "libpython3.13.so"
        original = link.read_bytes()
        link.write_bytes(b"not a library")
        with self.assertRaisesRegex(prepare.PrepareError, "hashes do not match"):
            prepare.verify_output(output, "linux-x86_64", self.lock)

        # Even a matching inventory must not make an invalid link input valid.
        manifest_path = output / "manifest.json"
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        manifest["files"] = prepare.file_inventory(output)
        manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
        with self.assertRaisesRegex(prepare.PrepareError, "invalid CPython link library"):
            prepare.verify_output(output, "linux-x86_64", self.lock)
        link.write_bytes(original)

    def test_modified_header_and_qmake_inputs_are_rejected(self):
        prepare.prepare_target("linux-x86_64", self.lock, True)
        output = prepare.OUTPUT / "linux-x86_64"
        for relative in ("include/Python.h", "python.pri"):
            path = output / relative
            original = path.read_bytes()
            path.write_bytes(original + b"changed")
            with self.assertRaisesRegex(prepare.PrepareError, "hashes do not match"):
                prepare.verify_output(output, "linux-x86_64", self.lock)
            path.write_bytes(original)

    def test_universal_rejects_thin_extension(self):
        root = self.root / "universal"
        (root / "include").mkdir(parents=True)
        (root / "include/patchlevel.h").write_text(
            "#define PY_MAJOR_VERSION 3\n#define PY_MINOR_VERSION 13\n#define PY_MICRO_VERSION 17\n",
            encoding="ascii"
        )
        (root / "runtime").mkdir()
        # A thin arm64 Mach-O extension cannot satisfy a universal build.
        extension = bytearray(32)
        extension[:4] = b"\xcf\xfa\xed\xfe"
        extension[4:8] = (0x0100000C).to_bytes(4, "little")
        (root / "runtime" / "_extension.so").write_bytes(extension)
        with self.assertRaisesRegex(prepare.PrepareError, "wrong architecture"):
            prepare.validate_prepared(root, "macos-universal", "3.13.17")

    def test_windows_license_paths_and_import_library(self):
        runtime = self.inputs / "windows-runtime.zip"
        pe = bytearray(128)
        pe[:2] = b"MZ"
        pe[60:64] = (64).to_bytes(4, "little")
        pe[64:70] = b"PE\0\0" + (0x8664).to_bytes(2, "little")
        with zipfile.ZipFile(str(runtime), "w") as archive:
            archive.writestr("python313.dll", pe)
            archive.writestr("python313.zip", b"zip")
            archive.writestr("LICENSE.txt", "runtime license")

        member = b"\0\0\xff\xff\0\0" + (0x8664).to_bytes(2, "little") + b"python313.dll\0"
        header = (
            b"import.obj/".ljust(16) + b"0".ljust(12) + b"0".ljust(6) +
            b"0".ljust(6) + b"0".ljust(8) + str(len(member)).encode().ljust(10) + b"\x60\n"
        )
        library = b"!<arch>\n" + header + member
        if len(member) % 2:
            library += b"\n"
        development = self.inputs / "windows-development.zip"
        with zipfile.ZipFile(str(development), "w") as archive:
            archive.writestr("tools/include/Python.h", "header")
            archive.writestr("tools/include/patchlevel.h",
                             "#define PY_MAJOR_VERSION 3\n#define PY_MINOR_VERSION 13\n#define PY_MICRO_VERSION 17\n")
            archive.writestr("tools/include/pyconfig.h", "/* #define Py_GIL_DISABLED 1 */")
            archive.writestr("tools/libs/python313.lib", library)
            archive.writestr("tools/LICENSE.txt", "development license")

        inputs = []
        for name, path in (("runtime", runtime), ("development", development)):
            digest = prepare.sha256(path)
            (prepare.CACHE / (digest + ".zip")).write_bytes(path.read_bytes())
            inputs.append({"name": name, "url": "fixture://" + name, "archive": "zip",
                           "sha256": digest, "required": []})
        self.lock["targets"]["windows-x86_64"] = {
            "architecture": "x86_64", "build_id": "fixture", "inputs": inputs,
            "layout": {"include": "tools/include", "link": "tools/libs/python313.lib",
                       "runtime": "runtime"},
            "license_paths": ["runtime/LICENSE.txt", "development/tools/LICENSE.txt"],
        }
        prepare.prepare_target("windows-x86_64", self.lock, True)
        output = prepare.OUTPUT / "windows-x86_64"
        self.assertEqual((output / "licenses/2-LICENSE.txt").read_text(), "development license")
        self.assertEqual(prepare.import_library_architectures(output / "link/python313.lib"), {"x86_64"})
        prepare.verify_output(output, "windows-x86_64", self.lock)

    def test_offline_cache_miss(self):
        (prepare.CACHE / next(iter(self.cache_files))).unlink()
        with self.assertRaisesRegex(prepare.PrepareError, "Offline cache miss"):
            prepare.obtain(self.lock["pybind11"], True)

    def test_corrupt_cache_is_rejected_offline(self):
        path = prepare.CACHE / next(iter(self.cache_files))
        path.write_bytes(b"corrupt")
        with self.assertRaisesRegex(prepare.PrepareError, "Offline cache miss"):
            prepare.obtain(self.lock["pybind11"], True)

    def test_interrupted_extraction_does_not_replace_target(self):
        destination = self.root / "extract"
        malicious = self.root / "malicious.tar.gz"
        with tarfile.open(str(malicious), "w:gz") as archive:
            info = tarfile.TarInfo("../../outside")
            payload = b"bad"
            info.size = len(payload)
            archive.addfile(info, io.BytesIO(payload))
        existing = prepare.OUTPUT / "linux-x86_64"
        existing.mkdir(parents=True)
        marker = existing / "keep.txt"
        marker.write_text("prior output", encoding="utf-8")
        digest = prepare.sha256(malicious)
        cached = prepare.CACHE / (digest + ".tar.gz")
        cached.write_bytes(malicious.read_bytes())
        spec = self.lock["targets"]["linux-x86_64"]
        spec["inputs"][0]["sha256"] = digest
        with self.assertRaisesRegex(prepare.PrepareError, "Unsafe archive path"):
            prepare.prepare_target("linux-x86_64", self.lock, True)
        self.assertEqual(marker.read_text(encoding="utf-8"), "prior output")
        self.assertFalse((self.root.parent / "outside").exists())

    def test_missing_checksum_is_rejected(self):
        item = dict(self.lock["pybind11"], sha256="")
        with self.assertRaisesRegex(prepare.PrepareError, "Missing verified SHA-256 pin"):
            prepare.obtain(item, True)

    def test_wrong_target_is_rejected(self):
        with self.assertRaisesRegex(prepare.PrepareError, "Unsupported target"):
            prepare.prepare_target("windows-x86_64", self.lock, True)

    def test_chained_link_escape_is_rejected(self):
        archive_path = self.root / "chain.tar.gz"
        with tarfile.open(str(archive_path), "w:gz") as archive:
            for name, target in (("link", "up/../../outside"), ("up", "..")):
                link = tarfile.TarInfo("python/" + name)
                link.type = tarfile.SYMTYPE
                link.linkname = target
                archive.addfile(link)
        with self.assertRaisesRegex(prepare.PrepareError, "Escaping symbolic link"):
            prepare.extract(archive_path, "tar.gz", self.root / "links")

    def test_windows_drive_paths_are_rejected(self):
        for name in ("C:/outside", "python/C:outside"):
            with self.assertRaises(prepare.PrepareError):
                prepare.safe_name(name)

    def test_escaping_link_is_rejected(self):
        archive_path = self.root / "link.tar.gz"
        with tarfile.open(str(archive_path), "w:gz") as archive:
            link = tarfile.TarInfo("python/link")
            link.type = tarfile.SYMTYPE
            link.linkname = "../../outside"
            archive.addfile(link)
        with self.assertRaisesRegex(prepare.PrepareError, "Escaping symbolic link"):
            prepare.extract(archive_path, "tar.gz", self.root / "links")


if __name__ == "__main__":
    unittest.main()
