# Piece placement and snapping refactor

## Intended outcome

A view owns one `lcPiecePlacement` for its insert preview and free-drag gesture. Placement chooses a primary piece pose in active-model coordinates, any accompanying pieces, and how the pose should be applied. The view supplies picking and projection. The model owns pieces, publishes previews, applies edits to the selection, and records history. Preserve the current placement behavior throughout the migration.

The working tree already contains [lc_pieceplacement.h](../common/lc_pieceplacement.h) and [lc_pieceplacement.cpp](../common/lc_pieceplacement.cpp). They currently wrap a single transform. Start from those files and check for new callers before editing. Distinguish the current proposal, the retained snapped pose, and the result returned to the caller. Each has a different lifetime.

## 1. Record the existing paths and establish a baseline

### Existing interaction paths

`lcView::UpdatePiecePreview` calls `GetMouseInsertPieceInfo(false, true, ...)` on
hover and publishes the returned ordered pieces through
`lcModel::SetPreviewInsertPieceInfo`. `GetReadyPieceHit` first waits for the
insert definition's assets, then ray-picks pieces with `IgnoreSelected=false`;
it waits for a hit's pending geometry and repeats the pick while a newly ready
piece could change the frontmost hit. On a track hit, insert placement first
updates that target's occupancy and asks `lcTrainTrackInfo::GetInsertPieceInfo`
using the hit section and closest ray point. Otherwise a surface hit goes
through `GetSurfacePlacement`; a miss goes through `GetPlacementWithoutHit`.
Those routines return transforms in the active model's coordinates. Surface
placement begins in hit-surface local coordinates, then converts through the
surface transform; relative-transform mode changes whether grid snapping occurs
before or after that conversion. On a miss, ray/plane intersections and the
fallback unprojection are converted through the active submodel inverse.

`OnLeftButtonDown`/`OnLeftButtonUp` update the hover preview before
`InsertPieceToolClicked` commits it. The model iterates the published preview
vector in order, creating each piece with its stored transform and color, then
clears the preview; an empty preview is a no-op. `BeginDrag` clears the view's
connection drag state. Dragging a part from the parts list follows the same
insert placement path and publishes a preview; `EndDrag(true)` commits through
`InsertPieceToolClicked`, while `EndDrag(false)` discards it. Both endings clear
preview and gesture state.

For ordinary free drag, `OnMouseMove` calls
`GetMouseInsertPieceInfo(true, false, movingPieceData, movingPiece, state)`.
The ray test therefore ignores selected objects, including the moving selection;
the moving piece is the primary piece whose grab offset was captured at mouse
down. A left-button drag may snap unless separate-transform mode is active;
alternate-button drag does not use connection snapping. Surface placement uses
the starting rotation and preserves the grabbed offset. Connection proposals
are passed in active-model coordinates to `lcModel::GetConnectionSnapTransform`;
empty-space proposals intersect the pointer ray with the retained mating plane,
view plane, or fallback depth plane. The returned primary transform is applied
through `UpdateFreeMoveTool` to the selected assembly. On release,
`EndMouseTool(..., Accept)` commits the model history when accepted and restores
the gesture start when cancelled.

Train-track dragging is a separate `MoveXYZ` branch. The view intersects the
current and mouse-down rays with the stored drag plane, converts the displacement
to active-model coordinates for a submodel, then asks the active model for
`GetTrainTrackSnapInfo`. Search excludes the moving piece, all selected pieces,
and pieces not visible at the current step. It checks endpoint distance before
grid rounding, mutates track occupancy as needed, and returns an ordered vector
whose final element is the moving track and whose preceding elements are
additional sleepers. The view removes the final element as the primary pose and
publishes the remainder. Moving outside the snap radius clears that preview;
release accepts the model edit, while cancel restores the original selection
transform and removes the temporary preview.

Published connection changes refresh a stationary insert preview from
`lcView::RefreshConnectionPlacement`, called after project piece-data updates in
`lcMainWindow`. The view compares the global connection publication revision;
for insert mode it recomputes the preview without pointer movement. For an
ordinary tracked selection drag, it calls `OnMouseMove` to recompute the pose.
The model's connection placement refresh separately compares model/editing
context and per-source revisions before reusing cached endpoint pointers.

### Existing test map and direct helper callers

`tests/lc_modelinstance_test.cpp` already covers the consequential paths:

- `ConnectionPlacementRefreshesPublishedConnections` checks stationary insert
  preview refresh and verifies the committed transform matches the preview.
- Connection insertion/placement tests cover publication changes, occupancy,
  visibility, retain/release behavior, selected transforms, and click results.
