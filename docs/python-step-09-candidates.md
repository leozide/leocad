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
| `Piece` | Implemented `part_id` (str), `step_show: int`, `step_hide: int \| None`, `position: Vector3`, `rotation: Vector3` (degrees), `rotation_matrix: Matrix3`, `transform: Matrix4` | Writable `color` (LDraw code) | Read-only `submodel: Model \| None` |
| `Camera` | Implemented `position: Vector3`, `target: Vector3`, `up: Vector3`, `fov_degrees: float`, `projection: Camera.Projection`, `near_plane: float`, `far_plane: float` | Writable `name` | None needed for 09 |
| `Light` | Implemented `type: Light.Type`, `position`, `rotation`, `rotation_matrix`, `transform`, `color`, `cast_shadow`, spot, area, Blender and POV-Ray settings | Writable `name` | None needed for 09 |
| `Model` | Implemented `name: str`, `current_step: int` | Live `pieces`, `cameras`, `lights`. Writable `selection` and read-only `focus` | None needed for 09 |
| `File` | None | Keep document ownership, model collections and activation unchanged | None needed for 09 |
| `Selection` | None | Keep `add`, `discard`, `clear` and model-level replacement | None needed for 09 |

## Setters that follow the UI

- **`piece.part_id`** — Resolve the requested part as the
  [Piece ID editor](../common/lc_propertieswidget.cpp) does. Pass the resolved
  piece data through `SetObjectsProperty` with `PieceId` to call `SetPieceId`
  in place. Keep the handle, placement, color, grouping and selection.
  Reject missing parts and invalid or cyclic submodel references before editing.
  The internal object ID stays private.
- **`light.type`** — Accept `Light.Type` members as in `model.lights.add`. Use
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

## Creation and removal through live collections

See the [file guide](python-file-model.md#adding-and-removing-objects) for
examples and the [generated API](python-api.md) for the signatures of
`PieceCollection`, `CameraCollection` and `LightCollection`. Each exposes
`add()`, `remove()` and `clear()`. The model owns the objects and maintains
the collection order. Pass a `Model` to `pieces.add()` to place a submodel.

## Optional Python helpers, in priority order

| Type | Candidate method | Reason |
| --- | --- | --- |
| `Camera` | `set_pose(*, position: Vector3, target: Vector3, up: Vector3) -> None` | Update all three animated channels in one undoable action. |
| `Light` | `aim_at(target: Vector3, *, up: Vector3) -> None` | Derive rotation for spot, directional and area lights. Reject point lights and degenerate directions. |
| `Piece` | `translate(offset: Vector3) -> None` | Move in parent coordinates while preserving rotation and its keys. |
| `Piece` | `rotate(rotation: Matrix3, *, space: Literal["local", "model"] = "local") -> None` | Compose around the piece origin with explicit axis space. Preserve translation. |
| `Model` | `can_add_submodel(model: Model) -> bool` | Let a script filter potential targets using the same ownership and cycle checks as insertion. |

The seven lifecycle methods and property setters cover the core workflow.
Assignments inside `edit()` can already change all three camera vectors in
one undoable action.

## Native helpers and implementation checks

These are responsibilities to share across bindings and native actions.
Names in backticks refer to existing code unless labeled proposed.

- **Model** — Resolve the owning project from the handle. Factor insertion
  and removal out of [interactive tools](../common/lc_model.cpp) so scripts
  neither use the active view for placement nor call `DeleteSelectedObjects`.
  Record object order, selection and focus sections for replay.
- **Piece** — Share part lookup with the `part_id` setter.
  Reject missing parts, placeholders and model references through this path.
  For `pieces.add(child)`, check same project, self-reference and
  `child.IncludesModel(parent)`. Share placement validation and initialization
  across both paths. Check color and step before insertion.
- **Piece transforms** — Use [row vectors and model-local units](python-file-model.md#coordinates-and-animation).
  Validate finite components, exact dimensions and the affine last column
  `(0, 0, 0, 1)`. Extract rotation from the upper-left block and translation
  from the last row. Write both as one action. Individual setters touch only
  their own channel.
- **Camera** — Share the Properties panel ranges for FOV and clipping
  distances. Camera matrices handle coincident eye and target, zero or
  parallel up, and overlapping clipping planes. Use
  `RemoveCameraFromViews` to preserve viewing poses in every affected view.
  Exclude temporary view cameras.
- **Light** — Map `Light.Type` members to `lcLightType` independently
  of UI language. Share RGB parsing between creation and `SetColor`.
  Preserve native type-specific defaults.
- **File and Selection** — Reuse [handle checks](../common/python/lc_pythonobjecthandle.h)
  and selection history. Reject stale, foreign and wrong-kind arguments before
  mutation. Keep background operations independent of the displayed document.

### Decisions before coding

Piece matrices accept mirrored bases and a tolerance of 0.001 on row dot
products. Use the same checks for new placements. Camera FOV follows the
Properties panel range of 0.1 to 179.9 degrees. Light RGB components range from 0 to 1.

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
