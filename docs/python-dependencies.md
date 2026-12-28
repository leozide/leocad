# Preparing Python build dependencies

Python support is opt-in with `CONFIG+=python`. No Python headers,
libraries, or downloads are required by qmake when Python is disabled. The
preparation and staging scripts use the host Python 3.7+ standard library
(including zlib). Older hosts such as Ubuntu 16.04 need a newer build-host
Python for staging. This requirement is separate from the bundled interpreter.

Desktop packages include the embedded interpreter and support
[file operations and undoable
scene edits](python-file-model.md). The built-in `leocad` module also provides
`__version__`, `API_VERSION`, `Error`, `DocumentError`, `InvalidHandleError` and `exit()`.
Open **View → Toolbars → Python Console**. Right-click the transcript or input
to choose **Run Python Script...**, **Clear Console Output**, or
**Reset Console Variables**. Scripts run with the privileges of the application.

To run a trusted script at startup, use `leocad -script file.py -- arg1 arg2`.
Arguments after `--` follow the script name in `sys.argv`. LeoCAD stays open
when the script finishes. Call `leocad.exit()` to request a normal close.

Only the application thread may create the runtime or execute code. The
process allows one interpreter lifetime. Use the named `Execute` overload
for fresh globals, or create a namespace and pass its ID to retain globals.
File execution compiles in `exec` mode. Each console namespace uses its own
`codeop.CommandCompiler` for expression display, incomplete input, and
`__future__` imports. Both execution modes use an empty standard input stream,
so `input()` raises `EOFError`. The runtime restores the original streams
and `sys.argv` after each run. While a window close is pending, further Python
close requests share the same save prompt. Cancel leaves the interpreter usable.

## Locked inputs

`tools/python/python-sources.json` is the lockfile. It records CPython 3.13.17
(the conventional GIL build), python-build-standalone build `20261021` for
Linux x86_64 and macOS x86_64/arm64, and pybind11 3.0.1. The pybind11 source
distribution is pinned from PyPI and supplies both headers and its BSD
license. The Linux asset is the GNU x86_64 build; its target baseline is
glibc 2.17. AppVeyor builds the AppImage on Ubuntu 20.04. The macOS
standalone assets are thin per-architecture builds. The CI configuration
builds a universal LeoCAD app from Qt 6.6, but the minimum macOS deployment
target is not explicitly set in the current checkout. Confirm the linked
Qt and CPython deployment versions with `otool -l` on native macOS CI before
claiming an application minimum. Both architectures remain locked.

