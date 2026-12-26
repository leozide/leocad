# Python implementation prompts

Use these in order in separate chats. Copy the common instructions and one
numbered prompt. Each chat should start from the completed prerequisites.
The [design](python-embedding-plan.md) defines the public API and behavior.
Task 07 has four stages. Run 07A, 07B, 07C and 07D in that order.
For editing, run 08, 08A, 08B and 09 in that order.
Each stage should leave the application buildable and its tests passing.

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
> At this stage keep construction internal. Task 07C enables File(). Test untitled and MPD files,
> repeated get_current_file() calls, model rename/reorder/removal, project replacement
> and stale references held across commands. Verify no dangling pointers
> or accidental ownership transfer. Task 07A revises ownership and switch tests.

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

## 07A — Separate native project ownership from window activation

> Requires 06. Read “Multiple files and one window” in the design. Inspect
> lc_application, lc_mainwindow, project, lc_model, lc_library and the handle
> types under common/python. Start from the current checkout. If the earlier
> single-file task 07 draft is present, preserve useful changes and tests
> while replacing its assumptions. Keep unrelated work intact.
>
> 1. Share `std::shared_ptr<Project>` directly between lcApplication and
>    lcPythonFile. Keep one active owner in the application and keep
>    lcGetActiveProject() as a borrowed accessor. Audit all assignments,
>    deletes, release() calls and shutdown paths. Keep preview, merge and
>    library-owned external projects outside the displayed-document lifecycle.
> 2. Separate activating an existing document, installing loaded contents,
>    and releasing ownership. Refactor lcApplication::SetProject and its
>    callers. Save and restore tabs, active model, view and selection per
>    document, including untitled documents. Detach obsolete view pointers
>    before releasing a project. Transfer file watching and refresh the
>    preview, title, categories and views only for the displayed document.
> 3. Adapt existing get_current_file() so retained File wrappers share the
>    Project. Keep Model and scene handles weak. Validate project ownership,
>    membership and lifetime on access. A switch preserves retained handles.
>    Load a temporary candidate before replacing contents inside Project.
>    Preserve Project identity and File aliases, expire old children, and
>    leave the window and handles intact on failure. Keep switches silent.
> 4. Keep project operations and Python execution on the GUI thread.
>    Last release on a Python thread must expire weak references immediately.
>    Defer only native destruction and drain those deletions before library
>    teardown. Avoid global registries and keep ownership independent of
>    Python build flags. Test access immediately after the releasing thread joins.
> 5. Add tests for A → B → A with two untitled projects, identical model
>    names and distinct split views. Cover GUI replacement with retained
>    and unretained files, reload, stale children, a surviving child without
>    a File owner, and shutdown. Update task 04–06 tests that assumed every
>    switch made the old file stale. Build with Python on and off. Document
>    the native interface for 07B. Leave new Python entry points to 07C.

## 07B — Implement document operations for active and background files

> Requires 07A. Extend the shared Project operations on the GUI thread.
> Background projects are undisplayed. Keep this stage independent of pybind11.
>
> 1. Provide native create, load-new, replace-contents, save, save-as, close
>    and activate operations. Share load and write logic with normal GUI
>    commands. Accept the target Project explicitly. Keep error reporting
>    separate from the operation. Use lcResult with a distinct cancellation
>    outcome for prompts. Remove NewPythonProject, OpenPythonProject,
>    SavePythonProject and ShowErrors switches if present in the draft.
> 2. Resolve relative paths once before any prompt. Use the absolute path
>    for the document, asset directories, watcher and recent files. Load a
>    candidate before replacing contents within the same Project. Preserve
>    the receiver on failure. Validate the target again after modal event loops. Never
>    write whichever project happens to be active when a dialog returns.
> 3. Audit Project::Load, Project::Save, SetActiveModel, model destruction
>    and asset cleanup for global UI accesses. Run background operations
>    without an active window or changes to the displayed file. Reject
>    replacing a modified background file, saving an untitled background
>    file without a path, and explicitly closing the displayed file. Closing
>    a background Project must invalidate all aliases and children.
> 4. Keep normal GUI dialogs and unsaved-change prompts for active actions.
>    Prompt once, honor save/discard/cancel, propagate failed saves, and
>    preserve the previous window on cancellation or failure. Re-activating
>    the same file is a no-op. Check for external changes on reactivation.
> 5. Exercise native operations with a modified A displayed while loading,
>    replacing, saving and closing B. Assert unchanged A, no background
>    dialogs or recent-file updates, independent assets and correct watcher
>    ownership. Test Unicode, failed writes, cancellation and saving before
>    switching. After each relative open and save-as, change directories,
>    save, verify the intended file changed and a same-named decoy did not.
>    Restore the test working directory. Verify GUI and non-GUI paths.
>    Report the shared operations and tests available for 07C.

## 07C — Bind the multi-file API and test it from Python

