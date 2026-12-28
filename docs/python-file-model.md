# Working with LeoCAD files in Python

The built-in `leocad` module lets a script keep several documents open.
One file is displayed in the window. Its tabs select models within that
file. Background files stay outside the window. File operations and Python
code run on the application thread. You can rename models, change steps,
and add, edit or remove pieces, cameras and lights.

## Example scripts

Run these scripts from the [Python Console](#console-and-scripts) or the
[command line](#run-a-script-at-startup).

| Task | Example |
| --- | --- |
| Create a submodel and build a three-step bridge with a camera and two lights | [create_scene.py](python/create_scene.py) |
| List models and identify the active one | [list_models.py](python/list_models.py) |
| Place two instances of a submodel | [Submodel example](#place-a-submodel) |
| Count pieces | [inventory.py](python/inventory.py) |
| Compare the displayed file with its saved copy | [compare_models.py](python/compare_models.py) |
| Recolor pieces in one undoable edit | [recolor.py](python/recolor.py) |
| Select lights | [select_lights.py](python/select_lights.py) |

The bridge example places two copies of `Pier.ldr` in step 1, adds the deck
in step 2 and caps it with a plate in step 3. It leaves the finished bridge
open. Use **Save As** to keep the result.

## Run a script at startup

Open a model and run a trusted UTF-8 Python file in the Python Console.

```sh
leocad assembly.mpd -script docs/python/inventory.py
```

Omit the model to start with an untitled file. The script runs once with
the same privileges as LeoCAD. Output and tracebacks appear in the console.
LeoCAD stays open when the script returns or calls `sys.exit()`. Call
`leocad.exit()` to request a normal close, including any save prompt.

Use `--` after the LeoCAD options to pass arguments to your script.
For example, `leocad -script report.py -- "parts list.csv"` sets
`sys.argv[0]` to the absolute script path and `sys.argv[1]` to
`"parts list.csv"`. The option also accepts the spelling `--script`.
Run exports separately.

## Editor setup and runtime help

The [API reference](python-api.md) lists signatures, return values and
exceptions. In LeoCAD's Python Console, use `help(leocad)` for an overview,
`help(leocad.File)` for both constructors and `help(leocad.Piece.transform)`
for the matrix convention.

For completion, type checking and hover help in an external editor, use
the [standalone leocad.pyi](python/leocad.pyi) matching your
LeoCAD build. The stub works on its own. Choose either setup.

- Copy `leocad.pyi` into the directory containing your scripts.
- Put it in a shared stub directory and add that directory to the editor's
  stub search path. For example, with `typings/leocad.pyi` in a workspace,
  set `"python.analysis.stubPath": "./typings"` in VS Code's workspace
  settings for Pylance. For mypy, set `MYPYPATH` to the directory.

Use Python 3.13 as the editor's target. The stub describes the built-in
module. A standalone Python interpreter cannot run it. Use **Run Python
Script...** in LeoCAD to execute a script.

## Work in the window

Use module functions to create or open a file and display it in one step.
Both return the displayed `File` on success and `None` if the user cancels.
Check the result before running another window command.

```python
import leocad

assembly = leocad.open_file("assembly.mpd")
if assembly is not None:
    print(assembly.title, len(assembly.models))
    leocad.save_file_as("copy.mpd")
```

To start a blank file and let the user choose where to save it, use
`new_file()` followed by `save_file()`.

```python
import leocad

document = leocad.new_file()
if document is not None and leocad.save_file():
    print(document.path)
```

| Call | Behavior |
| --- | --- |
| `leocad.new_file()` | Create and display an untitled file with one model. |
| `leocad.open_file(path)` | Load and display a new file. A confirmed save finishes before loading, even when opening the same path. |
| `leocad.save_file()` | Save the displayed file, asking for a name if untitled. |
| `leocad.save_file_as(path)` | Write the displayed file to the supplied path and adopt that path on success. |
| `leocad.get_current_file()` | Return an owning handle to the displayed file, or `None` if there is none. |
| `leocad.set_current_file(document)` | Display an existing file, restoring its model selection and views. Selecting the current file succeeds immediately. |

## Work with a specific document

To inspect a saved file without changing the window, use a context manager.
The [comparison example](python/compare_models.py) uses this
pattern to compare the saved version with the current models.

```python
from pathlib import Path

import leocad

with leocad.File(Path("assembly.mpd")) as source:
    for model in source.models:
        print(model.name, len(model.pieces))
```

Use `File()` for an untitled background file. Calling `document.open(path)`
replaces that particular file’s contents in place. All aliases see the
replacement. The file stays in the background until you display it.

```python
import leocad

original = leocad.get_current_file()
with leocad.File() as output:
    output.open("assembly.mpd")
    output.save_as("copy.mpd")
    if leocad.set_current_file(output):
        assert leocad.get_current_file() == output
    else:
        assert leocad.get_current_file() == original
```

| Call | Behavior |
| --- | --- |
| `leocad.File()` | Create an untitled background file with one model. |
| `leocad.File(path)` | Load a new background file and return it. |
| `document.open(path)` | Replace this file’s contents in place, keeping it displayed or in the background. |
| `document.save()` | Save to the stored path. For an untitled displayed file, ask for a name. For an untitled background file, use `save_as`. |
| `document.save_as(path)` | Write to the specified path and adopt it on success. |
| `document.close()` | Close a background file without saving. Return `None`, including on repeated calls. Switch away before closing the displayed file. |

## Cancellation and errors

All save commands, `set_current_file` and `document.open` return `True` on
success and `False` on cancellation. Switching away from or replacing a
modified displayed file prompts for confirmation. Declining to save on a switch
leaves the retained file modified. A failed or cancelled open preserves
the old contents and handles. An explicitly completed save still takes effect.
Background operations never prompt. Save a modified background file before
replacing its contents, or close it to discard changes.

When opening an MPD, LeoCAD resolves filenames against the models defined
in the file before searching the parts library. If a reference leads back
to its own model, directly or indirectly, opening raises `DocumentError`.

Paths accept `str` and `os.PathLike[str]`, including `pathlib.Path`. Relative
paths resolve against the working directory before any dialog opens.
Later working directory changes do not redirect `save()`. Empty paths and
embedded NULs raise `ValueError`. Bytes and other non-string path results
raise `TypeError`. Errors raised by `__fspath__` propagate to the caller.

Native failures raise `leocad.DocumentError`, including invalid files, failed
writes, attempts to close the displayed file and operations requiring a
dialog when there is no window. Window save commands also raise this error
if no file is displayed. If `__fspath__` switches or reloads the displayed
file, `open_file` and `save_file_as` abort with `DocumentError` so the
operation cannot be redirected. Stale handles raise
`leocad.InvalidHandleError`. Both derive from `leocad.Error`.

A context manager returns the same file on entry. On exit it closes the
file if it is in the background and leaves it open if displayed. Exceptions
propagate. Neither close nor last release saves changes automatically.

## Inspect the displayed file

See the [model listing](python/list_models.py) and
[inventory](python/inventory.py) examples.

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
| `file.models` | A live `ModelCollection` in project order, indexed by position or exact filename |
| `file.main_model` | First model in project order, or `None` when empty |
| `file.active_model` | Selected project model, or `None` when absent |
| `model.name` | Writable filename shown in the model list |
| `model.current_step` | Writable editing step of that model |

### Managing models

`document.models.add("Pier")` creates an empty model named `Pier.ldr`.
`document.models.duplicate(pier, "Spare")` appends an independent copy
without undo history. Both return the new model and keep the active model.
If reusing a deleted model's name would make the copy reference itself,
directly or through another model, `duplicate()` raises `ValueError` and
leaves the file unchanged.

Look up a model with `document.models["Pier.ldr"]`. The filename must match
exactly, including the extension. A missing name raises `KeyError`.

`document.models.remove(pier)` deletes the definition and invalidates its
handles. Placements that reference it remain unresolved until a model with
that name is available again. To remove only a placement, call
`parent.pieces.remove(instance)`. Removing the main model promotes the next
model. Removing the active model activates the main model. The final model
cannot be removed, so the collection has no `clear()`.

Adding, duplicating and removing models mark the file modified and stay
outside model undo. Finish any edit in the file before changing its model
list. Duplication and removal require a model from that file.

### Renaming and navigating a model

```python
import leocad

with leocad.File("assembly.mpd") as document:
    child = document.models[1]
    child.name = "Front axle"  # Becomes Front axle.ldr
    child.current_step = 2
    print(child.pieces[0].position)
    document.save_as("renamed.mpd")
```

Assigning `model.name` follows the Submodels dialog. LeoCAD appends `.ldr`
unless the name already has a `.ldr`, `.dat` or `.mpd` extension. Names must
be unique within the file, ignoring case. Renaming updates references in
parent models and their undo history. It keeps existing handles valid and
leaves the document path unchanged. Renaming marks the file modified without
adding an undo entry. The new name survives an exception in `model.edit()`.

Assigning `model.current_step` immediately resamples pieces, cameras and
lights without activating the model. Navigation leaves undo, redo and the
modified flag unchanged. It persists when an edit group rolls back. Use
positive integers, including empty steps. To limit empty timeline rows,
the highest accepted step is the greater of 100,000 and the last model step.

## Scene objects

`model.pieces`, `model.cameras` and `model.lights` are live collections.
They include hidden objects and pieces from other steps.
Cameras belong to the model. Temporary view cameras are excluded. A
submodel reference is one piece in the parent. Inspect the child model
separately to list its contents.

```python
from leocad import get_current_file

document = get_current_file()
if document is not None:
    for model in document.models:
        for piece in model.pieces:
            print(model.name, piece.part_id, piece.color, piece.position)
```

| Member | Result |
| --- | --- |
| `piece.part_id` | LDraw part identifier or submodel filename. Repeated placements can share it. |
| `piece.step_show` | First visible step, starting at 1 |
| `piece.step_hide` | First hidden step, or `None` for no hide step |
| `piece.color` | LDraw color code from `GetColorCode()`, including 16 for inherited color. Internal palette indices stay private. |
| `piece.position`, `camera.position`, `light.position` | Model-local origin of the object as three floats |
| `piece.rotation`, `light.rotation` | Absolute X, Y and Z Euler angles in degrees, matching the Properties panel |
| `piece.rotation_matrix`, `light.rotation_matrix` | Three rows of three floats, the upper-left 3×3 block of the transform at the current step |
| `piece.transform`, `light.transform` | Four rows of four floats each, mapping object-local points to model space |
| `camera.name`, `light.name` | Object name |
| `camera.target`, `camera.up` | Target point and up direction as three floats each |
| `camera.fov_degrees`, `camera.projection` | Vertical field of view in degrees and a `Camera.Projection` member |
| `camera.near_plane`, `camera.far_plane` | Near and far clipping distances in LDraw units |
| `light.type` | A `Light.Type` member, independent of UI language |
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

## Editing a model

### Adding and removing objects

Use `add()`, `remove()` and `clear()` on the owning collection. Each
successful change is one undo entry. Group several changes with `model.edit()`.
Adding an object returns a live handle and leaves the selection alone.

```python
from leocad import Camera, Light

with model.edit("Set up scene"):
    brick = model.pieces.add("3001.dat", color=4, position=(0, 0, 24),
                             rotation=(0, 0, 90), step_show=2)
    camera = model.cameras.add(position=(100, -200, 100), target=(0, 0, 0),
                               projection=Camera.Projection.ORTHOGRAPHIC)
    light = model.lights.add(Light.Type.SPOT, position=(100, 0, 200))
```

Pass a library identifier or a model handle to `model.pieces.add()`.
For example, `parent.pieces.add(child)` places a submodel instance. Both
models must belong to the same file and the reference cannot create a
cycle. Removing an instance leaves the referenced model intact.

Pieces follow `step_show` order. New pieces go after others with the same
show step, which defaults to the owning model's current step. Adding a piece
does not move the timeline. Rotations use XYZ degrees. Cameras and lights
follow insertion order and get unique names when `name` is omitted.

A collection reflects changes immediately. Use `len()`, `in`, indexing or
negative indexing to inspect it. Slices return tuples. Each iterator captures
the handles in order when iteration begins, so removing or reordering pieces
will not skip or repeat other placements.

```python
parts = model.pieces
with model.edit("Remove red bricks"):
    for piece in parts:
        if piece.color == 4:
            parts.remove(piece)
print(len(parts))
```

The collection properties are read-only. Item assignment, explicit insertion
indices and sorting are unsupported. `remove()` accepts a handle from the
same collection. `clear()` removes every member of that collection. Both
preserve unrelated selection and focus. A view using a removed camera keeps
its pose in a temporary camera. Removal invalidates handles immediately.
After undo or rollback, get fresh handles from the collection.

### Place a submodel

Create the definition with `document.models.add()`, then place it with
`parent.pieces.add()`. This script builds two supports in a new file.

```python
import leocad

document = leocad.new_file()
if document is not None and document.main_model is not None:
    parent = document.main_model
    pier = document.models.add("Pier")
    pier.pieces.add("3003.dat", color=1, position=(0, 0, 24))
    with parent.edit("Place two piers"):
        left = parent.pieces.add(pier, position=(-40, 0, 0))
        right = parent.pieces.add(pier, position=(40, 0, 0))
```

Editing the brick in `pier` changes both instances. Moving `left` changes
only that placement. Undo in the main model removes both placements in one
step. The brick belongs to the submodel's own undo history.

### Piece properties

`piece.rotation` gives the X, Y and Z angles in degrees. Use
`piece.rotation_matrix` for the 3×3 matrix. The axes are in model space.
Setting the angles rotates the piece around its origin and preserves its
position. Equivalent angles can read back differently, particularly at a
pitch of 90 degrees.

```python
piece = model.pieces[0]
with model.edit("Place blue brick", add_keys=False):
    piece.part_id = "3001.dat"
    piece.color = 1
    piece.step_hide = None
    piece.step_show = 2
    piece.step_hide = 6
    piece.position = (10, 20, 30)
    piece.rotation = (0, 0, 90)
```

Assign a known part ID or a submodel filename from the same file to
`piece.part_id`. Unknown parts and recursive references
raise `ValueError`. Replacement keeps the placement handle, color and transform.

The example shows the brick on steps 2 through 5. A hide step must be later
than the show step. Use `None` to clear it. Both use the same positive step
range as `model.current_step`. Changing `step_show` can move a piece within
`model.pieces`. Existing handles still refer to the same placements.

Assign `piece.transform` to change position and orientation in one undoable
operation. The last column must be `(0, 0, 0, 1)`. Both `rotation_matrix` and
the upper-left block of `transform` accept orthonormal rows, including mirrored
bases. Scale, shear, nonfinite components and malformed rows are rejected.

### Camera properties

Changes apply to the specified camera and leave the selection alone.
Assign model-local triples to `position`, `target` and `up` in any order.
LeoCAD normalizes a new nonzero up direction. If position and target
coincide, or up is zero or parallel to the view, LeoCAD uses a fallback
direction for rendering and leaves the camera properties unchanged.

```python
from leocad import Camera

camera = model.cameras[0]
with model.edit("Frame assembly"):
    camera.position = (100, -200, 120)
    camera.target = (0, 0, 0)
    camera.up = (0, 0, 1)
    camera.projection = Camera.Projection.PERSPECTIVE
    camera.fov_degrees = 45
    camera.near_plane = 1
    camera.far_plane = 10000
```

The vertical field of view ranges from 0.1 to 179.9 degrees. Each clipping
distance must be at least 0.1. If the far plane is at or before the near
plane, LeoCAD uses a farther distance for rendering.

### Camera and light enums

`Camera.Projection`, `Light.Type` and `Light.AreaShape` are Python
`StrEnum` classes. Their values are lowercase strings. Use enum members
when assigning a projection, light type or area shape. Convert text from a configuration file with
`Camera.Projection(text)`. A Boolean or plain string assignment raises
`TypeError`.

```python
from leocad import Camera, Light

camera.projection = Camera.Projection.ORTHOGRAPHIC
assert camera.projection.value == "orthographic"

for light in model.lights:
    if light.type is Light.Type.SPOT:
        print(light.name)
```

Comparisons such as `light.type == "spot"` still work. The
[API reference](python-api.md) lists all enum members.

### Light properties

Changing `light.type` preserves the handle and stored settings. Point lights
ignore the stored rotation. The same transform conventions and validation
apply to lights and pieces. Light color is an RGB triple with each component
between 0 and 1. Type, name, `cast_shadow` and `area_shape` are unkeyed.

```python
with model.edit("Set up area light"):
    light.type = Light.Type.AREA
    light.area_shape = Light.AreaShape.RECTANGLE
    light.area_size_x, light.area_size_y = 200, 100
    light.color = (1, 0.8, 0.6)
    light.cast_shadow = True
```

Spot angles and `blender_angle` use degrees. The Properties panel ranges
also apply to the Blender and POV-Ray settings. Switching types and back
preserves settings in memory. Files store spot angles and tightness only
for spotlights, and area shape and grid sizes only for area lights.

### Colors and names

Assign an integer LDraw code from the loaded palette to `piece.color`.
Use 16 to inherit a color. Unknown codes raise `ValueError`. Booleans,
floats and strings raise `TypeError`. Assign a string to `camera.name` or
`light.name`. Each name must be unique among objects of the same kind in
the model. Names and undo labels must be nonempty single lines without
surrounding whitespace or NUL. Light names cannot contain double quotes.
These restrictions keep names intact when a saved file is reopened.

Standalone edits to pieces, cameras and lights each add one undo entry
to the owning model. Assigning twice to the same property creates two entries.
If the second write fails, the first remains undoable. Changes to background
files leave the window and the displayed file's history alone.

### Selection and focus

`model.selection` is a mutable set-like view of the model's selected pieces,
cameras and lights. Membership is unique, and iteration follows native
selection order. Use `add`, `discard` and `clear` to change it. These
operations and the writable `selected` and `focused` object properties use
the model's native undo history without marking the file modified.

Selecting or deselecting a grouped piece affects its entire top-level group,
including nested groups. Focusing a piece selects its group but gives focus
only to that piece. Assign an iterable to `model.selection` to replace
membership. Focus stays on the same object if it remains selected after
group expansion and clears otherwise.

```python
model.selection = (piece, camera)
model.set_selection((piece, camera), focus=piece)
model.selection.add(light)
model.selection.discard(camera)
light.focused = True
piece.selected = False
model.selection.clear()
```

`model.focus` reads the focused object or `None`. Setting an object's
`focused` property to `True` selects it and gives it focus. New focus starts
at the object's position. Keeping focus on the same object preserves the
section selected in the UI, such as a camera target. Setting `focused` to
`False` clears its focus while keeping it selected. Discarding the focused
object clears focus. Discarding a group member clears focus if the group contained the focused piece.
`set_selection(objects, *, focus=None)` replaces selection and focus together.
The focused object is included in the selection. It validates every handle
and requires all objects to belong to the same model before changing state.
The [select lights script](python/select_lights.py) shows how to
select all lights and focus the first in a single undo step.

Selection changes inside `model.edit()` share the group's undo entry with
property changes. If the group rolls back, selection and focus return to
their original state. A group that leaves the model, selection and focus
unchanged preserves the redo history.
Selection in a background model stays isolated from the displayed model.

Add Keys is a global application setting, shared by the time toolbar, UI
property edits, and Python. It starts disabled and stays the same when files
or models change. Read it with `leocad.get_add_keys()` and set it with
`leocad.set_add_keys(enabled)`, which accepts only `True` or `False` and does
not create an undo entry or mark a file modified.

The signature is `model.edit(label, *, add_keys=None)`. Use the context manager
to make a single undo entry.
Omitting `add_keys` or passing `None` uses the global setting. Passing `True`
or `False` applies that policy only to writes in the group and leaves the
global setting unchanged. Standalone writes use the global setting.

The owning model's current step applies to camera `position`, `target` and
`up`, as well as piece position and orientation. Writing `piece.transform`
affects both piece channels. With Add Keys enabled, assigning the
current value can insert a missing key. With it disabled, writes update the
effective key or the unanimated value. Part IDs, colors, show and hide steps,
names, projection, field of view and clipping distances stay unkeyed.

This example changes all red pieces in the active model to yellow. The
[recolor script](python/recolor.py) leaves saving to you.

```python
import leocad

document = leocad.get_current_file()
if document is not None:
    model = document.active_model
    if model is not None:
        with model.edit("Recolor red pieces yellow", add_keys=None):
            for piece in model.pieces:
                if piece.color == 4:
                    piece.color = 14
```

Model renames and step navigation take effect immediately and stay outside
the edit group. The following rules apply to undoable edits.

Reads inside the block see changes immediately. The window and the file's
modified flag update on commit. An exception that escapes the block,
including `SystemExit`, rolls back the group. Catching an error inside the
block lets the remaining edits commit. Failed edits and groups with no net
change preserve Redo.

### Editing several models

Each model has its own undo history. You can open groups on different
models, even in different files. An undoable write joins the group for its own model.
If that model has no open group, the write creates a standalone entry.

```python
if document is not None and len(document.models) >= 2:
    first, second = document.models[:2]
    with first.edit("Recolor first"), second.edit("Recolor second"):
        for piece in first.pieces:
            piece.color = 4
        for piece in second.pieces:
            piece.color = 14
```

Each group commits when its block exits successfully. If an exception
escapes both groups, both roll back. If an inner group already committed
before the outer block failed, its changes remain. Standalone writes to
other models also survive.

A group keeps its file alive until exit. Finish it within one script or
console command. LeoCAD rolls back any unfinished groups at the end of
execution. The following operations raise `leocad.DocumentError`.

- Opening a second group on the same model, including through another handle.
- Saving, reloading, closing or changing the model list of a file with any
  open group. You can still perform those operations on unrelated files.
- Switching the displayed file or calling `leocad.exit()` while any group is open.

## Keeping handles between commands

The `file.models` collection follows additions, removals and reloads. Use
`file.models[:]` or `tuple(file.models)` to capture a snapshot of membership
and order. Iteration also takes a snapshot. Handles in a snapshot still
reflect renames. Keep the file alive while using the collection.

Use `==` and `in` to compare handles. Repeated lookups can return distinct
Python wrappers for the same native object. Handles are unhashable.
Identity comparisons remain valid after removal and never dereference a
deleted object. A replacement with the same name has a new identity.

Only `File` is directly constructible. A `File` keeps its document alive,
while model and scene handles hold weak references. Keep a file reference
while using its children. Reading a property after removal raises
`leocad.InvalidHandleError`, a subclass of `leocad.Error`. Replacing a
document's contents leaves its file handle valid and invalidates the old
models and scene objects, even if names recur. Saving preserves all handles.
Closing invalidates every file alias and its descendants. Releasing the last
owner of a background file immediately invalidates its children.
Switching the displayed file preserves retained documents. Call
`get_current_file()` to get the newly displayed file.
Use the API on the application thread during execution. Calls from worker
threads raise `RuntimeError`.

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
prepared Python DLLs available. Both runs check background file operations,
path conversion callbacks, context managers, aliases, reloads, examples,
scene properties, separate and grouped Undo and Redo, rollback, save and
reopen, independent histories and immediate child invalidation when a Python
thread releases the last file reference. The GUI run requires OpenGL.
It also checks cancellation, prompt counts, independent split layouts for two untitled projects, model
selection, rename, reorder, removal, undo, redo and moving a piece between
models. The standalone embedding target tests the runtime independently.

## Regenerate the Python API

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