- `TrainTrackInsertionSection` covers explicit and focused endpoint insertion;
  `TrainTrackDragSnap`, screen/depth/view tests cover candidate choice and drag
  geometry; `TrainTrackDragSleepers` checks ordered sleeper-plus-track results,
  preview clearing, accept/cancel, and undo/redo.
- Free-drag and stud-turn tests cover selected-piece transforms, grab retention,
  snapping/release, and face placement. `tests/README.md` documents the larger
  interaction matrix and headless/native test requirements.

Tests call implementation helpers directly in addition to exercising the view:
`lcConnectionInfo::FindSnap` and related geometry helpers; model
`RefreshConnectionPlacement`, `IsConnectionPlacementCurrent`,
`GetConnectionSnapTransform`, `GetTrainTrackSnapInfo`, `UpdateFreeMoveTool`,
`SetPreviewInsertPieceInfo`, `InsertPieceToolClicked`, and `AddPiece`. These
direct calls identify coverage that must follow the helper when it moves; view
tests remain the integration checks for picking, coordinate conversion and
event lifecycle.

The existing suite covers the consequential behaviors called out above, so no
extra characterization test was needed for Step 1.

### Reproducible baseline

On the current checkout, using the Qt 6.10.0 macOS kit already selected in the
build Makefiles:

```sh
cd build/tests && make check
cd build/model-instance-tests && QT_QPA_PLATFORM=offscreen make check
```

The core target completed with **18 passed, 0 failed, 0 skipped**. The model
instance target rebuilt successfully and completed with **469 passed, 2 failed,
7 skipped**. The two failures were `ProjectFilesCategory` (expected 3 rows, got
2) and `ProjectFilesRecoveryAndCycles` (expected 2 rows, got 1); both are
project-file list checks, outside placement. The seven skips are the native
display/OpenGL checks documented in `tests/README.md`. The focused placement
baseline passed: `ConnectionPlacementRefreshesPublishedConnections` (3 Qt Test
cases including setup/cleanup), `ConnectionInsertionTracksEditorVisibility`
(3), `ConnectionInsertionRefreshesAfterMergedMoves` (3), `StudDragAcceptance`
(10), `TrainTrackInsertionSection` (4), `TrainTrackDragSnap` (16),
`TrainTrackDragView` (8), and `TrainTrackDragSleepers` (10), all with zero
failures or skips. The desktop's `qmake` is not on `PATH`, but the existing
Makefile invokes `/Users/leo/Qt/6.10.0/macos/bin/qmake` directly, so the
documented `make check` command remains reproducible in this checkout.

Trace insert-tool hover and click, drag from the parts list, free drag of an existing selection, and train-track drag through [lc_view.cpp](../common/lc_view.cpp) and [lc_model.cpp](../common/lc_model.cpp). For each path, record which piece supplies the grab point, which objects the pick ignores, which coordinate system the proposal uses, and what happens on release, accept, or cancel. Include the points where a change in published connection data refreshes a stationary preview without a mouse move.

Use [the existing model-instance tests](../tests/lc_modelinstance_test.cpp) and [their coverage notes](../tests/README.md) as the baseline. Identify tests that call model or connection helpers directly so they can move with the implementation. Add characterization coverage only for consequential behavior the suite misses. Complete this step when there is a reproducible before-and-after check for each interaction, including the selected-piece transforms and the order of any inserted pieces.

## 2. Introduce a placement result and migrate its consumers

Replace the implicit convention in `lcMouseInsertPieceInfo` with a result containing a named primary piece, its proposed transform and color, ordered additional pieces, and an explicit application mode. Represent absence of a placement explicitly. For insertion, convert the result to preview entries in the same order used for committing them. For dragging, the primary piece already exists, so publish only the additional pieces. Preserve the owning `lcPieceDataRef` conversion when the model stores preview entries across frames.

Audit all combinations of `IsConnection` and `UsePlacementTransform` before defining the modes. An ordinary grid drag, a face-aligned placement, a general connection snap, and a track connection can take different rotation or grid branches in `UpdateFreeMoveTool`. Introduce the new result at the existing producers first, with one adapter at the track API boundary if it still returns an ordered vector. Finish when view consumers can identify the primary pose and optional sleepers without taking or removing the last element of a vector.

## 3. Extract pointer placement from the view

Add separate insert and drag entry points on `lcPiecePlacement`. Insert takes the piece definition and insertion color. Drag takes the moving piece and the gesture's starting transform and grab offset. Both need the active model, a ready hit or miss, and the projection inputs used for screen-distance comparisons. Keep geometry waits and repeat picking in `lcView::GetReadyPieceHit`. Supply the existing projected-point ray query for algorithms that need a second ray. Keep that query valid only for the duration of the call.