> Requires 07A and 07B. Implement the exact Python contract in “Multiple
> files and one window” in docs/python-embedding-plan.md. Reuse the native
> operations. Keep one built-in leocad module and existing PEP 8 names.
>
> 1. In lc_pythonapplication.cpp register get_current_file(),
>    set_current_file(document), new_file(), open_file(path), save_file()
>    and save_file_as(path). New and open display the file and return it
>    or None on cancellation. Save commands target the displayed file.
>    Add the translation unit to leocad.pro, wire registration in the
>    runtime and update standalone test stubs. Keep get_current_file()
>    as the sole current-file accessor.
> 2. In lc_pythonfile.cpp bind File() and File(path) to create untitled
>    and loaded background files. Calling document.open(path) on an
>    instance returns bool and preserves the receiver’s shared Project
>    identity. Bind save(), save_as(path), close(), __enter__ and __exit__.
>    Preserve all existing read-only properties and handle equality.
> 3. Share conversion for str and os.PathLike[str], reject bytes, empty
>    strings and embedded NULs. Recheck receiver lifetime after __fspath__()
>    executes user code. Centralize lcResult conversion to DocumentError.
>    Keep InvalidHandleError for expired handles. Reject worker-thread API
>    calls. Preserve the active file on failed open or canceled activation.
> 4. Test both constructors, window commands, reload through aliases,
>    context manager cleanup, repeated close, stale children, receiver
>    invalidation during path conversion, relative paths and both successful
>    and canceled switches. Exercise multiple files across REPL commands,
>    scripts, namespace reset and GUI switches. Verify background calls
>    never open dialogs. Check no switch notifications are emitted.
> 5. Update leocad.pyi, examples and docs/python-file-model.md with the
>    new signatures, lifetime rules, exceptions and cancellation behavior.
>    Remove obsolete single-file usage. Run embedding, document, console,
>    close and GUI tests plus Python-enabled and disabled builds. Report
>    the verified behavior before starting task 07D.

## 07D — Generate the API reference and external editor stub

> Requires 07C. Read “Generated Python API reference and editor support”
> in the design. Inspect common/python/, resources/python/leocad.pyi,
> tests/python_bindings_test.cpp and docs/python-file-model.md. Preserve the
> public API and its behavior. Leave editing operations to task 08.
>
> 1. Add concise Python docstrings at registration for the module, classes,
>    exceptions, functions, constructors, methods and properties. Document
>    constants and public protocols, including context management. Cover
>    background versus displayed files, cancellation, errors, handle lifetime,
>    units and matrix conventions. Verify help() in the embedded interpreter.
> 2. Add an explicit export mode to the Python binding test executable. Use
>    the real built-in leocad module. Inspect classes and descriptors without
>    invoking properties or changing documents. Exclude implementation details.
>    Prefer runtime signatures. Add focused type hints near the bindings for
>    information lost through generic handles, tuples and overloads. Avoid
>    maintaining a second inventory of the API or parsing C++ source.
> 3. Provide a reproducible command under tools/python/ to generate both
>    resources/python/leocad.pyi and docs/python-api.md from that export.
>    Check in both outputs with a generated-file notice and regeneration
>    instructions. Preserve the existing stub's typing precision, overloads,
>    PEP 8 names, keyword and positional arguments, final classes, exception
>    hierarchy and read-only properties. Include docstrings for editor hovers.
>    Make the Markdown easy to navigate. Keep tutorials and examples separate.
> 4. Test generation from absent outputs, byte-identical repeat runs, valid
>    Python stub syntax, member parity, representative precise types and help
>    text. Add a non-writing --check command suitable for CI. Prove it fails
>    for missing or stale output and undocumented public members. Run an
>    external type checker on example scripts if available. Keep generator
>    dependencies out of normal builds and the shipped runtime.
> 5. Document generation and verification commands, link the reference from
>    the guide and explain using the standalone stub alongside scripts or
>    through an editor's stub search path. Explain that the embedded module
>    runs inside LeoCAD. Verify Python-enabled and disabled builds, binding,
>    console and embedding tests. Report results and any type overrides.

## 08 — Add automatic undo and optional edit groups

