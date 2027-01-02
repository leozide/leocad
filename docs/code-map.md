# LeoCAD code map

Paths in the tables are relative to `common/` unless a section says otherwise.

## Startup, commands and preferences

| Task | Start in | Look for |
| --- | --- | --- |
| Initialize or shut down the application | lc_application.cpp | Initialize, LoadPartsLibrary, Shutdown |
| Parse CLI flags and update help | lc_commandline.cpp | ParseArguments, ParseOption, AppendHelp, ValidateOptions |
| Add command IDs and labels | lc_commands.h, lc_commands.cpp | Search for the ID of a neighboring action |
| Wire menus, toolbars and dispatch | lc_mainwindow.cpp | CreateActions, CreateMenus, CreateToolBars, ActionTriggered, HandleCommand |
| Change shortcuts | lc_shortcuts.cpp, lc_mainwindow.cpp | UpdateShortcuts in the window |
| Persist settings and defaults | lc_profile.cpp, lc_application.cpp | lcProfileEntry, LoadDefaults, SaveDefaults, ShowPreferencesDialog |
| Switch theme | lc_application.cpp | SetInterfaceColors, UpdateStyle |
| Restore tabs and split views | lc_mainwindow.cpp | GetTabLayout, RestoreTabLayout, SplitView |

## Remaining Qt directory

These paths are relative to the repository root. Check `leocad.pro` for the
current location during moves. Dialogs have matching headers and UI forms.

- `qt/qtmain.cpp` contains `main`. Check the entry point exclusion in `tests/model_instances.pro` when moving it.
- `qt/lc_qpreferencesdialog.cpp` edits application preferences.
- `qt/lc_qpropertiesdialog.cpp` edits model properties. The object property panel lives in `common/lc_propertieswidget.cpp`.
- `qt/lc_renderdialog.cpp` handles external rendering. See also `common/lc_eyesightsettingsdialog.cpp`.
- `qt/lc_qutils.cpp` provides shared Qt utilities.

## Files, models and serialization

| Task | Start in | Look for |
| --- | --- | --- |
| Open, switch or reload a document | lc_application.cpp | LoadAndSetProject, ActivateProject, ReplaceProject, ReloadProject |
| Save and handle cancellation | lc_application.cpp | ConfirmSave, SaveProject, SaveProjectAs |
| React to external changes | project.cpp, lc_mainwindow.cpp | CheckForFileChanges, ProjectFileChanged |
| Read LDraw and MPD files | project.cpp | Load, LoadLDrawDocument, ValidateModelReferences |
| Write files and embedded models | project.cpp | Save, SerializeModel, SerializeStoredModel |
| Parse or emit model lines | lc_model.cpp | LoadLDraw, ParseLDrawLine, SaveLDraw |
| Handle per-object directives | piece.cpp, camera.cpp, light.cpp | ParseLDrawLine, SaveLDraw |
| Add, rename or remove submodels | project.cpp | CreateModel, RenameModel, RemoveModel, UpdateModelList |
| Edit a nested model in the view | lc_view.cpp | SetSubmodelActive, UpdateActiveSubmodelTransform |
| Merge or paste | project.cpp, lc_model.cpp | MergeInternal, ImportClipboard, Copy, Paste |
| Convert clipboard data | lc_application.cpp | ToMimeData, FromMimeData, ExportClipboard |

