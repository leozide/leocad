# Step 09 Python API candidates

Planning notes for [step 09](python-implementation-prompts.md#09--extend-editing-to-transforms-and-object-lifecycle).
The [design](python-embedding-plan.md#planned-transforms-and-object-lifecycle-09)
defines the required behavior. The [current stub](../resources/python/leocad.pyi)
is the baseline. Proposed signatures and optional helpers below are open for review.

## Properties by object type

All three scene types already support writable `selected` and `focused`.
Keep those independent of transform edits. A submodel instance is a `Piece`
in its parent. Editing its placement affects only that instance.

| Type | Writable properties for 09 | Keep unchanged | Optional additions |
| --- | --- | --- | --- |
| `Piece` | `part_id: str`, `position: Vector3`, `rotation: Matrix3`, `transform: Matrix4` | Writable `color` (LDraw code) | Read-only `submodel: Model \| None` and `step_show: int` to inspect creation results |
| `Camera` | `position: Vector3`, `target: Vector3`, `up: Vector3`, `fov_degrees: float` | Writable `name`, read-only `orthographic` | Writable `orthographic`, `near_plane`, `far_plane` |
| `Light` | `type: LightType`, `position: Vector3`, `color: Vector3` (RGB) | Writable `name` | `rotation: Matrix3` for oriented lights, spot cone and penumbra angles, area shape and dimensions |
| `Model` | Implemented `name: str`, `current_step: int` | Read-only `pieces`, `cameras`, `lights`. Keep `selection` and `focus` writable | None needed for 09 |
| `File` | None | Keep document ownership, model collections and activation unchanged | None needed for 09 |
| `Selection` | None | Keep `add`, `discard`, `clear` and model-level replacement | None needed for 09 |

## Setters that follow the UI

- **`piece.part_id`** — Resolve the requested part as the
  [Piece ID editor](../common/lc_propertieswidget.cpp) does. Pass the resolved
  piece data through `SetObjectsProperty` with `PieceId` to call `SetPieceId`
  in place. Keep the handle, placement, color, grouping and selection.
  Reject missing parts and invalid or cyclic submodel references before editing.
  The internal object ID stays private.
- **`light.type`** — Accept the same four tokens as `add_light`. Use
  `SetObjectsProperty` with `LightType` to call `SetLightType` in place.
  Keep the light's name, transform, color and stored type-specific settings
  when switching types and back.
- **`model.name`** — Share noninteractive validation and rename logic with
  [`Project::GetNewModelName` and `Project::ShowModelListDialog`](../common/project.cpp).
  Reject empty names, case-insensitive duplicates and piece-data collisions.
  Apply the UI extension rule, appending `.ldr` when needed. Use
  `RenameModelPieceDataBatch`, `SetFileName` and `RenamePieces` together so parent
  references and history snapshots follow the rename. Update modified state
  and refresh the displayed project without switching models or opening dialogs.
  Renaming marks the project modified and stays outside undo and group rollback.
- **`model.current_step`** — Accept integers from 1 through the greater of 100,000 and the last model step,
  including empty steps beyond the last piece. Reject booleans and out-of-range
  values before calling [`SetCurrentStep`](../common/lc_model.cpp). Resample
  pieces, cameras and lights, refresh the active timeline and views, and
  leave background files in the background. Navigation creates no keys,
  document undo entry or modified flag. Subsequent edits use the new step.

## Creation and removal on Model

Use the owning model for all seven operations. Return live handles on creation.
Removal takes one handle and leaves unrelated objects alone, even when selected.

### Piece and submodel signatures from the design

```python
def add_piece(
    self,
    part_id: str,
    *,
    color: int = 16,
    position: Vector3 = (0, 0, 0),
    rotation: Matrix3 | None = None,
    step: int | None = None,
) -> Piece: ...

def add_submodel(
    self,
    model: Model,
    *,
    color: int = 16,
    position: Vector3 = (0, 0, 0),
    rotation: Matrix3 | None = None,
    step: int | None = None,
) -> Piece: ...

def remove_piece(self, piece: Piece) -> None: ...
```

Use identity rotation and the parent's current step for omitted values.
`step` sets first visibility without moving the timeline. Removing an instance
keeps the referenced model and its other instances intact.

### Proposed camera and light signatures

```python
LightType = Literal["point", "spot", "directional", "area"]


def add_camera(
    self,
    *,
    position: Vector3,
    target: Vector3,
    up: Vector3 = (0, 0, 1),
    name: str | None = None,
    fov_degrees: float | None = None,
) -> Camera: ...

def remove_camera(self, camera: Camera) -> None: ...


def add_light(
    self,
    type: LightType,
    *,
    position: Vector3,
    name: str | None = None,
    color: Vector3 = (1, 1, 1),
) -> Light: ...

def remove_light(self, light: Light) -> None: ...
```

Use native `CreateName` for omitted names and the native camera default for
omitted FOV. Validate supplied names against the same object kind in this
model. A camera looking straight down needs an explicit nonparallel up vector.
Use the native initial orientation for non-point lights until rotation is exposed.

## Optional Python helpers, in priority order

| Type | Candidate method | Reason |
| --- | --- | --- |
| `Camera` | `set_pose(*, position: Vector3, target: Vector3, up: Vector3) -> None` | Validate the final pose once. Swapping eye and target via individual writes would temporarily make them coincide. |
| `Light` | `aim_at(target: Vector3, *, up: Vector3) -> None` | Derive rotation for spot, directional and area lights. Reject point lights and degenerate directions. |
| `Piece` | `translate(offset: Vector3) -> None` | Move in parent coordinates while preserving rotation and its keys. |
| `Piece` | `rotate(rotation: Matrix3, *, space: Literal["local", "model"] = "local") -> None` | Compose around the piece origin with explicit axis space. Preserve translation. |
| `Model` | `can_add_submodel(model: Model) -> bool` | Let a script filter potential targets using the same ownership and cycle checks as insertion. |

The seven lifecycle methods and property setters cover the core workflow.
Prioritize `set_pose` if adding one convenience method. Grouping assignments
with `edit()` still validates each intermediate pose.

## Native helpers and implementation checks

These are responsibilities to share across bindings and native actions.
Names in backticks refer to existing code unless labeled proposed.

- **Model** — Resolve the owning project from the handle. Factor insertion
  and removal out of [interactive tools](../common/lc_model.cpp) so scripts
  neither use the active view for placement nor call `DeleteSelectedObjects`.
  Record object order, selection and focus sections for replay.
- **Piece** — Share a proposed `resolve_part` helper around `FindPieceData`.
  Reject missing parts, placeholders and model references through this path.
  For `add_submodel`, check same project, self-reference and
  `child.IncludesModel(parent)`. Share placement validation and initialization
  across both paths. Check color and step before insertion.
- **Piece transforms** — Use [row vectors and model-local units](python-file-model.md#coordinates-and-animation).
  Validate finite components, exact dimensions and the affine last column
  `(0, 0, 0, 1)`. Extract rotation from the upper-left block and translation
  from the last row. Write both as one action. Individual setters touch only
  their own channel.
- **Camera** — Share a proposed `validate_camera_pose` across creation,
  individual setters and `set_pose`. Reject coincident eye and target, zero
  up and parallel up. Validate FOV before `SetFOV`. Use
  `RemoveCameraFromViews` to preserve viewing poses in every affected view.
  Exclude temporary view cameras.
- **Light** — Map the four existing tokens to `lcLightType` independently
  of UI language. Share RGB parsing between creation and `SetColor`.
  Preserve native type-specific defaults.
- **File and Selection** — Reuse [handle checks](../common/python/lc_pythonobjecthandle.h)
  and selection history. Reject stale, foreign and wrong-kind arguments before
  mutation. Keep background operations independent of the displayed document.

### Decisions before coding

1. **Matrix policy.** Specify tolerance for rounded LDraw rotations and decide
   how to handle mirrored parts. Test existing mirrored transforms before
   requiring positive determinant. Reject singular and nonfinite inputs.
2. **Numeric ranges.** Check native editor and serialization limits for FOV,
   RGB and first visible step. Avoid silent clamping or changing existing
   values on a read/write round trip.

## Acceptance checks

- Replace a part and switch each light type in place. Check handle identity,
  invalid assignments, undo/redo and save/reopen. Rename a referenced submodel,
  undo an older edit in its parent and verify the reference still resolves.
  Check that renames survive rollback and reject duplicate names. Navigate between keyed and empty
  steps and verify sampled values, redo preservation and modified state.

- Use the owner's current step and `GetAddKeysForEdit()` for piece position
  and rotation, camera position, target and up, and light position and color.
  FOV, names, piece color, part ID and light type are unkeyed. Several native setters return
  `void` and discard `ChangeKey`'s result. Preserve that result or compare
  full key state so inserting a same-value key remains undoable.
- Test one undo per standalone operation, including multi-property creation
  and full transforms. Verify grouped rollback, no-op redo preservation,
  both Add Keys overrides and updates to existing keys across steps.
- For each kind, exercise creation and removal, undo/redo and MPD reopen.
  Reacquire restored objects from collections. Old handles stay invalid.
  Check surviving handles, grouped selection, focus sections and camera views.
- Repeat in a background file and headless runs. Cover invalid inputs,
  worker calls, same-named models in different files and indirect cycles.
  Regenerate the stub and reference and run the 07D check after binding changes.
