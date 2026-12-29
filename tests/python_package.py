"""Run LeoCAD -script tests/python_package.py -- /absolute/path/to/result.json."""

import leocad


def check_package():
    import codeop
    import encodings
    import json
    from pathlib import Path
    import sqlite3
    import ssl
    import sys
    import zlib

    assert __name__ == "__main__" and __file__ == sys.argv[0]
    assert leocad.get_current_file() is not None
    assert sys.version_info[:3] == (3, 13, 17)
    assert sys.flags.isolated and sys.flags.ignore_environment
    assert sys.flags.no_site and sys.flags.no_user_site and "site" not in sys.modules

    binary = Path(sys.executable).resolve().parent
    if sys.platform == "win32":
        import _ssl as native
        home = binary
        archive = home / "python313.zip"
        extensions = home
        paths = [archive, home / "DLLs", home]
    else:
        import _dbm as native
        if sys.platform == "darwin":
            home = binary.parent / "Resources/python"
        else:
            home = binary.parent / "lib"
            if (home / "leocad/python/python3.13.zip").exists():
                home /= "leocad/python"
        archive = home / "python3.13.zip"
        extensions = home / "python3.13/lib-dynload"
        paths = [archive, extensions]

    assert Path(sys.prefix).resolve() == home, sys.prefix
    assert [Path(p).resolve() for p in sys.path] == paths, sys.path
    assert leocad.__spec__.origin == "built-in"
    assert Path(native.__file__).resolve().parent == extensions
    for module in (encodings, codeop, json, ssl, sqlite3):
        assert archive in Path(module.__file__).resolve().parents, module
    assert ssl.OPENSSL_VERSION
    assert zlib.decompress(zlib.compress(b"ok")) == b"ok"
    db = sqlite3.connect(":memory:")
    assert db.execute("select 42").fetchone() == (42,)
    db.close()
    for name, module in list(sys.modules.items()):
        origin = getattr(getattr(module, "__spec__", None), "origin", None)
        if origin not in (None, "built-in", "frozen"):
            path = Path(origin).resolve()
            assert archive in path.parents or path.parent == extensions, (name, path)


def main():
    import sys

    try:
        check_package()
    except Exception as error:
        try:
            import json
            import traceback
            report = json.dumps({"python_smoke": False, "error": traceback.format_exc()})
        except ImportError:
            print(repr(error))
            report = '{"python_smoke":false}'
    else:
        report = '{"python_smoke":true}'

    print(report)
    if len(sys.argv) > 1:
        with open(sys.argv[1], "w", encoding="utf-8") as output:
            output.write(report)


if __name__ == "__main__":
    try:
        main()
    finally:
        leocad.exit()