> Requires 07D. Inspect lc_model.cpp and lc_modelhistory.cpp. Separate
> property application from history ownership in SetObjectsProperty
> without changing existing UI semantics. Start with Piece.color,
> Camera.name and Light.name. Each standalone write that changes the model
> creates one undo entry. Never merge successive standalone writes. Implement
> model.edit(label) as an optional context manager that groups writes to
> one model into a single labeled entry. Put BeginEdit, EndEdit, CancelEdit,
> IsBatchEditActive and standalone property history in lcModel. Preserve
> pending UI edits. Allow independent groups on distinct models within
> and across files. Reject a second group on the same model. A write to
> a model without a group is standalone even inside another model's block.
> Block save, reload and close only for files with an active group. Block
> file activation and leocad.exit() while any group is open. Pin each
> entered group's file and unwind abandoned contexts in reverse order at
> the end of execution. Avoid a global active edit. Keep background edits
> independent of the window.
> Roll back a failed standalone action without undoing earlier actions.
> Roll back the whole group on an escaping exception including SystemExit.
> Preserve selection, modified state, redo history and keyframes on failure.
> Use the native refresh path once per committed action or group.
> Test separate and grouped undo/redo
> for two writes to the same property, failure on the second write in both
> modes, no-op edits, invalid values and save/reopen. Edit two files with
> matching model names and verify undoing one leaves the other unchanged.
> Test overlapping groups, earlier commits surviving later failures, multiple
> rollbacks, aliases, unrelated file operations and execution cleanup.
> Run existing history tests and add a working recolor example. Document the
> bindings, regenerate the stub and reference and run the 07D check.

## 08A — Share Add Keys and support per-group overrides

> Requires 08. Follow the global editing settings contract in the design.
> Move the authoritative Add Keys setting to lcApplication. Keep the native
> toolbar and UI edits synchronized with leocad.get_add_keys() and
> leocad.set_add_keys(enabled). Preserve the existing default and global
> behavior across file and model switches. Support headless execution.
> Extend model.edit(label, *, add_keys=None). Accept strict booleans for
> the toggle and booleans or None for the override. Inherit the global
> setting when omitted or None. Pass an explicit override only to edits in
> its group without changing the global state. Use the owning model's step.
> Preserve the task 08 undo rules and existing unkeyed properties.
> Test both override directions, inheritance, invalid values, worker calls,
> background files, toolbar synchronization, cancellation and cleanup on
> exceptions, SystemExit and abandoned groups. Verify the effective policy
> at the native boundary. Leave writable transforms to 09.
> Update help and the guide, regenerate the stub and reference, run the
> 07D check and verify enabled and disabled builds and relevant tests.

## 08B — Expose model selection and focus

> Requires 08A. Follow the selection and focus contract in the design.
> Inspect native selection history and focus sections. Add a mutable set-like
> model.selection with add(object), discard(object) and clear(), plus
> assignment of an iterable to model.selection for replacement, plus
> model.focus. Add writable selected and focused properties on Piece, Camera
> and Light. Keep set_selection(objects, *, focus=None) for atomic replacement
> of both selection and focus. Validate the entire
> input before mutation, including stale and foreign handles. Preserve
> native focus sections through rollback and history replay. Use the UI
> selection actions and select or deselect grouped pieces together, including
> nested groups.
> Use native selection history without marking the file modified. Support
> selection-only and mixed model.edit() groups as a single undo entry.
> Keep ordinary property edits independent of selection and preserve UI
> selection behavior. Test focus transitions, mixed object kinds, no-ops,
> invalid inputs, worker calls, rollback, undo/redo, modified state and
> isolation across models and files, including headless runs.
> Update help, the guide and examples, regenerate the stub and reference,
> run the 07D check and verify enabled and disabled builds and relevant tests.

## 09 — Extend editing to transforms and object lifecycle

> Requires 08B. Inspect existing placement, parts lookup, model ownership,
> camera/view and light creation paths. Implement add, remove and clear on
> live Model.pieces, Model.cameras and Model.lights collections. Accept a
> Model in pieces.add for submodel instances. Support writable transforms.
> Make Light.type writable through the UI property path. Preserve the existing
> writable piece properties. Piece.rotation uses UI angles in degrees and
> Piece.rotation_matrix uses a 3×3 basis.
> Preserve the implemented Model.name setter and its updates to references
> and history snapshots. Renames are outside undo and group rollback.
> Model.current_step navigates without changing document undo
> or modified state. Use the new step for subsequent animated writes.
> Apply task 08's standalone and grouped undo rules to scene mutations,
> including a single pieces.add call with multiple initial properties.
> Document the bindings, regenerate the stub and reference and run the
> 07D check. Reuse native validation and history. Apply 08A's global and
> per-group Add Keys rules to animated writes. Test same-value key insertion,
> existing key updates, undo/redo and save/reopen at multiple steps.
> Reject missing parts, cyclic submodels, invalid matrices and foreign
> handles before mutation. Reject cross-file submodel references. Exercise
> creation and removal in a background file while another file is displayed.
> Preserve active views when removing a camera.
> Test creation, removal, stale handles, rollback, undo/redo and MPD round
> trips for all three object kinds. Preserve 08B selection and focus on
> surviving objects and restore them when undoing a removal.

## 10 — Package and verify desktop releases

> Requires 02 for staging, 06 for end-to-end tests and 07D for the editor
> stub. Ship the matching standalone leocad.pyi alongside the examples in
> a user-accessible location outside the runtime ZIP. Verify it matches the
> generated artifact and document its installed path on each platform. Implement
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
