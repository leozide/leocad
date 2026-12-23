# Python implementation prompts

Use these in order in separate chats. Copy the common instructions and one
numbered prompt. Each chat should start from the completed prerequisites.
The [design](python-embedding-plan.md) defines the public API and behavior.

## Common instructions

> Read docs/python-embedding-plan.md and the requested task in
> docs/python-implementation-prompts.md. Inspect the current checkout and
> implement that task, including tests and documentation. Keep unrelated
> changes intact. Follow LeoCAD conventions in C++ and PEP 8 in Python.
> Keep one built-in leocad module. Preserve builds with Python disabled.
> Run the relevant tests and report changed files, exact commands, results,
> any untested platforms, and what the next task can rely on. Distinguish
> implemented behavior from planned work. Do not publish releases.

## 01 — Lock and prepare dependencies

> Implement Python dependency acquisition under tools/python/. Use
> prepare_libraries.py and library-sources.json as local examples. Add
> python-sources.json, prepare_python.py, offline fixture tests and developer
> instructions. No Git submodules, global installs or downloads during qmake.
>
> 1. Inspect appveyor.yml and the supported Qt kits. Choose one maintained
>    conventional GIL-enabled CPython patch release and one compatible
>    pybind11 release after checking asset availability for all targets.
>    Pin pybind11's upstream source archive for its headers and license.
>    For Windows x64 pair the official embedded ZIP with matching headers
>    and MSVC import library from the same CPython release's NuGet package.
>    For Linux x86_64 and macOS x86_64 and arm64 evaluate shared
>    python-build-standalone archives with headers and native extensions.
>    Check deployment targets and glibc requirements against CI. Document
>    the actual supported minimums. Do not silently drop an architecture.
> 2. Record exact version, distribution build ID, target, immutable release
>    URL, verified SHA-256, archive layout, required files and license paths
>    for every input. Check upstream digests or attestations where available.
>    Never use latest, branches, placeholder hashes or runtime hash discovery.
> 3. Use a build-host Python 3 standard library only. Implement
>    `python3 tools/python/prepare_python.py` with host detection,
>    `--target`, `--offline` and `--verify-only`. Support `py -3` on Windows.
>    Cache by digest in build/python-cache/. Validate cached downloads,
>    reject unsafe archive paths and escaping links, extract in a temporary
>    directory and atomically promote verified results. Keep generated
>    files out of Git. Do not run downloaded programs during extraction.
> 4. Emit build/python/<target>/ with include, link, runtime and license
>    inputs plus a machine-readable manifest and python.pri for qmake.
>    Validate ABI, version, architecture and required files. Document how
>    to refresh pins deliberately and how to prefill an offline cache.
> 5. Test cold and warm caches, offline misses, corruption, interrupted
>    extraction and wrong targets. Prepare and verify a real local target.
>    List the exact pins and which targets still need native CI validation.

## 02 — Prove embedding and link the optional build

> Requires 01. Add a CONFIG+=python branch to leocad.pro and a reusable
> common/python/python.pri consuming the generated paths. Define
> LC_ENABLE_PYTHON only when enabled. Report the exact preparation command
> if inputs are absent or stale. Keep Python types out of public Qt headers.
> Resolve Qt slots macro and precompiled-header conflicts in one private
> include. Verify MSVC debug and release linkage against the intended ABI.
> Stage a development runtime using the same layout as the release package:
> ZIP the pure-Python standard library on every platform, keep native
> extensions and dependent shared libraries loose, and omit pip/site-packages,
> ensurepip, tests, IDLE, tkinter, turtle and Tcl/Tk. Preserve general
> standard-library modules and data needed by scripts. Test imports from the
> ZIP plus a native extension from its loose path.
> For universal macOS, validate both slices of libpython and every extension,
> account for architecture-specific headers and sysconfig data, and test
> both architectures. Add a small embedding test target that imports
> encodings, codeop and a native extension with isolated paths, then
> finalizes. Build the app with the flag off and on. Document clean build
> commands and the minimum host tools. Resolve pin incompatibilities here
> before proceeding.

## 03 — Own the interpreter and handle exit safely

> Requires 02. Add an application-owned runtime under common/python/ and
> integrate it in lc_application.h/.cpp. Register one built-in leocad module
> before lazy initialization. Expose __version__, API_VERSION, Error,
> InvalidHandleError and exit(). Configure isolated bundle-relative paths,
> disable user site and environment overrides, and avoid implicit cwd imports.
> Use one interpreter lifetime. Release the GIL while idle. Reject nested
> execution and off-GUI-thread API calls. Clear Python objects before
> finalization and shut down before project destruction.
>
> Implement a shared execution boundary for files and interactive commands.
> Accept source, filename, namespace and output callbacks. Isolate stdin with
> an empty stream and restore streams and argv on every path. Preserve traceback
> locations. Handle SystemExit before formatting errors. Supply exit and quit
> without site. Make
> leocad.exit() request one queued window close after execution unwinds,
> preserving closeEvent and save prompts. Prevent reentrant shutdown.
> Test ordinary exits, nonzero status, finally blocks, a subsequent run,
> duplicate close requests, cancellation and shutdown without first use.

## 04 — Bind File and Model with lifetime checks

> Requires 03. Read project.h, lc_application.cpp, lc_model.h and all model
> deletion/replacement paths. Implement non-owning lifetime-checked handles
> and one registration function per class. Bind leocad.get_current_file(),
> File.path, title, modified, models, main_model and active_model. Bind
> leocad.Model.name and current_step. Use ordered tuple snapshots with live
> properties. Add leocad.pyi and keep it current in subsequent tasks.
> Make direct Python construction unavailable. Test untitled and MPD files,
> repeated get_current_file() calls, model rename/reorder/removal, project replacement
> and stale references held across commands. Verify no dangling pointers
> or accidental ownership transfer. Leave open/new/save to task 07.

