# Python embedding architecture

For scripts and examples, see the [Python guide](python-guide.md).
The [build and packaging guide](python-dependencies.md) covers pinned
dependencies, runtime contents, staging and installed-package tests.

## Interpreter lifetime

[lcPythonRuntime](../common/python/lc_pythonruntime.cpp) initializes CPython
in isolated mode with explicit module search paths. The console and scripts
run trusted code with the application's permissions. Isolation controls
imports and startup settings. It provides no sandbox for scripts.

The runtime releases the GIL between calls and reacquires it for Python
execution. Entry points check the application thread. A shutdown request
during execution waits for the command to unwind before the runtime restores
the interpreter thread state and finalizes CPython.

The process supports one interpreter lifetime. Use the named `Execute`
overload for fresh globals or pass a namespace ID to retain globals.
Each console namespace uses its own `codeop.CommandCompiler` for expression
display, incomplete input and `__future__` imports. Files use `exec` mode.
The runtime restores streams and `sys.argv` after each run. Repeated close
requests share a pending save prompt. Cancellation leaves Python usable.

## Binding conventions

Use a property for a value belonging to a particular handle. For example,
`model.current_step` reads that model's step, and `piece.color = 4` sets one
value. A property can validate input and record undo. Keep it read-only
until assignment is supported. Use a method for an operation on that handle
that needs options, coordinates several changes or returns a status, such
as `document.save_as(path)` or `model.set_selection(..., focus=...)`.

Use module functions for live application state. Ordinary Python modules
do not run property setters when an attribute is assigned. For example,
`leocad.set_current_file(document)` must call native activation and report
cancellation. `leocad.get_current_file()` returns the file displayed at the
time of the call. Use the same convention for global editing settings.
Reserve plain module attributes for constants such as `API_VERSION`.

[Application bindings](../common/python/lc_pythonapplication.cpp) and
[File bindings](../common/python/lc_pythonfile.cpp) call the same native
operations as the GUI. Translate native failures into Python exceptions
at the binding boundary. Keep cancellation distinct from failure.

## Native project ownership and operations

GUI commands and Python file methods share the following C++ operations.
Run them on the GUI thread.
A background project is simply a project outside the window.

The application and each Python `File` share a `std::shared_ptr<Project>`.
Copy `lcApplication::GetProject()` to retain the active project across calls.
`lcGetActiveProject()` returns a borrowed pointer for immediate use. Preview
loaders, merge sources and library-owned external projects keep their own
lifetimes.

| Native operation | Behavior |
| --- | --- |
| `lcApplication::CreateProject()` | Create an untitled project with one model. |
| `LoadProject(path)` | Return a loaded background project or an error. |
| `LoadAndSetProject(path)` | Load and display a new project after the caller confirms any unsaved changes. |
| `ReplaceProject(target, path)` | Load a candidate and install its contents in the same project. Preserve file aliases and expire old children on success. Reject a modified background target. |
| `ActivateProject(target)` | Prompt if the outgoing project is modified, then switch layouts, views and file watching. Activating the current project succeeds immediately. |
| `SaveProject(target)` | Write the stored path. An untitled displayed project opens the save dialog. An untitled background project requires an explicit path. |
| `SaveProjectAs(target, path)` | Update the stored path only after a successful write. Save and save-as preserve handles. |
| `target->Close()` | Release background contents and mark all aliases closed. Repeated close succeeds. Closing the displayed project fails. |

For `lcResult<bool>`, check the result for errors before reading its value.
A value of `false` means cancellation. Window code displays native errors.
Check `IsClosed()` before accessing a retained file, including after any
Python path conversion. Closing destroys the models, so existing child
handles expire even when file aliases remain.

Paths are resolved before prompting. Modal operations retain the target
and check its identity and file revision after the dialog. A completed save
remains effective if a later load fails. Without a window, operations that
need confirmation return an error. Background I/O leaves the displayed
project, its layout, preview, watcher and recent files alone. Reactivation
checks for disk changes. Switches produce no console messages.

If the displayed file changes on disk while you have unsaved edits,
**Keep Editing** preserves your edits in memory. **Reload** discards
those edits only after the external file loads successfully. **Save As**
continues editing a separate file. The original path is rejected in this
dialog so the external changes survive all three choices.

`SetProject(project)` performs the window transition without prompting.
Use it for initialization or after confirmation. Use `ReplaceProject`
for a live project so a failed load leaves its contents and views intact.

A Python thread can drop a reference. Last release expires weak project
handles immediately and queues native deletion on the GUI thread if
necessary. Release native owners before application shutdown. Shutdown
finalizes Python, releases the window and active project, and drains only
project deletions before destroying the parts library.

## Scene objects and history

Models own their scene objects. Collections read live state by index, while
slices and iterators capture handles in model order. Removing an object
expires its handle immediately. Undo and rollback can restore the object
without reviving the handle. Removing a camera preserves each affected
view's pose in a temporary camera.

Each changed scene write normally creates an undo entry in the owning model.
A model's `edit()` group combines writes and rolls them back if an exception
escapes. Animated writes use that model's current step and effective Add Keys
setting. Model list changes and renames sit outside scene undo. Renaming
also updates references in history snapshots.

## Generated reference and editor support