See [native project ownership](python-architecture.md#native-project-ownership-and-operations)
for file aliases, replacement, background operations and prompt behavior.

## Mouse input, selection and transforms

| Task | Start in | Look for |
| --- | --- | --- |
| Receive Qt input | lc_viewwidget.cpp | mousePressEvent, mouseMoveEvent, wheelEvent |
| Choose a tool or track a drag | lc_view.cpp | OnButtonDown, StartTracking, OnMouseMove, StopTracking |
| Pick under the cursor or in a rectangle | lc_view.cpp | GetRayUnderPointer, FindObjectUnderPointer, FindObjectsInBox |
| Test geometry and nested models | lc_model.cpp | RayTest, BoxTest, SubModelMinIntersectDist |
| Change selection or focus | lc_model.cpp | ApplySelectionChange, SetSelectionAndFocus, GetSelectionModePieces |
| Update selection UI | lc_mainwindow.cpp | UpdateSelectedObjects, UpdateTimeline |
| Move, rotate or scale | lc_model.cpp | MoveSelectedObjects, RotateSelectedObjects, ScaleSelectedPieces |
| Set transform mode and increments | lc_mainwindow.cpp | SetRelativeTransform, SetMoveXYSnapIndex, SetAngleSnapIndex |
| Quantize moves and angles | lc_model.cpp | SnapPosition, SnapRotation |
| Navigate a camera | lc_view.cpp | SetViewpoint, SetCamera, ZoomExtents, StartOrbitTracking |

## Insertion and connection snapping

| Task | Start in | Look for |
| --- | --- | --- |
| Preview or commit a placement | lc_view.cpp, lc_model.cpp | UpdatePiecePreview, InsertPieceToolClicked, InsertPieceAt |
| Solve insertion and dragging | lc_placement.cpp | GetInsertPlacement, BeginDrag, GetDragPlacement |
| Load connection definitions | lc_connectionloader.cpp | ReadConnectionLine, ReadCylinder, ReadGeneric |
| Check mating compatibility | lc_connection.cpp | GetMatings, IsCompatibleWith, CanSnapToRay |
| Choose a snap candidate | lc_placement.cpp | TryConnectionPlacement, FindSnap, FindRaySnap |
| Adjust bore, clip or stud snapping | lc_placement.cpp | FindBoreSnap, FindClipSnap, FindStudSnapWithTurn |
| Handle train tracks | lc_placement.cpp, lc_model.cpp | GetTrainTrackSnapPlacement, UpdateTrainTrackConnections |

Read [connection snapping](connection-snap.md) for coordinate conventions and candidate selection.

## Properties, animation and undo

| Task | Start in | Look for |
| --- | --- | --- |
| Add a property editor | lc_propertieswidget.cpp | CreateWidgets, AddPropertyRow, SetProperty |
| Apply property changes | lc_model.cpp | BeginPropertyEdit, SetObjectsProperty, EndPropertyEdit |
| Store object values | piece.cpp, camera.cpp, light.cpp | GetPropertyValue, SetPropertyValue |
| Edit animated values | lc_objectproperty.h, lc_objectproperty.cpp | Key storage and interpolation |
| Reorder steps in the timeline | lc_timelinewidget.cpp | dropEvent, MoveSelection, UpdateModel |
| Change step or keyframes | lc_model.cpp | SetCurrentStep, InsertStep, SetPieceSteps, SetObjectsKeyFrame |
| Group changes or roll back | lc_model.cpp | BeginEdit, EndEdit, CancelEdit |
| Record and replay undo | lc_model.cpp | CommitHistory, UndoAction, RedoAction, ApplyHistoryAction |
| Compare and merge snapshots | lc_modelhistory.cpp, lc_objecthistory.h | SaveStartState, SaveEndState, CanMergeWith, MergeWith |

## Part browser and asset loading

| Task | Start in | Look for |
| --- | --- | --- |
| Filter parts or request previews | lc_partselectionwidget.cpp | SetFilter, RequestThumbnail, ThumbnailReady |
| Update cached thumbnails | lc_thumbnailmanager.cpp | RefreshPieces |
| Find or acquire a definition | lc_library.cpp | FindPieceData, AcquirePieceData, AcquireModelPieceData |
| Register and release identities | lc_piecemanager.cpp | RegisterProjectPieceData, ReleasePieceData, Clear |
| Schedule and finish async work | lc_assetloader.cpp | RequestPieceLoad, RunWorker, ProcessCompletions, DispatchNotifications |
| Resolve textures | lc_library.cpp, lc_texturemanager.cpp | ResolveTextureSource, DecodeTextureData |
| Build or publish geometry | lc_library.cpp | BuildPieceData, PublishPieceDataMesh, PublishSynthMesh |
| Decode mesh primitives and textures | lc_meshloader.cpp | LoadMesh, ProcessLine, ApplyTextureMapCommand |
| Wait for assets before export | lc_model.cpp, project.cpp | EnsureAssetsReady |
| Refresh the window after loading | lc_mainwindow.cpp | ScheduleAssetUpdate, UpdateAssets |

Read [asset loading](asset-loading.md) before changing registry ownership,
threading, readiness, cancellation, texture fallback or teardown.

## Rendering, cameras and export

| Task | Start in | Look for |
| --- | --- | --- |
| Paint a viewport | lc_viewwidget.cpp, lc_view.cpp | paintGL, OnDraw, BuildScene |
| Collect model geometry | lc_model.cpp, piece.cpp | GetScene, AddMainModelRenderMeshes, AddSubModelRenderMeshes |
| Draw opaque and translucent passes | lc_scene.cpp | DrawOpaqueMeshes, DrawTranslucentMeshes |
| Draw outlines | lc_scene.cpp, lc_context.cpp | DrawSelectionMask, GenerateOutlineMasks, DrawOutline |
| Set projection and camera parameters | camera.cpp, lc_view.cpp | GetParametersAtStep, GetProjectionMatrix |
| Change light behavior | light.cpp | SetLightType, SetSpotConeAngle, SetAreaShape |
| Render images and steps | lc_view.cpp, lc_model.cpp | RenderToImageAtStep, RenderStepImage, SaveStepImages |
| Choose an export file | lc_mainwindow.cpp | ShowExportDialog, GetExportFileName |
| Collect parts for 3D export | lc_model.cpp | GetModelParts |
| Export 3D Studio | lc_export.cpp | lcExport3DStudio |
| Export Wavefront OBJ and MTL | lc_export.cpp | lcExportWavefront |
| Export COLLADA | lc_export.cpp | lcExportCOLLADA |
| Export POV-Ray | lc_export.cpp | lcExportPOVRay |
| Export parts | lc_export.cpp | lcExportCSV, lcExportBrickLink |
| Export instructions | project.cpp | ExportHTML |

## Python and MCP

Paths here are relative to `common/python/` except the native MCP host.

- `lc_pythonruntime.cpp` owns interpreter startup, execution and shutdown. The console is in `lc_pythondockwidget.cpp`.
- `lc_pythonapplication.cpp` exposes application functions. `lc_pythonfile.cpp` binds document operations.
- `lc_pythonmodel.cpp` handles model edits and selection. Check `lcPythonEdit::Begin` and `lcPythonEdit::Finish` for grouped edits.
- `lc_pythonpiece.cpp`, `lc_pythoncamera.cpp` and `lc_pythonlight.cpp` expose object properties. Shared helpers live in `lc_pythontransform.h`, `lc_pythonobjecthandle.h` and `lc_pythoncollection.h`.
- `lc_pythonlibrary.cpp` handles parts library access.
- `common/lc_mcp.cpp` hosts stdio in `lcRunMcp`. In `mcp.py`, search for `serve`, `dispatch`, `call` and `set_properties`.

See [binding tests and generation](python-architecture.md), [scripting examples](python-guide.md)
and [MCP tools and pipe test](python-mcp.md).

## Build, resources and tests

Paths here are relative to the repository root.

| Task | Start here |
| --- | --- |
| Add sources or forms | `leocad.pro`, `common/python/python.pri` |
| Add icons or translations | `leocad.qrc`, `resources/`, `resources/leocad_*.ts`, [dialog help](dialog-help.md) |
| Test math, properties or history | `tests/tests.pro`, [core test commands](../tests/README.md) |
| Test full model and project behavior | `tests/model_instances.pro`, `tests/lc_modelinstance_test.cpp` |
| Test bindings and scripts | `tests/python_bindings_test.cpp`, `tests/python_bindings.py` |
| Test interpreter and console | `tests/python_embedding.pro`, `tests/python_close_test.cpp` |
| Package Python | `tools/python/stage_python.py`, `tools/python/audit_package.py`, [build guide](python-dependencies.md) |
| Build installers | `appveyor.yml`, `tools/setup/`, [release checklist](release-checklist.md) |