Move `GetSurfacePlacement`, `GetPlacementWithoutHit`, `TryStudPlacementOnFace`, `TryConnectionPlacement`, and `RetainConnectionPlacement` with their callers. Preserve the order of attempts for each path, including retaining a previous connection over empty space, ray-based clip or bore placement, and grid fallback. Pass concrete inputs such as color, relative-transform mode and logical viewport size at the boundary. Keep shared pointer and tracking fields in the view wherever other tools still use them.

Route insert preview and ordinary free drag through the new entry points. Check surface hits, empty space, a rotated active submodel, and geometry that becomes ready between the first and second pick. The preview and applied pose should agree with the baseline in each case.

## 4. Move endpoint collection, cache validity and retention together

Move `HasConnectionPlacementContext`, `GetConnectionSourceRevisions`, `IsConnectionPlacementCurrent`, `RefreshConnectionPlacement`, and the endpoint collection used by `GetConnectionSnapTransform` from the model into placement. Use existing model queries for the current step, history revision, pieces, selection, and visibility. Keep one drag state per view. Map every current drag-state reset to the corresponding gesture, tool, or editing-context transition before removing the old fields.

Preserve the global publication-revision fast path and the per-source revision check. Endpoint connection pointers borrow published data. Refresh them before using changed definitions. When a refresh permits retention, remap both endpoints by identity, then confirm they still seat. Preserve the stationary endpoint sort and search reach used by candidate lookup.

Give one operation responsibility for composing the proposed transform with the solver's correction and storing the accepted pose. Check insertion and selection drag separately because the moving endpoints begin in different frames. Verify that unrelated publication retains a valid snap, changed endpoint data invalidates it when appropriate, and a second view cannot inherit the first view's retained pair.

## 5. Separate candidate selection from connection geometry

Move interactive candidate selection from [lc_connectioninfo.cpp](../common/lc_connectioninfo.cpp) to the placement implementation. Start with `FindSnap` and move its stud-turn, bore, and clip searches together with the candidate types they require. Keep pairwise operations such as snap correction, stud mating face detection, and stud alignment alongside the connection geometry. Expose only the geometric operations needed at this boundary. If the search code crowds the gesture flow, put the placement search methods in a second implementation file.

First move the existing search logic intact. Then consolidate repeated projection, candidate comparison, or result construction only where inputs, units, tie-breaking, and side effects match. Preserve occupancy checks, through-bore visibility, direct-hit priority, seating tolerances, stud-turn preference, and release hysteresis. Check that the same endpoint pair wins in ambiguous cases, as well as checking the final transform. A symmetric piece can conceal a changed pair until the next mouse move.

## 6. Bring track placement behind the same result

Move track drag proposal and candidate selection out of `lcView::OnMouseMove` and `lcModel::GetTrainTrackSnapInfo`. Keep track connection geometry and sleeper generation in [lc_traintrack.cpp](../common/lc_traintrack.cpp). Preserve the distinct insert path that uses the hit track section. For dragging, intersect the current and initial rays with the drag plane, convert displacement to active-model space, preserve the grabbed point, and evaluate endpoints before rounding to the grid.

Keep the 12-logical-pixel search radius, depth checks, selected-piece exclusion, occupied endpoint checks, and candidate iteration order. Track occupancy refresh currently updates pieces. Keep that mutation behind model operations and call them at the same points during extraction. Return the chosen track as the primary result and sleepers as additional pieces. Verify that moving out of range clears temporary sleepers, accepting commits them once, cancelling restores the gesture start, and undo/redo reproduces the complete edit.

## 7. Simplify model application and remove the migration adapters

Change `UpdateFreeMoveTool` to consume the named application mode and pose. Keep alternate-button behavior, separate-transform mode, selection-wide movement, first-move handling, and keyframe/history writes in the model. Preserve the original drag grid anchor and the rotation tolerance used to restore small tilts when a connection releases. Keep `SnapPosition` and `SnapRotation` available to constrained movement and other tools that use them.

Remove forwarding methods, obsolete booleans, duplicate pose writes, and superseded view fields after migrating their final callers. Update the application and test build inputs as files are introduced, keeping the source lists in [leocad.pro](../leocad.pro) sorted within their groups. Move tests that exercise the solver directly to the placement boundary and retain model-level assertions for commit, cancel, and undo.

Complete the refactor when the application and affected tests build, the baseline interactions pass, and tracing either insert or drag reveals one place that chooses the pose and one model operation that applies or commits it. Review the final diff for accidental changes to snap radii, tolerances, candidate ordering, preview ownership, and coordinate conversions.