Keep public signatures, types and docstrings with the pybind11 bindings.
Document units, ownership, invalidation, exceptions and window effects.
The binding test executable exposes the embedded module to the
[generator](../tools/python/generate_api.py), which produces both the
[API reference](python-api.md) and [editor stub](python/leocad.pyi).
Use the [regeneration and check commands](#regenerate-the-python-api)
after binding changes. Keep examples handwritten.

### Regenerate the Python API

Build the [binding test](#integration-tests) after changing the bindings.
The exporter starts the embedded interpreter without a parts library or an
open file. Only the test target includes the
[export script](../tools/python/export_api.py). Neither generation nor
a host type checker runs during a normal LeoCAD build.

Use host Python 3.9 or later from the repository root. Substitute the
binding test executable for your kit, including the `.exe` suffix on
Windows.

```sh
export LEOCAD_BINDINGS_TEST=build/python-bindings/build/release/leocad_python_bindings_test
python3 tools/python/generate_api.py --bindings "$LEOCAD_BINDINGS_TEST"
python3 tools/python/generate_api.py --bindings "$LEOCAD_BINDINGS_TEST" --check
python3 -m unittest discover -s tools/python -p test_generate_api.py
```

The first command after setting the environment variable generates
`docs/python/leocad.pyi` and `docs/python-api.md`. Commit both outputs
with the binding change. In CI, run the check against the checked-in
files **before** generating anything. It returns a nonzero status for
missing or stale bytes or undocumented members and leaves the files
untouched. The tests use temporary output directories. To inspect the
raw JSON, run `QT_QPA_PLATFORM=offscreen "$LEOCAD_BINDINGS_TEST" --export-api`.
An optional external check is
`mypy --strict --python-version 3.13 docs/python/leocad.pyi docs/python/*.py`.

Write help text at registration, including a description for each overload.
Keep constant descriptions at the end of the module docstring, one line
starting with each constant's name. Use typed pybind11 tuples for slices,
vectors and matrices. The exporter reads the registered signatures and
property getters' metadata without invoking the getters. It refines the
generic path parameters, context and equality protocols, light kinds and
the return type of `exit()`. Keep such refinements with the exporter.
The generator marks native-only handles with an uncallable constructor
and preserves final classes. A registered property setter produces a
typed setter in the stub and a read/write label in the reference.

## Regression tests

The [binding tests](../tests/python_bindings.py) cover validation, background
files, animation and MPD round trips. The [native binding harness](../tests/python_bindings_test.cpp)
runs the examples and checks handle lifetime, history and camera views.

### Integration tests

[Prepare Python](python-dependencies.md) for the Qt kit first. From the
repository root on macOS or Linux, run the following commands with the
intended `qmake` on PATH and a local parts library at `library.bin`.

```sh
mkdir -p build/python-bindings
(cd build/python-bindings && qmake ../../leocad.pro CONFIG+=python CONFIG+=python_bindings_test CONFIG+=release && make -j6)
testbin=build/python-bindings/build/release/leocad_python_bindings_test
QT_QPA_PLATFORM=offscreen "$testbin" library.bin
"$testbin" library.bin --gui
```

On Windows use the corresponding MSVC build tool and executable with the
prepared Python DLLs available. Both runs check background file operations,
path conversion callbacks, context managers, aliases, reloads, examples,
scene properties, separate and grouped Undo and Redo, rollback, save and
reopen, independent histories and immediate child invalidation when a Python
thread releases the last file reference. The GUI run requires OpenGL.
It also checks cancellation, prompt counts, independent split layouts for two untitled projects, model
selection, rename, reorder, removal, undo, redo and moving a piece between
models. The standalone embedding target tests the runtime independently.

### Console integration regression

Build the [GUI close test](../tests/python_close_test.cpp) as described in
[the build guide](python-dependencies.md). On a desktop with OpenGL, run:

```sh
testbin=build/python-close/build/release/leocad_python_close_test
"$testbin" library.bin --layout-save
"$testbin" library.bin --layout-restore
"$testbin" library.bin
```

The first two processes verify dock layout and visibility after restart.
The final run checks multiline input and history, transcript limits, namespace
reset, Unicode script paths, fresh script globals, retained files, silent switches, modal nested
execution and close prompts. The test uses its own application settings.

### Native regression tests

Build `tests/model_instances.pro` without Python. Run the resulting
`leocad_modelinstance_tests ProjectOperations ProjectPrompts ProjectWatcherSwitch ProjectSynthNotifications` with Qt's
offscreen platform or a desktop session with file watcher access.
`ProjectOperations` runs with and without a window and checks isolated
assets, undo history, failed writes, aliases, Unicode paths and same-named
decoy files after a working directory change. `ProjectPrompts` drives the
save and reload dialogs, including nested changes of target.
`ProjectWatcherSwitch` checks disk changes while another project's reload
dialog is open. `ProjectSynthNotifications` checks that separate placements
of the same flexible part only refresh the window for the active project.
The Python binding tests also verify that native close invalidates retained
files, models and scene handles.

## Open proposals

These helpers remain proposals. Existing code can use `Piece.submodel`
to retrieve the model behind a placement.

| Priority | Proposed API | Use |
| --- | --- | --- |
| 1 | `Model.can_add_submodel(child: Model) -> bool` | Check ownership and cycles before offering a placement. Keep validation in `pieces.add()` as well. |
| 2 | `Light.aim_at(target, *, up)` | Compute spot, directional or area light rotation. Reject a point light or a degenerate direction. |
| 3 | `Camera.set_pose(*, position, target, up)` | Update all three animated vectors in one operation. Today, assign them together inside `model.edit()`. |
| 4 | `Piece.translate(offset)`, `Piece.rotate(angles, *, space)` | Apply relative motion in model or local coordinates without composing a matrix by hand. |
