"""Fixture tests for the shared desktop runtime layout."""

import json
from pathlib import Path
import shutil
import tempfile
import unittest
import zipfile
from unittest import mock

import stage_python as stage_runtime


class StageRuntimeTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)
        self.old_output = stage_runtime.prepare_python.OUTPUT
        stage_runtime.prepare_python.OUTPUT = self.root / "build" / "python"
        self.prepared = self.root / "prepared"
        self.runtime = self.prepared / "runtime"
        self.licenses = self.prepared / "licenses"
        self.runtime.mkdir(parents=True)
        self.licenses.mkdir()
        (self.licenses / "python-license.txt").write_text("license", encoding="utf-8")
        (self.root / "lock.json").write_text("{}", encoding="utf-8")

    def tearDown(self):
        stage_runtime.prepare_python.OUTPUT = self.old_output
        self.temporary.cleanup()

    def run_stage(self, target, destination):
        target_root = stage_runtime.prepare_python.OUTPUT / target
        if target_root.exists():
            shutil.rmtree(str(target_root))
        shutil.copytree(str(self.runtime), str(target_root / "runtime"), symlinks=True)
        shutil.copytree(
            str(self.licenses), str(target_root / "licenses"), symlinks=True
        )
        with mock.patch.object(
            stage_runtime.prepare_python, "SOURCES", self.root / "lock.json"
        ):
            with mock.patch.object(stage_runtime.prepare_python, "verify_output"):
                return stage_runtime.stage(target, destination)

    def make_stdlib(self):
        stdlib = self.runtime / "python3.13"
        (stdlib / "encodings").mkdir(parents=True)
        (stdlib / "encodings" / "__init__.py").write_text("", encoding="utf-8")
        (stdlib / "codeop.py").write_text("", encoding="utf-8")
        (stdlib / "turtle.py").touch()
        (stdlib / "config-3.13-darwin").mkdir()
        (stdlib / "config-3.13-darwin" / "python.o").touch()
        (stdlib / "tkinter").mkdir()
        (stdlib / "tkinter" / "__init__.py").write_text("", encoding="utf-8")
        (stdlib / "site-packages" / "pip").mkdir(parents=True)
        pip_init = stdlib / "site-packages" / "pip" / "__init__.py"
        pip_init.write_text("", encoding="utf-8")
        extensions = stdlib / "lib-dynload"
        extensions.mkdir()
        dbm_extension = extensions / "_dbm.cpython-313-darwin.so"
        dbm_extension.write_text("native", encoding="utf-8")
        tkinter_extension = extensions / "_tkinter.cpython-313-darwin.so"
        tkinter_extension.write_text("optional", encoding="utf-8")
        (self.runtime / "libtcl9.0.dylib").write_text("optional", encoding="utf-8")
        return dbm_extension, tkinter_extension

    def assert_minimal_zip(self, path):
        with zipfile.ZipFile(str(path)) as archive:
            names = set(archive.namelist())
        self.assertIn("encodings/__init__.py", names)
        self.assertIn("codeop.py", names)
        self.assertNotIn("config-3.13-darwin/python.o", names)
        self.assertTrue(names.isdisjoint({"turtle.py", "turtle.pyc"}))
        self.assertFalse(any("tkinter" in name.lower() for name in names))
        self.assertFalse(any("site-packages" in name.lower() for name in names))
        self.assertFalse(
            any(name.endswith((".so", ".pyd")) for name in names)
        )

    def test_standalone_examples_match_sources(self):
        sources = stage_runtime.prepare_python.ROOT / "docs/python"
        for target, relative in (
            ("windows-x86_64", "examples/python"),
            ("linux-x86_64", "usr/share/leocad/examples/python"),
            ("macos-universal", "Resources/examples/python"),
        ):
            with self.subTest(target=target):
                if target.startswith("windows"):
                    with zipfile.ZipFile(self.runtime / "python313.zip", "w") as archive:
                        archive.writestr("codeop.pyc", "bytecode")
                destination = self.root / target
                self.run_stage(target, destination)
                for script in [sources / "leocad.pyi", *sources.glob("*.py")]:
                    installed = destination / relative / script.name
                    self.assertEqual(installed.read_bytes(), script.read_bytes())

    def test_windows_runtime_is_staged_beside_application(self):
        library = self.runtime / "python313.dll"
        library.write_text("dll", encoding="utf-8")
        (self.runtime / "python313._pth").touch()
        (self.runtime / "python.exe").touch()
        (self.runtime / "python313.lib").touch()
        (self.runtime / "_testcapi.pyd").touch()
        (self.runtime / "DLLs").mkdir()
        old_extension = self.runtime / "DLLs" / "obsolete.pyd"
        old_extension.write_text("obsolete", encoding="utf-8")
        with zipfile.ZipFile(str(self.runtime / "python313.zip"), "w") as archive:
            archive.writestr("encodings/__init__.py", "")
            archive.writestr("codeop.py", "")
            archive.writestr("tkinter/__init__.py", "")
            archive.writestr("turtle.pyc", "")
            archive.writestr("_tkinter.pyd", "native")
        destination = self.root / "appdir"
        self.run_stage("windows-x86_64", destination)
        self.assertTrue((destination / "python313.dll").is_file())
        self.assert_minimal_zip(destination / "python313.zip")
        self.assertFalse((destination / "python313._pth").exists())
        self.assertFalse((destination / "python.exe").exists())
        self.assertFalse((destination / "python313.lib").exists())
        self.assertFalse((destination / "_testcapi.pyd").exists())
        self.assertTrue((destination / "licenses/python/python-license.txt").is_file())

        saved_file = destination / "DLLs" / "app.dll"
        saved_file.write_text("app", encoding="utf-8")
        library.write_text("updated", encoding="utf-8")
        old_extension.unlink()
        files = self.run_stage("windows-x86_64", destination)
        inventory = self.root / "python-files.nsh"
        stage_runtime.write_nsis_inventory(inventory, files)
        lines = inventory.read_text(encoding="ascii").splitlines()
        self.assertEqual(len(lines), len(files))
        self.assertIn(r'WriteRegStr HKLM "${PYTHON_KEY}" "examples\python\leocad.pyi" ""', lines)
        self.assertFalse(any("app.dll" in line or "obsolete.pyd" in line for line in lines))
        self.assertEqual((destination / library.name).read_text(encoding="utf-8"), "updated")
        self.assertFalse((destination / "DLLs" / old_extension.name).exists())
        self.assertEqual(saved_file.read_text(encoding="utf-8"), "app")

    def test_nsis_inventory_rejects_unsafe_names(self):
        for name in ("*.dll", "../other.dll", "$INSTDIR.dll", 'bad".dll'):
            with self.assertRaises(ValueError):
                stage_runtime.write_nsis_inventory(self.root / "python-files.nsh", {Path(name)})

    def test_linux_runtime_is_staged_under_usr_lib(self):
        (self.runtime / "libpython3.13.so").write_text("so", encoding="utf-8")
        dbm_extension, tkinter_extension = self.make_stdlib()
        destination = self.root / "AppDir"
        self.run_stage("linux-x86_64", destination)
        self.assertTrue((destination / "usr/lib/libpython3.13.so").is_file())
        self.assert_minimal_zip(destination / "usr/lib/python3.13.zip")
        extension_dir = destination / "usr/lib/python3.13/lib-dynload"
        self.assertTrue((extension_dir / dbm_extension.name).is_file())
        self.assertFalse((extension_dir / tkinter_extension.name).exists())
        self.assertFalse((destination / "usr/lib/libtcl9.0.dylib").exists())
        license_path = (
            destination / "usr/share/licenses/leocad/python/python-license.txt"
        )
        self.assertTrue(license_path.is_file())

        saved_file = destination / "usr/lib/leocad.so"
        saved_file.write_text("app", encoding="utf-8")
        dbm_extension.unlink()
        self.run_stage("linux-x86_64", destination)
        self.assertFalse((extension_dir / dbm_extension.name).exists())
        self.assertEqual(saved_file.read_text(encoding="utf-8"), "app")
        self.assert_minimal_zip(destination / "usr/lib/python3.13.zip")

    def test_macos_runtime_uses_frameworks_and_resources(self):
        (self.runtime / "libpython3.13.dylib").write_text("dylib", encoding="utf-8")
        dbm_extension, tkinter_extension = self.make_stdlib()
        destination = self.root / "LeoCAD.app/Contents"
        self.run_stage("macos-arm64", destination)
        self.assertTrue((destination / "Frameworks/libpython3.13.dylib").is_file())
        self.assert_minimal_zip(destination / "Resources/python/python3.13.zip")
        extension_dir = destination / "Resources/python/python3.13/lib-dynload"
        self.assertTrue((extension_dir / dbm_extension.name).is_file())
        self.assertFalse((extension_dir / tkinter_extension.name).exists())
        self.assertFalse((destination / "Resources/python/libtcl9.0.dylib").exists())
        license_path = destination / "Resources/licenses/python/python-license.txt"
        self.assertTrue(license_path.is_file())

        saved_file = destination / "Resources/licenses/python/app-license.txt"
        saved_file.write_text("app", encoding="utf-8")
        (self.licenses / "python-license.txt").unlink()
        dbm_extension.unlink()
        self.run_stage("macos-arm64", destination)
        self.assertFalse((extension_dir / dbm_extension.name).exists())
        self.assertFalse(license_path.exists())
        self.assertEqual(saved_file.read_text(encoding="utf-8"), "app")

    def test_restaging_does_not_follow_linked_directories(self):
        self.make_stdlib()
        destination = self.root / "AppDir"
        self.run_stage("linux-x86_64", destination)
        moved_directory = self.root / "other-library"
        library = destination / "usr/lib"
        library.rename(moved_directory)
        try:
            library.symlink_to(moved_directory, target_is_directory=True)
        except (NotImplementedError, OSError):
            self.skipTest("Directory symlinks are unavailable")

        with self.assertRaisesRegex(ValueError, "not a regular directory"):
            self.run_stage("linux-x86_64", destination)
        self.assert_minimal_zip(moved_directory / "python3.13.zip")

    def test_restaging_rejects_paths_outside_the_destination(self):
        self.make_stdlib()
        destination = self.root / "AppDir"
        destination.mkdir()
        saved_file = self.root / "app-file"
        saved_file.write_text("app", encoding="utf-8")
        manifest = destination / stage_runtime.STAGE_MANIFEST
        manifest.write_text(json.dumps(["../app-file"]), encoding="utf-8")

        with self.assertRaisesRegex(ValueError, "Invalid path in staging manifest"):
            self.run_stage("linux-x86_64", destination)
        self.assertEqual(saved_file.read_text(encoding="utf-8"), "app")


if __name__ == "__main__":
    unittest.main()