## 05 — Bind scene objects and collections

> Requires 04. Implement leocad.Piece, Camera and Light in separate C++
> files, registered on the same module. Implement every read-only property
> in the design table and Model.pieces, cameras and lights. Check native
> getters in piece.h, camera.h, light.h and object.h. Separate part IDs
> from object IDs and LDraw color codes from internal indices. Resolve
> identity in the owning model without a full scan per property. Cover
> destruction, history restoration and ID reuse. Document matrix order,
> units, axes and step semantics. Add an MPD fixture with repeated parts,
> a rotated brick, a submodel, camera, light and keyframes. Compare results
> with native getters and verify stale access raises InvalidHandleError.
> Run the design's inventory example and update the stub.

## 06 — Add the REPL dock and Run Python Script action

> Requires 05. Follow the Timeline and Preview dock patterns in
> lc_mainwindow.cpp and the command registry. Add a translated
> View → Toolbars → Python Console toggle, a stable dock object name, bottom
> placement and saved layout. Hide initially. Put Run Python Script...,
> Clear Console Output, and Reset Console Variables in the transcript and input
> context menus. Use a persistent console namespace with leocad imported and
> fresh globals per script. Use a codeop.CommandCompiler per console namespace
> for incomplete input, expression output, syntax errors and future imports.
> Add bounded history, multiline prompts and a bounded, copyable transcript.
> Keep stdout and stderr ordered. Route both entry points through task 03. Reject nested
> execution, including through modal dialogs. Explain the trusted-code
> requirement. Test hide/show, restart layout, Unicode script paths,
> multiline input, error recovery, ordinary exits, explicit exit with
> unsaved changes and retaining old handles across GUI project changes.

## 07 — Switch and save files from Python

> Requires 06. Factor shared document operations from lcMainWindow's
> NewProject, OpenProject, OpenProjectFile and save paths. Preserve GUI
> behavior. Bind File.new(), File.open(path), document.save() and
> document.save_as(path). Use the existing save prompt once. Distinguish
> cancellation from errors and return the newly current File on success.
> Do not call SetProject until loading succeeds. Keep recent files, tabs,
> watchers and view refresh consistent. Notify the console after replacement.
> Test canceled prompts, load/save failure, Unicode paths and successful
> switches with old references still in the REPL. Update the stub and
> document save return values and exceptions.

## 08 — Add automatic undo and optional edit groups

> Requires 07. Inspect lc_model.cpp and lc_modelhistory.cpp. Separate
> property application from history ownership in SetObjectsProperty
> without changing existing UI semantics. Start with Piece.color_code,
> Camera.name and Light.name. Each standalone write that changes the model
> creates one undo entry. Never merge successive standalone writes. Implement
> model.edit(label) as an optional context manager that groups writes to
> one model into a single labeled entry. Reject nested blocks, cross-model
> writes, project switching, saving and leocad.exit() inside a block.
> Roll back a failed standalone action without undoing earlier actions.
> Roll back the whole group on an escaping exception including SystemExit.
> Preserve selection, modified state, redo history and keyframes on failure.
> Refresh views once per action or group. Test separate and grouped undo/redo
> for two writes to the same property, failure on the second write in both
> modes, no-op edits, invalid values and save/reopen.
> Run existing history tests and add a working recolor example and stubs.

## 09 — Extend editing to transforms and object lifecycle

> Requires 08. Inspect existing placement, parts lookup, model ownership,
> camera/view and light creation paths. Implement Model.add_piece,
> Model.add_submodel and Model.remove_piece as specified in the design.
> Add typed camera and light creation/removal methods and writable transforms.
> Apply task 08's standalone and grouped undo rules to every mutation,
> including a single add_piece call with multiple initial properties.
> Document signatures in the design and stubs. Reuse native
> validation and history. Define step and keyframe behavior explicitly.
> Reject missing parts, cyclic submodels, invalid matrices and foreign
> handles before mutation. Preserve active views when removing a camera.
> Test creation, removal, stale handles, rollback, undo/redo and MPD round
> trips for all three object kinds. Keep selection independent of scripting.

## 10 — Package and verify desktop releases

> Requires 02 for staging and 06 for end-to-end tests. Implement
> tools/python/stage_python.py using only task 01's verified manifest.
> Share it between development and release jobs. Update appveyor.yml,
> tools/setup/leocad.nsi and tools/setup/appimage.sh. Follow the design's
> platform layouts. Cache inputs keyed by manifest, target and script.
> Include only the runtime contents specified in the design: zipped
> pure-Python standard library and loose native modules. Exclude optional
> pip/site-packages, ensurepip, tests, IDLE, tkinter, turtle and Tcl/Tk.
> Include runtime licenses. Audit dependencies of the executable, Python
> library and every extension, accounting for platform system libraries.
> Check Windows upgrade/uninstall cleanup, macOS universal slices and
> signing order, and Linux relocation. Exclude build-only inputs.
>
> Add an automated packaged-app smoke harness that exercises the actual
> embedded runtime and returns machine-readable results. Test installed
> artifacts in clean offline environments without a system Python, then
> with conflicting environment variables. Check import origins, native
> modules, the console, a file script and normal shutdown. Include negative
> tests with missing runtime files. Gate publishing on successful checks
> for every shipped target. Document local reproduction and CI-only tests.
