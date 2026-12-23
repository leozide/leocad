# Reading the current LeoCAD document

In a Python-enabled build, the embedded interpreter exposes the current
document through the built-in `leocad` module. Steps 4 and 5 provide
read-only access. The integration test runs the [model listing](../resources/python/list_models.py)
and [inventory](../resources/python/inventory.py) inside LeoCAD. The console
and script menu are planned for step 6.

```python
from leocad import File

document = File.current()
if document is not None:
    models = document.models
    for model in models:
        print(model.name, model.current_step, model == document.active_model)
```

| Member | Result |
| --- | --- |
| `File.current()` | The window's current file, or `None` if there is no project |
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
from leocad import File

document = File.current()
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

Python cannot construct these objects or keep a project or model alive.
Reading a property after removal raises `leocad.InvalidHandleError`, a
subclass of `leocad.Error`. Reloading models into the same project leaves
the file handle valid and invalidates the old models. Replacing the project
invalidates both. Call `File.current()` again to get the new document.
Use the API on the application thread during execution. Calls from worker
threads raise `RuntimeError`.

The [type stub](../resources/python/leocad.pyi) describes the available API.
File operations and editing are planned for later steps.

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
prepared Python DLLs available. The default run checks a reload into the
same project before any explicit model selection. The GUI run requires
OpenGL and exercises step changes, rename, reorder and removal of the
selected model through the model-list dialog. It also exercises object
deletion, undo, redo and moving a piece between models. Both runs check
the inventory output, compare scene properties with native getters,
keep handles across commands and replace the project. The standalone embedding target checks the runtime independently
and does not link the document classes.
