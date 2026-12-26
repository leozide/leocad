# Step 09 Python API and proposed helpers

[Step 09](python-implementation-prompts.md#09--extend-editing-to-transforms-and-object-lifecycle)
implements [transforms and object lifecycle](python-embedding-plan.md#transforms-and-object-lifecycle-09).
See the [API reference](python-api.md) for exact signatures, the
[editor stub](../resources/python/leocad.pyi) for types and the
[examples](python-file-model.md#example-scripts) for common operations.

## Implemented API

| Type | Writable properties and operations |
| --- | --- |
| `File.models` | `add(name)`, `duplicate(model, name)`, `remove(model)` and exact filename lookup |
| `Model` | `name`, `current_step`, `selection`, `set_selection()`, `edit()` and live `pieces`, `cameras` and `lights` collections |
| `Piece` | `part_id`, `color`, `step_show`, `step_hide`, `position`, `rotation`, `rotation_matrix`, `transform` |
| `Camera` | `name`, `position`, `target`, `up`, `fov_degrees`, `projection`, `near_plane`, `far_plane` |
| `Light` | `name`, `type`, `position`, `rotation`, `rotation_matrix`, `transform`, `color`, `cast_shadow`, spot, area, Blender and POV-Ray settings |

Pieces, cameras and lights also expose writable `selected` and `focused`.
Use `Camera.Projection`, `Light.Type` and `Light.AreaShape` for enum values.
Piece and light rotations use the UI angles in degrees. Matrix setters
accept mirrored orthonormal bases and reject scale, shear and nonfinite values.

### Collections and ownership

`file.models.add("Pier")` creates a definition. Model list changes stay
outside undo and require a file with no open edits. The last model cannot
be removed.

Each scene collection provides `add()`, `remove()` and `clear()`. The model
owns its objects. Indexing reads the current collection. Slices and iterators
capture handles in model order. Removal invalidates a handle immediately.
Reacquire restored objects after undo or rollback.

- Pieces follow show-step order. A new piece follows all others at that step.
- `pieces.add("3001.dat")` inserts a library part. `pieces.add(child)` places
  an existing model from the same file. LeoCAD rejects cycles. Removing
  the placement leaves the referenced model intact.
- Cameras and lights follow insertion order. Removing a camera preserves
  the pose of every view using it in a separate temporary camera.

### Editing and history

Standalone scene mutations create one undo entry. A model's `edit()` block
combines object, selection and focus changes. Failure rolls them back.
Animated writes use the owning model's current step and the active Add Keys
setting. Changing steps is navigation. Renaming a model updates references
and history snapshots and remains outside undo and rollback.

The [binding tests](../tests/python_bindings.py) cover validation, background
files, animation and MPD round trips. The [native binding harness](../tests/python_bindings_test.cpp)
runs the examples and checks handle lifetime, history and camera views.
The [model tests](../tests/lc_modelinstance_test.cpp) cover shared UI behavior.

## Proposed helpers

These are suggestions for future work. None is part of the current API.

| Priority | Proposed API | Use |
| --- | --- | --- |
| 1 | `Piece.submodel: Model \| None` | Follow an instance to its definition without looking up a filename. Return `None` for a library part. |
| 2 | `Model.can_add_submodel(child: Model) -> bool` | Check ownership and cycles before offering a placement. Keep validation in `pieces.add()` as well. |
| 3 | `Light.aim_at(target, *, up)` | Compute spot, directional or area light rotation. Reject a point light or a degenerate direction. |
| 4 | `Camera.set_pose(*, position, target, up)` | Update all three animated vectors in one operation. Today, assign them together inside `model.edit()`. |
| 5 | `Piece.translate(offset)`, `Piece.rotate(angles, *, space)` | Apply relative motion in model or local coordinates without composing a matrix by hand. |
