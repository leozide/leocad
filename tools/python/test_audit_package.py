"""Exercise dependency policy without the other platforms' toolchains."""

import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import audit_package as audit


class PackageAuditTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()

    def test_zip_rejects_modified_or_extra_members(self):
        reference = self.root / "reference.zip"
        actual = self.root / "actual.zip"
        with zipfile.ZipFile(reference, "w") as archive:
            archive.writestr("codeop.py", "original")
        for name in ("codeop.py", "site-packages/pip.py"):
            with zipfile.ZipFile(actual, "w") as archive:
                archive.writestr(name, "changed")
            with self.assertRaises(ValueError):
                audit.check_zip(reference, actual)

    def test_linux_resolution(self):
        path = self.root / "usr/bin/leocad"
        info = "(RUNPATH) [$ORIGIN/../lib]\n(NEEDED) [libpython.so]"
        library = self.root / "usr/lib/libpython.so"
        # ldd can expand $ORIGIN without collapsing the parent directory.
        origin_path = path.parent / "../lib/libpython.so"
        for resolved in (library, origin_path, "/usr/lib/libpython.so", "not found"):
            linked = f"libpython.so => {resolved} (0x123)"
            with patch.object(audit, "output", side_effect=[info, linked]):
                if resolved in (library, origin_path):
                    self.assertEqual(list(audit.linux_dependencies(self.root, path)), [library])
                else:
                    with self.assertRaises(ValueError):
                        list(audit.linux_dependencies(self.root, path))
        with patch.object(audit, "output", return_value="(RPATH) [/build/lib]"):
            with self.assertRaises(ValueError):
                list(audit.linux_dependencies(self.root, path))

    def test_mac_checks_both_slices(self):
        good = "module:\n\t/usr/lib/libSystem.B.dylib"
        bad = "module:\n\t@rpath/missing.dylib"
        with patch.object(audit, "output", side_effect=["", good, "", bad]):
            with self.assertRaisesRegex(ValueError, "x86_64"):
                list(audit.mac_dependencies(self.root, self.root / "module.so"))

    def test_windows_rejects_host_python(self):
        system = self.root / "System32"
        system.mkdir()
        (system / "python313.dll").touch()
        imports = "    api-ms-win-core.dll\n    python313.dll\n"
        with patch.dict(os.environ, SystemRoot=str(self.root)):
            with patch.object(audit, "output", return_value=imports):
                with self.assertRaisesRegex(ValueError, "python313.dll"):
                    list(audit.windows_dependencies(self.root, self.root / "_ssl.pyd"))
