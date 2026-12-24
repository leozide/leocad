# Embedding Python in LeoCAD

See the [copyable implementation prompts](python-implementation-prompts.md)
for ordered tasks, prerequisites and acceptance tests.

## Dependency policy

Commit a lockfile and preparation scripts. Developers enabling Python run
one preparation command. CI uses the same command and pins. Default builds
skip it. Installed desktop applications include the runtime.

Use verified release archives for both [pybind11 headers](https://pybind11.readthedocs.io/en/latest/advanced/embedding.html)
and CPython. A Git submodule pins source but leaves platform runtime
acquisition and packaging unsolved. Use the existing `tools/setup/prepare_libraries.py` as a local implementation example,
but keep Python dependency acquisition under `tools/python/` and installer
inputs and staging under `tools/setup/`. Verify [standalone build requirements](https://gregoryszorc.com/docs/python-build-standalone/20241205/running.html)
against the selected release and each target before locking binaries.
Task 01 selects and records actual versions and digests. Task 02 verifies
the pair by compiling and running an embedding test.

### Runtime contents

Package the pure-Python standard library as one versioned ZIP on every
platform. Keep native extension modules and shared libraries as loose files
beside it because `zipimport` cannot load native extensions. The runtime
contains standard modules and their data files for general scripting, but
omits bytecode caches, tests, `ensurepip`, pip/site-packages, IDLE,
`tkinter`, turtle demos and Tcl/Tk libraries. This avoids shipping a package
manager, GUI toolkit or test suite. Add a component only when a LeoCAD
feature requires it and cover that requirement with the packaged smoke test.

The release layouts are:

- Windows: `python313.zip` and the CPython DLL beside `leocad.exe`; native
  `.pyd` files and dependent DLLs remain loose in the application directory.
- macOS: `Contents/Resources/python/python3.13.zip` and loose native modules
  in `Contents/Resources/python/python3.13/lib-dynload`; `libpython` is in
  `Contents/Frameworks`.
- Linux: `AppDir/usr/lib/python3.13.zip` and loose native modules in
  `AppDir/usr/lib/python3.13/lib-dynload`; `libpython` is in `AppDir/usr/lib`.

For a conventional Linux distribution package, install this same runtime
layout under `/usr/lib/leocad/python` and keep the executable under `/usr/bin`.
The application checks that location and the AppDir-relative `../lib`
location. A qmake package build uses `CONFIG+=python_package` to omit the
developer-only absolute prepared-runtime fallback and use `$ORIGIN` relative
library search paths.

Configure the interpreter with these explicit ZIP and extension paths. Keep
resource files inside the standard-library ZIP where their module supports
ZIP resources; if a required module needs a filesystem path, stage that
module's data loose and add a test for it. `zipimport` handles Python source
and bytecode packages but not native extensions ([Python documentation](https://docs.python.org/3.14/library/zipimport.html)).

## First milestone

Add the **Python Console** dock to desktop builds with Python enabled.
A user can choose a trusted local script, inspect every model in the open
project, and see output or a traceback with the script filename and line
number. Start with read access. Add undoable edits in the next milestone.

```python
import leocad


def print_inventory(model: leocad.Model) -> None:
    print(model.name, len(model.pieces), len(model.cameras), len(model.lights))
    for part in model.pieces:
        print(part.part_id, part.color_code, part.position)


document = leocad.get_current_file()
if document is not None:
    print(document.path, leocad.__version__)
    for model in document.models:
        print_inventory(model)
```

## Public API

Expose one built-in module, `leocad`. Register all five classes directly
on it. Ship a single `leocad.pyi` type stub and example scripts.

| Python API | Members | Native source |
| --- | --- | --- |
| `leocad` | `__version__` (LeoCAD), `API_VERSION`, `exit()`, `get_current_file()`, `set_current_file(document)`, `new_file()`, `open_file(path)`, `save_file()`, `save_file_as(path)`, `Error`, `DocumentError`, `InvalidHandleError` | Application and binding runtime |
| `leocad.File` | `File()`, `File(path)`, `open(path)`, `save()`, `save_as(path)`, `close()`, `path`, `title`, `modified`, `models`, `main_model`, `active_model` | Shared `Project` |
| `leocad.Model` | `name`, `current_step`, `pieces`, `cameras`, `lights` | `lcModel` |
| `leocad.Piece` | `part_id`, `color_code`, `position`, `rotation`, `transform` | `lcPiece` |
| `leocad.Camera` | `name`, `position`, `target`, `up`, `fov_degrees`, `orthographic` | Model-owned `lcCamera` |
| `leocad.Light` | `name`, `type`, `position`, `color` | `lcLight` |

Follow PEP 8 for the Python API and stubs. Use lowercase module names,
`CapWords` for classes and exceptions, `snake_case` for functions, methods,
properties and arguments, and `UPPER_CASE` for constants.

- The [file API](python-file-model.md) supports multiple documents in one
  window. Model and scene properties remain read-only.
- `File.models` returns a `tuple[leocad.Model, ...]` in project order.
  `File.main_model` and `File.active_model` refer to models in that collection
  when present. Each `Model` exposes its own pieces, cameras and lights.
- Return `None` for an unsaved path or missing active model. Keep the main
  model distinct from the active model. Exclude temporary view cameras.
- Return tuples of handles in model order. Membership is a snapshot. Properties
  read live values at the model's current step. A submodel reference is one
  piece in its parent. Do not recursively flatten instances.
- Use Python strings, LDraw color codes, RGB float triples, and model-local
  LeoCAD coordinates in LDraw units. Document axes and matrix order with a
  translated and rotated brick fixture. Distinguish the part identifier
  (`GetID()`) from the object's internal identity (`GetId()`).

## Planned editing API (tasks 08–09)

Each successful property assignment or model operation that changes the
document creates its own undo entry by default. Two calls in the same
script or console command remain independently undoable, even when they
change the same property. A later exception leaves earlier entries intact.

```python
brick = model.add_piece("3001.dat", color_code=4, position=(0, 0, 0))
brick.color_code = 14
```

The first Undo restores color 4. The second removes the brick.
Use the optional `model.edit(label)` block to group changes to one model
under a single undo label.

```python
with model.edit("Build row"):
    for column in range(5):
        model.add_piece("3001.dat", color_code=4, position=(80 * column, 0, 0))
```

An exception escaping the block, including `SystemExit`, rolls back the
whole group. A failed standalone operation rolls back only that operation.
Failed and no-op edits leave undo and redo history unchanged. Reject nested
blocks, writes to another model, project changes, saving and `leocad.exit()`
while a block is open.

Task 08 starts with `Piece.color_code`, `Camera.name` and `Light.name`.
Further writable properties include model names, piece position, rotation
and transform, camera position, target, up vector and field of view, and
light position and color. Changing the current step or active model is
navigation and creates no document undo entry. Collections stay read-only.

Task 09 adds these methods to `Model`. Creation returns a live handle to
a model-owned piece. Use the same undo rules for creation, removal and transforms.

```python
def add_piece(
    self,
    part_id: str,
    *,
    color_code: int = 16,
    position: Vector3 = (0, 0, 0),
    rotation: Matrix3 | None = None,
    step: int | None = None,
) -> Piece: ...

def add_submodel(
    self,
    model: Model,
    *,
    color_code: int = 16,
    position: Vector3 = (0, 0, 0),
    rotation: Matrix3 | None = None,
    step: int | None = None,
) -> Piece: ...

def remove_piece(self, piece: Piece) -> None: ...
```

`Vector3` is a model-local triple in LDraw units. `Matrix3` is a 3×3
rotation matrix. The defaults use LDraw color 16, identity rotation and
the model's current step as the first visible step. A submodel reference
must target a model in the same file and must not create a cycle.

## Multiple files and one window (07A–07C)

A script can hold several independent documents. The main window displays
one of them. Its tabs still select models within that document. Background
means outside the window. Project creation, loading, activation, script
execution and API calls stay on the GUI thread. Mesh loading remains asynchronous.

```python
import leocad

original = leocad.get_current_file()
output = leocad.File()                     # New, untitled background file
first = leocad.File("first.mpd")           # Another background file
second = leocad.File()
second.open("second.mpd")                  # Load into the existing object
assert leocad.get_current_file() == original

for document in (first, second):
    print(document.title, len(document.models))

first.save_as("copy.mpd")
if leocad.set_current_file(first):
    assert leocad.get_current_file() == first
second.close()
output.close()
```

### Python contract

Here `path` accepts `str | os.PathLike[str]`. Module commands work in the
window. Both constructors create background files. Calling
`document.open(path)` replaces the receiver’s contents in place. All three
ways of opening a file share the native loader.

| Call | Result and effect |
| --- | --- |
| `leocad.new_file()` | Create and display an untitled file. Return the file or `None` on cancellation. |
| `leocad.open_file(path)` | Confirm any save before loading and displaying a new file. Return the file or `None` on cancellation. |
| `leocad.save_file()` | Save the displayed file. Return `True` on success or `False` on cancellation. |
| `leocad.save_file_as(path)` | Save the displayed file at the specified path and return `True` on success. |
| `leocad.File()` | Return a new background document with the usual initial model and `path is None`. |
| `leocad.File(path)` | Return a new, fully loaded background `File`. On failure raise `DocumentError` and release the candidate. |
| `document.open(path)` | Replace the receiver's contents. Return `True` on success or `False` on UI cancellation. All aliases still refer to the same file. Its active/background status stays unchanged. |
| `leocad.get_current_file()` | Return an owning reference to the displayed file, or `None` if there is none. |
| `leocad.set_current_file(document)` | Display a live file. Return `True` on success, including when already active, or `False` on cancellation. |
| `document.save()` | Save to its stored path. An untitled active file uses the save dialog. An untitled background file raises `DocumentError` directing the caller to `save_as`. |
| `document.save_as(path)` | Write the receiver to the supplied path and update its path only on success. Both save methods return `True` on success or `False` on dialog cancellation. |
| `document.close()` | Explicitly release a background document and invalidate all its aliases and descendants. Return `None`. Repeated close is harmless. Reject closing the displayed file with `DocumentError` until another file is active. |

For batch processing, support `with leocad.File(path) as document:`.
Return the same file on entry. On exit close it if still in the background,
leave it open if now displayed, and propagate exceptions. Closing or releasing
a background file never saves it implicitly. Save wanted changes first.

### Ownership and replacement

- **07A — Project ownership.** The application and Python `File` aliases
  share the same `std::shared_ptr<Project>`. The project itself supplies
  stable identity and stores its tab layout. Model and scene handles use
  weak project ownership and lifetime tokens. Keep a file while using its
  children. Last release immediately expires those handles, including when
  a Python thread drops the reference. Queue only native deletion on the
  GUI thread and drain pending project deletions before library teardown.
- Switching files only changes which document the window owns. A retained
  outgoing file, its models, objects, unsaved state, history and tab selection
  survive the switch. Restore the correct state on reactivation even for two
  untitled files. Normal GUI New/Open selects a new document. Reload and
  instance `open` replace the contents of the existing document.
- Load into a temporary project. Replace the target project’s contents
  in place only after successful loading and confirmation. Invalidate old
  model and scene handles on replacement, even if names or object IDs recur. Preserve file identity. On failure or cancel,
  preserve the old contents, handles and window. An explicitly completed save
  remains effective. Save and save-as alone preserve every handle.
- **07B — Background operations.** A background load, save or edit must
  target the supplied project. Never temporarily install it as current.
  Explicit close must mark that project closed for every alias.
  Keep its model selection, asset lookup and undo history local. No dialogs,
  watchers, recent-file changes, preview updates or redraws for background I/O.
  Reject in-place open on a modified background file with `DocumentError`
  to avoid silent loss. The caller can save it or explicitly close it.
- Prompt once before replacing a modified displayed document or switching
  away from it. Choosing not to save leaves any retained outgoing document
  modified on a switch. Cancel aborts the operation. Only the active document
  drives window state and file watching. Recheck file state on reactivation.
  Keep the console silent on switches.
- Resolve relative paths to absolute paths at call time before any dialog.
  Store stable paths for subsequent saves, watchers, asset lookup and recent
  files. Reject empty or NUL-containing paths with `ValueError` and non-string
  path results with `TypeError`. Revalidate after invoking Python path
  conversion and after modal dialogs. Report native failures as
  `leocad.DocumentError` and stale access as `leocad.InvalidHandleError`.
- **07C — Python bindings.** Keep module functions in
  `lc_pythonapplication.cpp` and constructors and instance methods in
  `lc_pythonfile.cpp`.
  Share native operations and result conversion. Window code presents GUI
  errors and bindings translate errors into exceptions. Avoid Python-specific
  New/Open/Save entry points in `lcMainWindow` and error-display flags.

## Generated Python API reference and editor support (07D)

Use the registered pybind11 bindings as the source for three views of the
same API. The console exposes docstrings through `help()`. External editors
use [leocad.pyi](../resources/python/leocad.pyi) for completion, type checking
and hover help. Readers can browse [the API reference](python-api.md)
without running LeoCAD. Keep [the file guide](python-file-model.md) and
examples handwritten and link them to the generated reference.

Write public docstrings alongside the bindings. Describe behavior that a
signature cannot express, including window effects, cancellation, ownership,
invalidation, exceptions and the units and layout of scene values. Use the
registered signatures wherever they are precise. Supply missing Python type
information once near the bindings, including overloaded constructors,
`str | os.PathLike[str]`, optional handles, typed collections, fixed-size
matrices, light type literals and `Never` for `exit()`. Preserve read-only
properties and prevent direct construction of native-only handles in the stub.

Run a development exporter inside the real embedded interpreter through the
binding test target. Inspect the public module and classes without executing
file commands or reading live properties. Generate both checked-in artifacts
from the same data. Use the existing stub as a migration baseline. Subsequent
regeneration must work with both output files absent. Keep generation out of
application startup and ordinary builds. Provide a deterministic, read-only
`--check` mode for CI that reports stale artifacts and missing documentation.

For external editing, users can place the matching `leocad.pyi` alongside
their scripts or configure their editor's stub search path. This supplies
type information only. Scripts still run inside LeoCAD. Ship the standalone
stub with the examples in task 10 so users can copy it without a source checkout.

## Implementation sequence

1. **Build and runtime.** Add an opt-in `CONFIG+=python` block to
   `leocad.pro` and isolate all Python headers under `common/python/`.
   Use CPython with pybind11's embedding support. Pin a tested pair of
   versions in the first build change. Check Qt macro conflicts with the
   precompiled header, especially `slots`. Fail configuration clearly if
   enabled dependencies are missing. Keep existing builds dependency-free
   with respect to Python. Test development linking first, then package a
   matching runtime, standard library, native modules and licenses for each
   desktop platform. Verify launch without a system Python installation.
2. **Execution.** Have `lcApplication` own one lazy interpreter. Register
   the built-in module before initialization. Use isolated CPython path
   configuration with explicit runtime paths. Run synchronously on the Qt
   GUI thread, acquire the GIL for each run and release it while idle.
   Reject nested runs and API calls from other threads. Give each script fresh
   globals with `__name__` and `__file__`. Provide an empty standard input stream
   so `input()` raises `EOFError`. Restore standard streams and script arguments
   even on exceptions. Use a compile/evaluate path that returns exceptions to the host.
   Catch `SystemExit` before default exception printing in both runners.
   Supply `exit()` and `quit()` helpers that raise `SystemExit` even with
   site initialization disabled. Treat these, `sys.exit()` and an explicit
   `raise SystemExit` as ending only the current script or console command.
   Report the status and keep the interpreter and window alive. Avoid
   [CPython runners that can terminate the process](https://docs.python.org/3/c-api/veryhigh.html).

   `leocad.exit()` requests normal application closure. Record the request,
   unwind the current command via `SystemExit`, and queue a single main
   window `close()` after Python execution and stream cleanup finish.
   Reject the request inside an edit. Let `closeEvent()` call
   `SaveProjectIfModified()`. Canceling leaves the console usable.
   This handles ordinary Python exits only. Trusted in-process code can
   still terminate the process through [os._exit](https://docs.python.org/3/library/os.html#os._exit)
   or native code.

   Imported modules can retain state across runs. During
   `Shutdown()`, disable the API, release Python references and finalize
   before releasing the remaining documents, parts library or Qt.
3. **Ownership and bindings.** Implement a shared handle resolver, then
   pass the same `leocad` module to five class registration functions. Keep
   each class binding in a separate C++ translation unit.
   Only `File` is directly constructible after 07C. Its identity survives
   activation and in-place reload. Check model and scene handles against
   their weak project reference and native lifetime tokens. Resolve objects
   by owning model, kind and `lcObject::GetId()`. Validate lifetime on
   every access. Use a generation or weak lifetime token to prevent an old
   handle from silently attaching to a recreated object after undo or reload.
   Avoid scanning the whole model per property on large files. Raise
   `InvalidHandleError` on stale access. Translate native `lcResult`
   failures to exceptions with the original diagnostic.
4. **Python Console dock and script runner.** Add a hidden-by-default
   `QDockWidget` in `lcMainWindow` with a stable object name, a
   **View → Toolbars → Python Console** toggle and a bottom docking area.
   Create it before restoring window state. Save its position and visibility
   with the existing docks. Initialize Python on first use. Route the console
   and **Run Python Script...** through the same execution and exception boundary.

   - Provide a read-only, copyable transcript, input editor, bounded command
     history and transcript, and multiline prompts. Put **Run Python Script...**,
     **Clear Console Output**, and **Reset Console Variables** in the transcript
     and input context menus. Use a `codeop.CommandCompiler` per namespace to
     handle incomplete input and future imports. Display expression results and
     show stdout, stderr and tracebacks in order.
   - Pre-import `leocad` into a persistent console namespace. Closing the
     dock hides it. Reset starts a fresh console namespace. File scripts use
     fresh globals. Use `leocad.get_current_file()` to retrieve the new file
     after a project switch.
   - Disable both entry points while executing. Long scripts block the UI.
     Explain that scripts have the user's filesystem and process privileges.
     Never run code automatically from a project or embedded data.
5. **Multiple files.** Complete 07A native ownership, 07B background
   operations and 07C Python bindings in order. Complete 07D reference and
   editor stub generation before adding mutations in tasks 08 and 09.
6. **Undoable edits.** Start with piece color, camera and light names,
   then transforms and object creation/removal. Use explicit model operations
   that accept handles and preserve user selection. Share one history path
   between standalone operations and optional `model.edit(label)` groups.
   A write joins the open group for its model or creates an undo entry
   when no group is open. Validate ownership and values before mutation.
   Refactor the shared property logic in `lcModel::SetObjectsProperty()`
   first. It currently manages its own history sequence and reads the UI's
   add-keys setting. Separate property application from history ownership,
   make keyframing explicit, and refresh views and modified state once
   per operation or group for the displayed document only. Background edits
   update the owning document and its history without consulting view state.
   Reject close, reload, activation and saving during an edit group.
   Keep existing UI behavior covered by regression tests.


## Self-contained desktop installers

Enable Python explicitly in desktop release jobs in `appveyor.yml`.
Add a staging script and versioned manifest under `tools/python/`. Pin the
CPython version, target architecture, download checksums, required files
and licenses. Match build headers and link libraries to the staged runtime.
Keep build tools and development headers out of the shipped package.

- **Windows** — Stage the [CPython embeddable distribution](https://docs.python.org/3/using/windows.html#the-embeddable-package)
  after `windeployqt` and before NSIS. Put the versioned Python DLL and
  required runtime DLLs beside `appdir/leocad.exe`. Include the filtered
  standard-library ZIP, native `.pyd` modules and their dependent DLLs.
  Reconcile
  the distribution's `._pth` file with the explicit interpreter paths.
  Check the recursive install in `tools/setup/leocad.nsi` and generate
  uninstall and upgrade cleanup from the managed file list.
- **macOS** — Split Qt deployment from DMG creation. Stage `libpython` in
  `Contents/Frameworks`, the standard-library ZIP under `Contents/Resources`,
  and native modules loose beside the ZIP. Fix install names for all native
  modules, verify architecture slices, sign nested binaries and the app, then
  create the DMG.
- **Linux** — Stage libpython and the standard-library ZIP in `AppDir/usr/lib`,
  with native modules loose under `python3.13/lib-dynload`. Set relative
  library search paths and audit dependencies
  after `linuxdeployqt` and before `appimagetool`. Share the staging step
  with `tools/setup/appimage.sh`.

Resolve interpreter paths relative to the installed executable or bundle.
Ignore user site packages, `PYTHONHOME` and `PYTHONPATH`. Fail packaging
on missing files, unresolved non-system dependencies or build-machine paths.
Scan extension modules as well as the executable.

**Release gate.** Install or mount the final artifact offline in a clean
environment without a user Python installation. Run a packaged smoke test
through the embedded interpreter. Import `leocad`, `encodings`, `codeop`,
`json`, `ssl`, `sqlite3` and `zlib`. Check runtime and module origins
against the bundle, allowing built-in and frozen modules. Repeat with
conflicting Python environment variables. Exercise a console command
and a script, then verify upgrade and uninstall on Windows.

## Verification

Add a Python-enabled integration target alongside `tests/tests.pro`. Keep
the existing Qt core tests runnable without Python or a GUI.

- Build with the flag off and on. Test `import leocad` and direct imports
  of all five classes. Check repeated runs, Unicode paths, exception recovery and application shutdown.
- Regenerate the API reference and stub twice and compare bytes. Verify
  runtime help, editor-visible signatures and docstrings, and public member
  coverage. Confirm that checking a deliberately stale copy fails without
  rewriting it. Run the same check after subsequent binding changes.
- Exercise `exit()`, `quit()`, `sys.exit(1)` and `raise SystemExit` in both
  runners. Run another command after each. Test `leocad.exit()` with a
  clean project and with save, discard and cancel outcomes.
- Verify multiline input, history, namespace reset, dock restoration and
  fresh script globals. Test successful, failed and canceled file switches
  from both Python and the GUI while the console holds old references.
- Keep two files with overlapping model names alive. Switch A → B → A,
  then reload B through an alias. Verify only B's old children expire.
  Test closing, garbage collection, shutdown and context manager exceptions.
- Verify background I/O leaves the displayed project and UI untouched.
  Change the working directory after relative open and save-as. Verify
  save still writes the original target and leaves a same-named decoy intact.
- Check that every item in `File.models` is a `leocad.Model` and
  that switching the active model preserves collection order and membership.
- Compare Python results with native getters for an untitled project and
  an MPD with distinct main and active models, repeated parts, cameras,
  lights and animated steps.
- Retain handles across runs. Exercise rename, reorder, deletion, undo,
  redo, project replacement and reload. Verify valid handles still work
  and expired ones raise without crashing.
- Verify two standalone writes undo and redo independently, while the same
  writes inside one block undo and redo together. Test failure on the second
  write in both cases. Check no-ops, save/reopen, canceled prompts and failed
  writes separately.