Windows x64 combines the official Python 3.13.17 embeddable ZIP with the
matching `python` 3.13.17 NuGet development package. The NuGet SHA-256 was
computed after checking the downloaded package against the SHA-512 in its
[NuGet catalog entry](https://api.nuget.org/v3/catalog0/data/2026.10.21.16.02.39/python.3.13.17.json).
The official ZIP SHA-256 and CPython ZIP's upstream Sigstore/SPDX metadata
were checked. The remaining source archives are pinned from PyPI or the
python-build-standalone release asset listing.

| Target | CPython input | SHA-256 |
| --- | --- | --- |
| Linux x86_64 | CPython 3.13.17+20261021 GNU `install_only.tar.gz` | `cbda6f7767884fc456860b11fd184391a9320cae00a86c0f49a1c7ac6e236f7a` |
| macOS x86_64 | CPython 3.13.17+20261021 `install_only.tar.gz` | `b7d7c2dd63545cabe996191b6f20f0b652c7de123d9ca451dda7e5f1ebbcbbbc` |
| macOS arm64 | CPython 3.13.17+20261021 `install_only.tar.gz` | `9c985cbf327425873469896ce748c7134b6deca8edb81e93c589ad2fc5aff445` |
| Windows x64 | CPython 3.13.17 embedded ZIP | `9e35319bffedab8b36ad44d8f377cb4f1733bcec257a0b6d04d94f01486ddb38` |
| Windows x64 | CPython 3.13.17 NuGet | `dce409744b088f94c6e37ba41f8100c384c27e029e843237364c602d30d475e5` |

The pybind11 pin is version 3.0.1, sdist SHA-256
`9c0f40056a016da59bab516efb523089139fcc6f2ba7e4930854c61efb932051`.

## Prepare and verify

From the repository root, run one of:

```sh
python3 tools/python/prepare_python.py
python3 tools/python/prepare_python.py --target linux-x86_64
python3 tools/python/prepare_python.py --target macos-arm64
python3 tools/python/prepare_python.py --target macos-universal
python3 tools/python/prepare_python.py --target linux-x86_64 --verify-only
```

On Windows, `py -3 tools/python/prepare_python.py --target windows-x86_64` uses
the Python Launcher. `--offline` permits only digest-named archives already
in `build/python-cache/`; a missing or corrupt entry fails. Prepared files
are written to `build/python/<target>/`, which is ignored by Git. This
contains `include/`, `link/`, `runtime/`, `licenses/`, `manifest.json`, and
`python.pri`. qmake invokes the verifier and never downloads or extracts inputs.
The manifest records hashes for every prepared file and the targets of symlinks.
Verification also checks the link library's format and architecture and, on
Unix, compares it with the runtime library.

To prefill an offline cache, obtain each exact `url` listed in the lockfile,
verify its pinned SHA-256, and save it under `build/python-cache/<sha256>`
plus `.zip` or `.tar.gz`. Then use `--offline`. Do not cache a file based only
on its filename.

## Refreshing pins

Treat a version update as a deliberate lockfile change. Select one patch
release and compatible pybind11 version, confirm the required assets exist
for every target, and inspect each archive's layout and licenses. Prefer
upstream checksums or signed attestations. Record the immutable URL, exact
build ID, architecture, archive format, required paths, and license paths.
Update fixtures and this table, then prepare and verify each target on native
CI. For PBS targets, confirm the CPython shared library, extension modules,
glibc symbol floor or macOS deployment target, headers, and ABI. For Windows,
confirm the embedded DLL and NuGet headers/import library come from the same
patch release and ABI. Never use a moving URL, branch, placeholder digest, or
hash discovered while preparing the build.

## Optional qmake build and embedding smoke test

The application remains Python-free by default. To check an ordinary build
configuration and build it from a clean output directory:

```sh
mkdir -p build/no-python
qmake leocad.pro -o build/no-python/Makefile CONFIG-=python
make -C build/no-python
```

For a Python-enabled Linux build, prepare first, then configure and build:

```sh
python3 tools/python/prepare_python.py --target linux-x86_64
mkdir -p build/python-enabled
qmake leocad.pro -o build/python-enabled/Makefile CONFIG+=python
make -C build/python-enabled
```

qmake runs the preparer's `--verify-only` mode. It never downloads inputs. If
the output is missing or stale, qmake reports the exact preparation command.
For a relocatable release build, add `CONFIG+=python_package`; this omits
the developer build-tree fallback and uses bundle-relative library search
paths. Linux distribution packages should stage the Python runtime under
`/usr/lib/leocad/python`, while AppDir packages use `AppDir/usr/lib` as the
runtime root.
The private include `common/python/lc_pythonprivate.h` temporarily removes
Qt's `slots` macro while including CPython and pybind11. Keep it in `.cpp`
files only; do not include Python types from public Qt headers or the common
precompiled header.

Build and run the standalone embedding smoke test from the repository root:

```sh
mkdir -p build/python-embedding
qmake tests/python_embedding.pro -o build/python-embedding/Makefile CONFIG+=release
make -C build/python-embedding
python3 tools/python/stage_python.py --target linux-x86_64 --destination build/python-stage
build/python-embedding/leocad_python_embedding_test build/python-stage/usr/lib
```

It initializes CPython with isolated explicit paths, verifies that `encodings`
and `codeop` come from the staged ZIP, imports an available native extension,
then finalizes. It also checks the built-in
`leocad` metadata and exceptions, no-site isolated startup, ordered output
callbacks, filename-bearing tracebacks, stream and argv restoration,
namespace isolation, `exit()`/`quit()`/`sys.exit()`/`SystemExit` recovery,
queued `leocad.exit()`, nested and off-thread rejection, and shutdown before
and after initialization. The application owns the interpreter lazily;
`leocad.exit()` reaches its close-request slot only after execution unwinds,
then queues the normal main-window close path and its save/cancel handling.
The embedding test also supports an injected initialization failure. Run it
in a separate process to check that Python is finalized after the exception
has been released.

```sh
LC_PYTHON_TEST_FAIL_INIT=1 build/python-embedding/leocad_python_embedding_test build/python-stage/usr/lib
```

The smoke test expects a staged runtime. On macOS pass the
`Contents/Resources/python` directory, and on Windows pass the staged
application directory.

To run the GUI close integration test on a desktop with OpenGL, build the
application with the test entry point and pass the path to `library.bin`.

```sh
mkdir -p build/python-close
qmake leocad.pro -o build/python-close/Makefile CONFIG+=python CONFIG+=python_close_test
make -C build/python-close
build/python-close/build/release/leocad_python_close_test library.bin
```

The test exercises clean closure and the save, discard, and cancel choices
through the real window and checks that Python remains usable after cancel.
It uses a separate application name for its settings. On Windows, use the
corresponding release executable path.

To stage a runtime in the platform release layout for local development, use
`tools/python/stage_python.py`; its destination is an app
directory on Windows, an AppDir on Linux, and the bundle `Contents` directory
on macOS.

The staged runtime puts the pure-Python standard library in a ZIP on all
platforms, with native extensions and required shared libraries loose beside
it. It excludes pip, site-packages, ensurepip, tests, IDLE, tkinter, turtle
and Tcl/Tk. The prepared `build/python/<target>/runtime` remains the upstream
input layout for compiling and linking; staging creates the smaller
application runtime layout.

```sh
python3 tools/python/stage_python.py --target linux-x86_64 \
  --destination build/python-stage/AppDir
```

Rerun staging at the same destination to refresh Python. The helper records
the files it stages in `.leocad-python-stage.json` and uses that list to remove
obsolete Python files while preserving other application files. Keep the
manifest with the development staging directory so future runs can clean up
obsolete files. On Windows staging omits the standalone launchers and
`python313._pth` so LeoCAD controls the search path. On Unix only the explicit
development fallback accepts an unpacked standard library. Package builds
require the staged ZIP.

Run the offline fixture suites with
`python3 -m unittest discover -s tools/python`. They cover cache validation,
interrupted extraction, chained symbolic links, architecture checks and
platform staging filters and repeat runs.

Minimum host tools are build-host Python 3.7+ (standard library only), the same
Qt/qmake kit and compiler used for LeoCAD, and the platform linker. Windows
uses `py -3` and the MSVC toolchain. macOS requires Xcode command-line tools;
universal runtime assembly also requires `lipo`.

Universal preparation combines the two pinned macOS libraries and every
native extension using `lipo`. It selects the matching `pyconfig.h` and
sysconfig data at runtime or compile time. Prepare it with
`python3 tools/python/prepare_python.py --target macos-universal` and build
with `CONFIG+=python` and `QMAKE_APPLE_DEVICE_ARCHS="x86_64 arm64"`.

Windows debug builds use the release CPython ABI and `python313.lib` /
`python313.dll`. The official NuGet package does not contain the debug
Python library. The private Python include suppresses the MSVC debug macro
while parsing Python headers so they select the release ABI. Native MSVC
debug and release builds still need CI validation.

Both macOS slices passed the universal app build and the staged embedding
test locally with Qt 6.10. The x86_64 test ran under Rosetta. CPython's
macOS deployment targets are 11.0 for arm64 and 10.15 for x86_64. The local
Qt application build targets macOS 13.0. Confirm the AppVeyor kit's deployment
target on native CI before claiming an application minimum.

## Desktop packages

Each release build enables `CONFIG+=python CONFIG+=python_package`. Development
and release builds share `stage_python.py`. Point your editor's type checker
at the directory containing `leocad.pyi` and the example scripts. The stub
describes the built-in module and stays outside the standard library ZIP.

| Package root | Examples and stub | Python licenses |
| --- | --- | --- |
| Windows install directory | `examples/python` | `licenses/python` |
| macOS `LeoCAD.app/Contents` | `Resources/examples/python` | `Resources/licenses/python` |
| Linux AppDir or mounted AppImage | `usr/share/leocad/examples/python` | `usr/share/licenses/leocad/python` |

Follow the matching job in [appveyor.yml](../appveyor.yml) from the checkout
root for the build prerequisites and commands. After Qt deployment, run
`tools/python/audit_package.py` with the same `--target` and `--destination`
as staging. It checks the staged files against the verified inputs and
inspects native dependencies. The Linux and macOS packaging scripts run
this audit automatically.

### Local package tests

Run the package tests on the corresponding desktop. To check the editor
stub against the bindings, run `generate_api.py --check` as described in
[Regenerate the Python API](python-file-model.md#regenerate-the-python-api).

- **Windows x64** — Run staging with `--nsis-inventory python-files.nsh`
  from an MSVC developer prompt before compiling the NSIS installer.
  On an elevated, disposable Windows desktop with no LeoCAD installation,
  run `powershell -NoProfile -File tests/test-package-windows.ps1 PATH_TO_INSTALLER.exe`.
  This installs twice, checks obsolete file removal and preservation of a
  user example, then uninstalls.
- **macOS** — With a freshly built universal bundle and POV-Ray in place,
  run `bash tools/setup/package-macos.sh build/release/LeoCAD.app LeoCAD.dmg`.
  Set `LEOCAD_SIGNING_IDENTITY` for identity signing. The default is ad hoc.
  Nested code is signed before the app. Run
  `bash tests/test-package-macos.sh LeoCAD.dmg` to verify the signature and
  test the read-only image natively. The audit checks both slices. Append
  `--both` to the test command to execute both on Apple Silicon with Rosetta.
- **Linux x86-64** — Run `bash tools/setup/appimage.sh`, then
  `LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a bash tests/test-package-linux.sh LeoCAD-Linux-*.AppImage`
  with one matching image. The test relocates the extracted AppDir and
  requires Xvfb, xauth, Mesa, jq and permission to create user and network namespaces.

The wrappers compare the installed examples and stub with [docs/python](python/).
They run [python_package.py](../tests/python_package.py) through `-script`
with clean and conflicting Python settings. The JSON report records
`python_smoke` and any error. A missing native module must produce a failed
report. A missing standard library ZIP must cause exit status 1 before
Python can write a report.

AppVeyor builds and audits the packages without running the test suites.
The publish job requires all three packages from the same successful build
and checks that the commit still heads `leozide/leocad` master. Pull
requests skip publication.

Build workers have host Python. For a clean-machine check, copy the package,
`tests/` and `docs/python/` with their relative paths intact to an offline
desktop without a separately installed Python. Run the matching wrapper.
Linux and macOS also block network access during the test process. Disconnect
Windows before testing. To verify interactive console input separately,
open the Python Console, enter `import sys` followed by `sys.path`, and
check that only packaged paths appear. Close LeoCAD normally.
