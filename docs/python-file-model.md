# Reading the current LeoCAD document

In a Python-enabled build, the embedded interpreter exposes the current
document through the built-in `leocad` module. Steps 4 and 5 provide
read-only access. The integration test runs the [model listing](../resources/python/list_models.py)
and [inventory](../resources/python/inventory.py) inside LeoCAD. The Python
Console and Run Python Script action are available in step 6.

```python
from leocad import get_current_file

document = get_current_file()
if document is not None:
    models = document.models
    for model in models:
        print(model.name, model.current_step, model == document.active_model)
```

| Member | Result |
| --- | --- |
| `get_current_file()` | The window's current file, or `None` if there is no project |
| `file.path` | Native project filename including the path, or `None` for an untitled project |
| `file.title` | Display title from the project |
| `file.modified` | Whether the project or any model has unsaved changes |
| `file.models` | A tuple of `Model` handles in project order |
| `file.main_model` | First model in project order, or `None` when empty |
| `file.active_model` | Selected project model, or `None` when absent |
| `model.name` | Filename shown in the model list |
| `model.current_step` | Current editing step of that model |

## Scene objects

`model.pieces`, `model.cameras` and `model.lights` return tuples in native
model order. They include hidden objects and pieces from other steps.
Cameras belong to the model. Temporary view cameras are excluded. A
submodel reference is one piece in the parent. Inspect the child model
separately to list its contents.

```python
from leocad import get_current_file

document = get_current_file()
if document is not None:
    for model in document.models:
        for piece in model.pieces:
            print(model.name, piece.part_id, piece.color_code, piece.position)
```

| Member | Result |
| --- | --- |
| `piece.part_id` | LDraw part identifier or submodel filename from `GetID()`. Repeated placements can share it. |
| `piece.color_code` | LDraw color code from `GetColorCode()`, including 16 for inherited color. Internal palette indices stay private. |
| `piece.position`, `camera.position`, `light.position` | Model-local origin of the object as three floats |
| `piece.rotation` | Three rows of three floats, the upper-left 3×3 block of `piece.transform` at the current step |
| `piece.transform` | Four rows of four floats each, mapping piece-local points to model space |
| `camera.name`, `light.name` | Object name |
| `camera.target`, `camera.up` | Target point and up direction as three floats each |
| `camera.fov_degrees`, `camera.orthographic` | Vertical field of view in degrees and a Boolean projection flag |
| `light.type` | One of `"point"`, `"spot"`, `"directional"` or `"area"`, independent of UI language |
| `light.color` | Red, green and blue components as three floats |

### Coordinates and animation

Positions use LDraw units along LeoCAD's model-local axes, with positive Z
up. An LDraw file point `(x, y, z)` becomes `(x, z, -y)`. For example,
the [test MPD](../tests/python_scene.mpd) places a rotated brick at
`(10, -30, 20)` in the file. Its Python position is `(10, 20, 30)`.

The transform follows LeoCAD's row-vector convention. Multiply a point
`(x, y, z, 1)` on the left by the matrix. The first three rows give the
local axes and the fourth contains the translation. For the same brick,
the local point `(1, 0, 0)` maps to `(10, 21, 30)`.

```python
((0, 1, 0, 0),
 (-1, 0, 0, 0),
 (0, 0, 1, 0),
 (10, 20, 30, 1))
```

Keyed values follow the owning model's `current_step`, including when
another model is active. Each read uses the latest key at or before the
step. Steps before the first key use that key's value. Reading properties
leaves the renderer's cached step and the window selection unchanged.

## Keeping handles between commands

The tuple captures membership and order when read. Each handle reads live
properties. Renaming a model changes its name in an old tuple. Reordering
models only changes the order of a newly requested tuple.

Use `==` and `in` to compare handles. Repeated lookups can return distinct
Python wrappers for the same native object. Handles are unhashable.
Identity comparisons remain valid after removal and never dereference a
deleted object. A replacement with the same name has a new identity.

Python cannot construct these objects. A `File` keeps its document alive,
while model and scene handles hold weak references. Keep a file reference
while using its children. Reading a property after removal raises
`leocad.InvalidHandleError`, a subclass of `leocad.Error`. Replacing a
document's contents leaves its file handle valid and invalidates the old
models. Switching the displayed file preserves retained documents. Call
`get_current_file()` to get the newly displayed file.
Use the API on the application thread during execution. Calls from worker
threads raise `RuntimeError`.

The [type stub](../resources/python/leocad.pyi) describes the available API.
Python file operations are planned for 07C. Editing follows in tasks 08 and 09.

Scene handles also track the owning model, object kind, internal `GetId()`
and object lifetime. Removing an object or moving it into a different model
invalidates its old handle. Undo may recreate an object with its original
internal ID. Read the collection again for a new handle. Objects that
survive the edit keep their identity. A property read checks these identities
directly without searching the collection.

## Integration tests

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
prepared Python DLLs available. Both runs check failed and successful reloads, retained files, inventory
output, scene properties, and immediate child invalidation when a Python
thread releases the last file reference. The GUI run requires OpenGL.
It also checks independent split layouts for two untitled projects, model
selection, rename, reorder, removal, undo, redo and moving a piece between
models. The standalone embedding target tests the runtime independently.

## Console and scripts

Enable Python at build time as described in [the build guide](python-dependencies.md).
Show **View → Toolbars → Python Console** to enter commands. The console retains
variables and `__future__` imports, and imports `leocad` on first use. Enter
submits input. Incomplete statements show a continuation prompt, and a blank
line completes a compound statement. Shift+Enter inserts a line. Up at the first
line and Down at the last line recall commands. Going past the latest command
restores the draft. Closing the dock hides it.

Right-click the transcript or input and choose **Clear Console Output** to clear
the transcript or **Reset Console Variables** to start a fresh namespace.
The console retains up to 100 commands and 262,144 UTF-16 code units in history.
The transcript retains up to 2,000 lines and 65,536 UTF-16 code units.

Choose **Run Python Script...** from the same menu to run a UTF-8 local script.
Scripts receive fresh globals and their path as `__file__`. Output and tracebacks
appear in the console. Standard input is empty, so `input()` raises `EOFError`
in both the console and scripts. Ordinary Python exits end the current command
or script. `leocad.exit()` requests the normal window close and may show the
save prompt. After a project switch, use
`leocad.get_current_file()` to obtain the displayed file. Previously retained
files remain available.

Run only trusted scripts. Python runs inside LeoCAD with your filesystem and
process privileges. Long commands block the interface. Projects never run
scripts automatically.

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

## Native project ownership and operations (07A–07B)

The Python API remains read-only. The following C++ operations are available
for GUI commands and the planned 07C bindings. Run them on the GUI thread.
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
The Python binding tests also verify that native close invalidates retained files,
models and scene handles.
